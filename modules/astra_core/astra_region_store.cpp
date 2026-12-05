#include "astra_region_store.h"

#include "core/io/compression.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"

int64_t AstraRegionStore::_floor_div(int64_t a, int64_t b) {
	int64_t q = a / b;
	int64_t r = a % b;
	if (r != 0 && ((r < 0) != (b < 0))) {
		q--;
	}
	return q;
}

String AstraRegionStore::_region_file_path(int64_t p_rx, int64_t p_rz) const {
	return directory.path_join(vformat("r.%d.%d.archreg", p_rx, p_rz));
}

void AstraRegionStore::open(const String &p_directory) {
	MutexLock guard(lock);
	directory = p_directory;
	if (!directory.is_empty()) {
		DirAccess::make_dir_recursive_absolute(directory);
	}
}

void AstraRegionStore::set_cell_delta(int64_t p_cx, int64_t p_cz, const PackedByteArray &p_payload) {
	MutexLock guard(lock);
	CellKey k{ p_cx, p_cz };
	if (p_payload.is_empty()) {
		cells.erase(k);
	} else {
		cells.insert(k, p_payload);
	}
}

PackedByteArray AstraRegionStore::get_cell_delta(int64_t p_cx, int64_t p_cz) const {
	MutexLock guard(lock);
	const PackedByteArray *ptr = cells.getptr({ p_cx, p_cz });
	return ptr ? *ptr : PackedByteArray();
}

bool AstraRegionStore::has_cell_delta(int64_t p_cx, int64_t p_cz) const {
	MutexLock guard(lock);
	return cells.has({ p_cx, p_cz });
}

int AstraRegionStore::get_touched_sector_count() const {
	MutexLock guard(lock);
	return (int)cells.size();
}

bool AstraRegionStore::save_region(int64_t p_rx, int64_t p_rz) {
	MutexLock guard(lock);
	if (directory.is_empty()) {
		return false;
	}

	struct EntryOut {
		int64_t cx;
		int64_t cz;
		Vector<uint8_t> compressed;
		uint32_t raw_size;
	};
	LocalVector<EntryOut> entries;

	for (const KeyValue<CellKey, PackedByteArray> &kv : cells) {
		if (_floor_div(kv.key.x, REGION_SIDE) == p_rx && _floor_div(kv.key.z, REGION_SIDE) == p_rz && !kv.value.is_empty()) {
			Vector<uint8_t> comp;
			int max_comp = Compression::get_max_compressed_buffer_size(kv.value.size(), Compression::MODE_ZSTD);
			comp.resize(max_comp);
			int comp_size = Compression::compress(comp.ptrw(), kv.value.ptr(), kv.value.size(), Compression::MODE_ZSTD);
			if (comp_size > 0) {
				comp.resize(comp_size);
				entries.push_back({ kv.key.x, kv.key.z, comp, (uint32_t)kv.value.size() });
			}
		}
	}

	String path = _region_file_path(p_rx, p_rz);
	if (entries.is_empty()) {
		if (FileAccess::exists(path)) {
			DirAccess::remove_absolute(path);
		}
		return true;
	}

	DirAccess::make_dir_recursive_absolute(directory);
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
	if (f.is_null()) {
		return false;
	}
	f->store_32(0x47524341); // ACRG
	f->store_16(2); // v2 native ZSTD
	f->store_32(entries.size());
	for (uint32_t i = 0; i < entries.size(); i++) {
		f->store_64((uint64_t)entries[i].cx);
		f->store_64((uint64_t)entries[i].cz);
		f->store_32(entries[i].raw_size);
		f->store_32((uint32_t)entries[i].compressed.size());
		f->store_buffer(entries[i].compressed.ptr(), entries[i].compressed.size());
	}
	return true;
}

bool AstraRegionStore::load_region(int64_t p_rx, int64_t p_rz) {
	MutexLock guard(lock);
	String path = _region_file_path(p_rx, p_rz);
	if (!FileAccess::exists(path)) {
		return false;
	}
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
	if (f.is_null()) {
		return false;
	}
	uint32_t magic = f->get_32();
	uint16_t ver = f->get_16();
	if (magic != 0x47524341 || ver != 2) {
		return false;
	}
	uint32_t count = f->get_32();
	for (uint32_t i = 0; i < count; i++) {
		int64_t cx = (int64_t)f->get_64();
		int64_t cz = (int64_t)f->get_64();
		uint32_t raw_size = f->get_32();
		uint32_t comp_size = f->get_32();
		Vector<uint8_t> comp = f->get_buffer(comp_size);
		if ((uint32_t)comp.size() != comp_size) {
			break;
		}
		PackedByteArray raw;
		raw.resize(raw_size);
		int decomp = Compression::decompress(raw.ptrw(), raw_size, comp.ptr(), comp_size, Compression::MODE_ZSTD);
		if (decomp == (int)raw_size) {
			cells.insert({ cx, cz }, raw);
		}
	}
	return true;
}

int AstraRegionStore::flush_all() {
	MutexLock guard(lock);
	HashMap<CellKey, bool, CellKey> regions;
	for (const KeyValue<CellKey, PackedByteArray> &kv : cells) {
		regions.insert({ _floor_div(kv.key.x, REGION_SIDE), _floor_div(kv.key.z, REGION_SIDE) }, true);
	}
	int saved = 0;
	for (const KeyValue<CellKey, bool> &rk : regions) {
		if (save_region(rk.key.x, rk.key.z)) {
			saved++;
		}
	}
	return saved;
}

void AstraRegionStore::set_chunk_delta_3d(int64_t p_planet_id, const Vector3i &p_chunk, const PackedByteArray &p_payload, double p_sim_time) {
	MutexLock guard(lock);
	ChunkKey3D k{ p_planet_id, p_chunk.x, p_chunk.y, p_chunk.z };
	if (p_payload.is_empty() && p_sim_time < 0.0) {
		chunks_3d.erase(k);
	} else {
		chunks_3d.insert(k, { p_payload, p_sim_time });
	}
}

Dictionary AstraRegionStore::get_chunk_delta_3d(int64_t p_planet_id, const Vector3i &p_chunk) const {
	MutexLock guard(lock);
	Dictionary d;
	const ChunkRecord3D *rec = chunks_3d.getptr({ p_planet_id, p_chunk.x, p_chunk.y, p_chunk.z });
	if (!rec) {
		d["found"] = false;
		d["payload"] = PackedByteArray();
		d["last_sim_time"] = -1.0;
		return d;
	}
	d["found"] = true;
	d["payload"] = rec->payload;
	d["last_sim_time"] = rec->last_sim_time;
	return d;
}

double AstraRegionStore::get_chunk_timestamp_3d(int64_t p_planet_id, const Vector3i &p_chunk) const {
	MutexLock guard(lock);
	const ChunkRecord3D *rec = chunks_3d.getptr({ p_planet_id, p_chunk.x, p_chunk.y, p_chunk.z });
	return rec ? rec->last_sim_time : -1.0;
}

bool AstraRegionStore::save_planet_chunks(int64_t p_planet_id) {
	MutexLock guard(lock);
	if (directory.is_empty()) {
		return false;
	}
	struct OutRec {
		int32_t x, y, z;
		double sim_time;
		Vector<uint8_t> comp;
		uint32_t raw_size;
	};
	LocalVector<OutRec> out;
	for (const KeyValue<ChunkKey3D, ChunkRecord3D> &kv : chunks_3d) {
		if (kv.key.planet_id != p_planet_id) {
			continue;
		}
		OutRec r;
		r.x = kv.key.x; r.y = kv.key.y; r.z = kv.key.z;
		r.sim_time = kv.value.last_sim_time;
		r.raw_size = (uint32_t)kv.value.payload.size();
		if (r.raw_size > 0) {
			int max_c = Compression::get_max_compressed_buffer_size((int)r.raw_size, Compression::MODE_ZSTD);
			r.comp.resize(max_c);
			int cs = Compression::compress(r.comp.ptrw(), kv.value.payload.ptr(), (int)r.raw_size, Compression::MODE_ZSTD);
			if (cs > 0) {
				r.comp.resize(cs);
			} else {
				r.comp.clear();
				r.raw_size = 0;
			}
		}
		out.push_back(r);
	}

	DirAccess::make_dir_recursive_absolute(directory);
	String path = directory.path_join(vformat("planet_%d.astrachunks", p_planet_id));
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
	if (f.is_null()) {
		return false;
	}
	f->store_32(0x4B4E4843); // CHNK
	f->store_16(1);
	f->store_32(out.size());
	for (uint32_t i = 0; i < out.size(); i++) {
		f->store_32((uint32_t)out[i].x);
		f->store_32((uint32_t)out[i].y);
		f->store_32((uint32_t)out[i].z);
		f->store_double(out[i].sim_time);
		f->store_32(out[i].raw_size);
		f->store_32((uint32_t)out[i].comp.size());
		if (!out[i].comp.is_empty()) {
			f->store_buffer(out[i].comp.ptr(), out[i].comp.size());
		}
	}
	return true;
}

bool AstraRegionStore::load_planet_chunks(int64_t p_planet_id) {
	MutexLock guard(lock);
	String path = directory.path_join(vformat("planet_%d.astrachunks", p_planet_id));
	if (!FileAccess::exists(path)) {
		return false;
	}
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
	if (f.is_null()) {
		return false;
	}
	if (f->get_32() != 0x4B4E4843 || f->get_16() != 1) {
		return false;
	}
	uint32_t count = f->get_32();
	for (uint32_t i = 0; i < count; i++) {
		int32_t x = (int32_t)f->get_32();
		int32_t y = (int32_t)f->get_32();
		int32_t z = (int32_t)f->get_32();
		double sim_time = f->get_double();
		uint32_t raw_size = f->get_32();
		uint32_t comp_size = f->get_32();
		PackedByteArray raw;
		if (raw_size > 0 && comp_size > 0) {
			Vector<uint8_t> comp = f->get_buffer(comp_size);
			if ((uint32_t)comp.size() == comp_size) {
				raw.resize(raw_size);
				int decomp = Compression::decompress(raw.ptrw(), raw_size, comp.ptr(), comp_size, Compression::MODE_ZSTD);
				if (decomp != (int)raw_size) {
					raw.clear();
				}
			}
		}
		chunks_3d.insert({ p_planet_id, x, y, z }, { raw, sim_time });
	}
	return true;
}

void AstraRegionStore::_bind_methods() {
	ClassDB::bind_method(D_METHOD("open", "directory"), &AstraRegionStore::open);
	ClassDB::bind_method(D_METHOD("set_cell_delta", "cx", "cz", "payload"), &AstraRegionStore::set_cell_delta);
	ClassDB::bind_method(D_METHOD("get_cell_delta", "cx", "cz"), &AstraRegionStore::get_cell_delta);
	ClassDB::bind_method(D_METHOD("has_cell_delta", "cx", "cz"), &AstraRegionStore::has_cell_delta);
	ClassDB::bind_method(D_METHOD("get_touched_sector_count"), &AstraRegionStore::get_touched_sector_count);
	ClassDB::bind_method(D_METHOD("save_region", "rx", "rz"), &AstraRegionStore::save_region);
	ClassDB::bind_method(D_METHOD("load_region", "rx", "rz"), &AstraRegionStore::load_region);
	ClassDB::bind_method(D_METHOD("flush_all"), &AstraRegionStore::flush_all);
	ClassDB::bind_method(D_METHOD("set_chunk_delta_3d", "planet_id", "chunk", "payload", "sim_time"), &AstraRegionStore::set_chunk_delta_3d);
	ClassDB::bind_method(D_METHOD("get_chunk_delta_3d", "planet_id", "chunk"), &AstraRegionStore::get_chunk_delta_3d);
	ClassDB::bind_method(D_METHOD("get_chunk_timestamp_3d", "planet_id", "chunk"), &AstraRegionStore::get_chunk_timestamp_3d);
	ClassDB::bind_method(D_METHOD("save_planet_chunks", "planet_id"), &AstraRegionStore::save_planet_chunks);
	ClassDB::bind_method(D_METHOD("load_planet_chunks", "planet_id"), &AstraRegionStore::load_planet_chunks);
}
