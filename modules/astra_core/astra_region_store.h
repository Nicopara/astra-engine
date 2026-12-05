#pragma once

#include "core/object/ref_counted.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/variant/variant.h"

#include <cstdint>

class AstraRegionStore : public RefCounted {
	GDCLASS(AstraRegionStore, RefCounted);

private:
	static constexpr int REGION_SIDE = 32;

	struct CellKey {
		int64_t x = 0;
		int64_t z = 0;
		bool operator==(const CellKey &o) const { return x == o.x && z == o.z; }
		static uint32_t hash(const CellKey &k) {
			uint64_t h = (uint64_t)(k.x * 73856093LL) ^ (uint64_t)(k.z * 19349663LL);
			return (uint32_t)(h ^ (h >> 32));
		}
	};

	struct ChunkKey3D {
		int64_t planet_id = 0;
		int32_t x = 0;
		int32_t y = 0;
		int32_t z = 0;
		bool operator==(const ChunkKey3D &o) const {
			return planet_id == o.planet_id && x == o.x && y == o.y && z == o.z;
		}
		static uint32_t hash(const ChunkKey3D &k) {
			uint64_t h = (uint64_t)(k.planet_id * 73856093LL) ^ (uint64_t)(k.x * 19349663LL) ^ (uint64_t)(k.y * 83492791LL) ^ (uint64_t)(k.z * 2654435761ULL);
			return (uint32_t)(h ^ (h >> 32));
		}
	};

	struct ChunkRecord3D {
		PackedByteArray payload;
		double last_sim_time = 0.0;
	};

	Mutex lock;
	String directory;
	HashMap<CellKey, PackedByteArray, CellKey> cells;
	HashMap<ChunkKey3D, ChunkRecord3D, ChunkKey3D> chunks_3d;

	static int64_t _floor_div(int64_t a, int64_t b);
	String _region_file_path(int64_t p_rx, int64_t p_rz) const;

protected:
	static void _bind_methods();

public:
	void open(const String &p_directory);
	void set_cell_delta(int64_t p_cx, int64_t p_cz, const PackedByteArray &p_payload);
	PackedByteArray get_cell_delta(int64_t p_cx, int64_t p_cz) const;
	bool has_cell_delta(int64_t p_cx, int64_t p_cz) const;
	int get_touched_sector_count() const;
	bool save_region(int64_t p_rx, int64_t p_rz);
	bool load_region(int64_t p_rx, int64_t p_rz);
	int flush_all();

	void set_chunk_delta_3d(int64_t p_planet_id, const Vector3i &p_chunk, const PackedByteArray &p_payload, double p_sim_time);
	Dictionary get_chunk_delta_3d(int64_t p_planet_id, const Vector3i &p_chunk) const;
	double get_chunk_timestamp_3d(int64_t p_planet_id, const Vector3i &p_chunk) const;
	bool save_planet_chunks(int64_t p_planet_id);
	bool load_planet_chunks(int64_t p_planet_id);
};
