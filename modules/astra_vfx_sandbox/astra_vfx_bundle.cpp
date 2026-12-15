#include "astra_vfx_bundle.h"

#include "core/crypto/crypto_core.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/class_db.h"

static uint64_t _fnv1a_bytes(uint64_t h, const void *p_data, size_t p_len) {
	const uint8_t *bytes = static_cast<const uint8_t *>(p_data);
	for (size_t i = 0; i < p_len; ++i) {
		h ^= bytes[i];
		h *= 1099511628211ULL;
	}
	return h;
}

static uint64_t _fnv1a_str(uint64_t h, const String &p_str) {
	const CharString utf8 = p_str.utf8();
	if (utf8.length() > 0) {
		h = _fnv1a_bytes(h, utf8.get_data(), size_t(utf8.length()));
	}
	const uint8_t sep = 0xff;
	return _fnv1a_bytes(h, &sep, 1);
}

static String _blend_mode_to_string(int p_mode) {
	switch (p_mode) {
		case ASTRA_VFX_BLEND_ALPHA_PREMUL:
			return "alpha_premul";
		case ASTRA_VFX_BLEND_ALPHA_STRAIGHT:
			return "alpha_straight";
		case ASTRA_VFX_BLEND_ADDITIVE:
		default:
			return "additive";
	}
}

static int _blend_mode_from_string(const String &p_str) {
	const String low = p_str.to_lower().strip_edges();
	if (low == "alpha_premul" || low == "premul") {
		return ASTRA_VFX_BLEND_ALPHA_PREMUL;
	}
	if (low == "alpha_straight" || low == "alpha") {
		return ASTRA_VFX_BLEND_ALPHA_STRAIGHT;
	}
	return ASTRA_VFX_BLEND_ADDITIVE;
}

static PackedByteArray _b64_decode_bytes(const String &p_b64) {
	PackedByteArray out;
	if (p_b64.is_empty()) {
		return out;
	}
	const CharString utf8 = p_b64.utf8();
	const size_t src_len = size_t(utf8.length());
	out.resize(int64_t((src_len * 3) / 4 + 4));
	size_t decoded_len = 0;
	if (CryptoCore::b64_decode(out.ptrw(), size_t(out.size()), &decoded_len, reinterpret_cast<const uint8_t *>(utf8.get_data()), src_len) != OK) {
		out.clear();
		return out;
	}
	out.resize(int64_t(decoded_len));
	return out;
}

AstraVfxBundle::AstraVfxBundle() {
	_recompute_hash(false);
}

void AstraVfxBundle::_recompute_hash(bool p_bump_revision) {
	uint64_t h = 14695981039346656037ULL;
	h = _fnv1a_str(h, effect_name);
	h = _fnv1a_str(h, compute_glsl);
	h = _fnv1a_str(h, vertex_glsl);
	h = _fnv1a_str(h, fragment_glsl);
	if (!compute_spirv.is_empty()) {
		h = _fnv1a_bytes(h, compute_spirv.ptr(), size_t(compute_spirv.size()));
	}
	if (!vertex_spirv.is_empty()) {
		h = _fnv1a_bytes(h, vertex_spirv.ptr(), size_t(vertex_spirv.size()));
	}
	if (!fragment_spirv.is_empty()) {
		h = _fnv1a_bytes(h, fragment_spirv.ptr(), size_t(fragment_spirv.size()));
	}
	h = _fnv1a_bytes(h, &max_particles, sizeof(max_particles));
	h = _fnv1a_bytes(h, &workgroup_size, sizeof(workgroup_size));
	h = _fnv1a_bytes(h, &vertices_per_instance, sizeof(vertices_per_instance));
	h = _fnv1a_bytes(h, &blend_mode, sizeof(blend_mode));
	h = _fnv1a_bytes(h, &depth_test, sizeof(depth_test));
	h = _fnv1a_bytes(h, &scratch_buffer_bytes, sizeof(scratch_buffer_bytes));
	content_hash = h;
	if (p_bump_revision) {
		revision++;
		emit_changed();
	}
}

void AstraVfxBundle::set_effect_name(const String &p_name) {
	effect_name = p_name;
	_recompute_hash(false);
}

void AstraVfxBundle::set_source_directory(const String &p_dir) {
	source_directory = p_dir;
}

void AstraVfxBundle::set_compute_glsl(const String &p_src) {
	if (compute_glsl == p_src) {
		return;
	}
	compute_glsl = p_src;
	compute_spirv.clear();
	_recompute_hash(true);
}

void AstraVfxBundle::set_vertex_glsl(const String &p_src) {
	if (vertex_glsl == p_src) {
		return;
	}
	vertex_glsl = p_src;
	vertex_spirv.clear();
	_recompute_hash(true);
}

void AstraVfxBundle::set_fragment_glsl(const String &p_src) {
	if (fragment_glsl == p_src) {
		return;
	}
	fragment_glsl = p_src;
	fragment_spirv.clear();
	_recompute_hash(true);
}

void AstraVfxBundle::set_compute_spirv(const PackedByteArray &p_spirv) {
	compute_spirv = p_spirv;
	_recompute_hash(true);
}

void AstraVfxBundle::set_vertex_spirv(const PackedByteArray &p_spirv) {
	vertex_spirv = p_spirv;
	_recompute_hash(true);
}

void AstraVfxBundle::set_fragment_spirv(const PackedByteArray &p_spirv) {
	fragment_spirv = p_spirv;
	_recompute_hash(true);
}

void AstraVfxBundle::set_max_particles(int p_count) {
	const int clamped = MAX(1, p_count);
	if (max_particles == clamped) {
		return;
	}
	max_particles = clamped;
	_recompute_hash(true);
}

void AstraVfxBundle::set_workgroup_size(int p_size) {
	const int clamped = MAX(1, p_size);
	if (workgroup_size == clamped) {
		return;
	}
	workgroup_size = clamped;
	_recompute_hash(true);
}

void AstraVfxBundle::set_vertices_per_instance(int p_verts) {
	const int clamped = MAX(3, p_verts);
	if (vertices_per_instance == clamped) {
		return;
	}
	vertices_per_instance = clamped;
	_recompute_hash(true);
}

void AstraVfxBundle::set_blend_mode(int p_mode) {
	const int clamped = CLAMP(p_mode, int(ASTRA_VFX_BLEND_ADDITIVE), int(ASTRA_VFX_BLEND_ALPHA_STRAIGHT));
	if (blend_mode == clamped) {
		return;
	}
	blend_mode = clamped;
	_recompute_hash(true);
}

void AstraVfxBundle::set_depth_test(bool p_enable) {
	if (depth_test == p_enable) {
		return;
	}
	depth_test = p_enable;
	_recompute_hash(true);
}

void AstraVfxBundle::set_soft_depth_fade(float p_fade) {
	soft_depth_fade = MAX(0.0f, p_fade);
}

void AstraVfxBundle::set_scratch_buffer_bytes(int p_bytes) {
	const int clamped = MAX(0, p_bytes);
	if (scratch_buffer_bytes == clamped) {
		return;
	}
	scratch_buffer_bytes = clamped;
	_recompute_hash(true);
}

void AstraVfxBundle::set_user_param(int p_index, const Vector4 &p_value) {
	ERR_FAIL_INDEX(p_index, 4);
	user_params[p_index] = p_value;
}

Vector4 AstraVfxBundle::get_user_param(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, 4, Vector4());
	return user_params[p_index];
}

void AstraVfxBundle::set_baked_flipbook(const Ref<Texture2D> &p_tex) {
	baked_flipbook = p_tex;
	emit_changed();
}

void AstraVfxBundle::set_baked_material(const Ref<Material> &p_mat) {
	baked_material = p_mat;
	emit_changed();
}

bool AstraVfxBundle::has_valid_shaders() const {
	const bool has_comp = !compute_glsl.is_empty() || !compute_spirv.is_empty();
	const bool has_vert = !vertex_glsl.is_empty() || !vertex_spirv.is_empty();
	const bool has_frag = !fragment_glsl.is_empty() || !fragment_spirv.is_empty();
	return has_comp && has_vert && has_frag;
}

bool AstraVfxBundle::has_precompiled_spirv() const {
	return !compute_spirv.is_empty() && !vertex_spirv.is_empty() && !fragment_spirv.is_empty();
}

Error AstraVfxBundle::load_from_json_file(const String &p_path) {
	Error err = OK;
	const String json_text = FileAccess::get_file_as_string(p_path, &err);
	if (err != OK || json_text.is_empty()) {
		return err != OK ? err : ERR_FILE_CANT_READ;
	}

	Ref<JSON> json;
	json.instantiate();
	err = json->parse(json_text);
	if (err != OK) {
		ERR_PRINT(vformat("AstraVfxBundle JSON parse error in '%s' line %d: %s", p_path, json->get_error_line(), json->get_error_message()));
		return err;
	}

	const Variant parsed = json->get_data();
	if (parsed.get_type() != Variant::DICTIONARY) {
		return ERR_INVALID_DATA;
	}
	const Dictionary d = parsed;
	const String base_dir = p_path.get_base_dir();

	bundle_file_path = p_path;
	if (source_directory.is_empty()) {
		source_directory = base_dir;
	}
	if (d.has("source_directory")) {
		source_directory = String(d["source_directory"]);
	}
	if (d.has("name")) {
		effect_name = String(d["name"]);
	} else {
		effect_name = p_path.get_file().get_basename();
	}

	if (d.has("max_particles")) {
		max_particles = MAX(1, int(d["max_particles"]));
	}
	if (d.has("workgroup_size")) {
		workgroup_size = MAX(1, int(d["workgroup_size"]));
	}
	if (d.has("vertices_per_instance")) {
		vertices_per_instance = MAX(3, int(d["vertices_per_instance"]));
	}
	if (d.has("blend_mode")) {
		const Variant bm = d["blend_mode"];
		blend_mode = (bm.get_type() == Variant::STRING) ? _blend_mode_from_string(String(bm)) : CLAMP(int(bm), 0, 2);
	}
	if (d.has("depth_test")) {
		depth_test = bool(d["depth_test"]);
	}
	if (d.has("soft_depth_fade")) {
		soft_depth_fade = MAX(0.0f, float(double(d["soft_depth_fade"])));
	}
	if (d.has("scratch_buffer_bytes")) {
		scratch_buffer_bytes = MAX(0, int(d["scratch_buffer_bytes"]));
	}

	if (d.has("user_params") && d["user_params"].get_type() == Variant::ARRAY) {
		const Array params = d["user_params"];
		for (int i = 0; i < MIN(4, params.size()); ++i) {
			if (params[i].get_type() == Variant::ARRAY) {
				const Array row = params[i];
				user_params[i] = Vector4(
						row.size() > 0 ? float(double(row[0])) : 0.0f,
						row.size() > 1 ? float(double(row[1])) : 0.0f,
						row.size() > 2 ? float(double(row[2])) : 0.0f,
						row.size() > 3 ? float(double(row[3])) : 0.0f);
			}
		}
	}

	auto resolve_shader = [&](const char *p_rel_key, const char *p_inline_key, String &r_rel, String &r_src) {
		if (d.has(p_rel_key)) {
			r_rel = String(d[p_rel_key]);
			const String shader_path = r_rel.is_absolute_path() ? r_rel : base_dir.path_join(r_rel);
			if (FileAccess::exists(shader_path)) {
				Error rerr = OK;
				const String loaded = FileAccess::get_file_as_string(shader_path, &rerr);
				if (rerr == OK) {
					r_src = loaded;
					return;
				}
			}
		}
		if (d.has(p_inline_key)) {
			r_src = String(d[p_inline_key]);
		}
	};

	resolve_shader("compute_shader", "compute_glsl", compute_shader_rel, compute_glsl);
	resolve_shader("vertex_shader", "vertex_glsl", vertex_shader_rel, vertex_glsl);
	resolve_shader("fragment_shader", "fragment_glsl", fragment_shader_rel, fragment_glsl);

	compute_spirv = d.has("compute_spirv_b64") ? _b64_decode_bytes(String(d["compute_spirv_b64"])) : PackedByteArray();
	vertex_spirv = d.has("vertex_spirv_b64") ? _b64_decode_bytes(String(d["vertex_spirv_b64"])) : PackedByteArray();
	fragment_spirv = d.has("fragment_spirv_b64") ? _b64_decode_bytes(String(d["fragment_spirv_b64"])) : PackedByteArray();

	_recompute_hash(true);
	return OK;
}

Error AstraVfxBundle::save_to_json_file(const String &p_path) const {
	Dictionary d;
	d["schema_version"] = 1;
	d["name"] = effect_name;
	if (!source_directory.is_empty()) {
		d["source_directory"] = source_directory;
	}
	d["max_particles"] = max_particles;
	d["workgroup_size"] = workgroup_size;
	d["vertices_per_instance"] = vertices_per_instance;
	d["blend_mode"] = _blend_mode_to_string(blend_mode);
	d["depth_test"] = depth_test;
	d["soft_depth_fade"] = soft_depth_fade;
	d["scratch_buffer_bytes"] = scratch_buffer_bytes;
	d["compute_shader"] = compute_shader_rel;
	d["vertex_shader"] = vertex_shader_rel;
	d["fragment_shader"] = fragment_shader_rel;
	if (!compute_glsl.is_empty()) {
		d["compute_glsl"] = compute_glsl;
	}
	if (!vertex_glsl.is_empty()) {
		d["vertex_glsl"] = vertex_glsl;
	}
	if (!fragment_glsl.is_empty()) {
		d["fragment_glsl"] = fragment_glsl;
	}
	if (!compute_spirv.is_empty()) {
		d["compute_spirv_b64"] = CryptoCore::b64_encode_str(compute_spirv.ptr(), size_t(compute_spirv.size()));
	}
	if (!vertex_spirv.is_empty()) {
		d["vertex_spirv_b64"] = CryptoCore::b64_encode_str(vertex_spirv.ptr(), size_t(vertex_spirv.size()));
	}
	if (!fragment_spirv.is_empty()) {
		d["fragment_spirv_b64"] = CryptoCore::b64_encode_str(fragment_spirv.ptr(), size_t(fragment_spirv.size()));
	}

	Array params;
	for (int i = 0; i < 4; ++i) {
		Array row;
		row.push_back(user_params[i].x);
		row.push_back(user_params[i].y);
		row.push_back(user_params[i].z);
		row.push_back(user_params[i].w);
		params.push_back(row);
	}
	d["user_params"] = params;

	Error err = OK;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE, &err);
	if (err != OK || f.is_null()) {
		return err != OK ? err : ERR_CANT_OPEN;
	}
	f->store_string(JSON::stringify(d, "  ", false, true) + "\n");
	return f->get_error() == ERR_FILE_EOF ? OK : f->get_error();
}

Error AstraVfxBundle::reload_from_disk() {
	if (bundle_file_path.is_empty()) {
		return ERR_UNCONFIGURED;
	}
	return load_from_json_file(bundle_file_path);
}

void AstraVfxBundle::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_effect_name", "name"), &AstraVfxBundle::set_effect_name);
	ClassDB::bind_method(D_METHOD("get_effect_name"), &AstraVfxBundle::get_effect_name);
	ClassDB::bind_method(D_METHOD("set_source_directory", "dir"), &AstraVfxBundle::set_source_directory);
	ClassDB::bind_method(D_METHOD("get_source_directory"), &AstraVfxBundle::get_source_directory);
	ClassDB::bind_method(D_METHOD("set_compute_glsl", "source"), &AstraVfxBundle::set_compute_glsl);
	ClassDB::bind_method(D_METHOD("get_compute_glsl"), &AstraVfxBundle::get_compute_glsl);
	ClassDB::bind_method(D_METHOD("set_vertex_glsl", "source"), &AstraVfxBundle::set_vertex_glsl);
	ClassDB::bind_method(D_METHOD("get_vertex_glsl"), &AstraVfxBundle::get_vertex_glsl);
	ClassDB::bind_method(D_METHOD("set_fragment_glsl", "source"), &AstraVfxBundle::set_fragment_glsl);
	ClassDB::bind_method(D_METHOD("get_fragment_glsl"), &AstraVfxBundle::get_fragment_glsl);
	ClassDB::bind_method(D_METHOD("set_compute_spirv", "spirv"), &AstraVfxBundle::set_compute_spirv);
	ClassDB::bind_method(D_METHOD("get_compute_spirv"), &AstraVfxBundle::get_compute_spirv);
	ClassDB::bind_method(D_METHOD("set_vertex_spirv", "spirv"), &AstraVfxBundle::set_vertex_spirv);
	ClassDB::bind_method(D_METHOD("get_vertex_spirv"), &AstraVfxBundle::get_vertex_spirv);
	ClassDB::bind_method(D_METHOD("set_fragment_spirv", "spirv"), &AstraVfxBundle::set_fragment_spirv);
	ClassDB::bind_method(D_METHOD("get_fragment_spirv"), &AstraVfxBundle::get_fragment_spirv);
	ClassDB::bind_method(D_METHOD("set_max_particles", "max_particles"), &AstraVfxBundle::set_max_particles);
	ClassDB::bind_method(D_METHOD("get_max_particles"), &AstraVfxBundle::get_max_particles);
	ClassDB::bind_method(D_METHOD("set_workgroup_size", "workgroup_size"), &AstraVfxBundle::set_workgroup_size);
	ClassDB::bind_method(D_METHOD("get_workgroup_size"), &AstraVfxBundle::get_workgroup_size);
	ClassDB::bind_method(D_METHOD("set_vertices_per_instance", "vertices"), &AstraVfxBundle::set_vertices_per_instance);
	ClassDB::bind_method(D_METHOD("get_vertices_per_instance"), &AstraVfxBundle::get_vertices_per_instance);
	ClassDB::bind_method(D_METHOD("set_blend_mode", "blend_mode"), &AstraVfxBundle::set_blend_mode);
	ClassDB::bind_method(D_METHOD("get_blend_mode"), &AstraVfxBundle::get_blend_mode);
	ClassDB::bind_method(D_METHOD("set_depth_test", "enable"), &AstraVfxBundle::set_depth_test);
	ClassDB::bind_method(D_METHOD("get_depth_test"), &AstraVfxBundle::get_depth_test);
	ClassDB::bind_method(D_METHOD("set_soft_depth_fade", "fade"), &AstraVfxBundle::set_soft_depth_fade);
	ClassDB::bind_method(D_METHOD("get_soft_depth_fade"), &AstraVfxBundle::get_soft_depth_fade);
	ClassDB::bind_method(D_METHOD("set_scratch_buffer_bytes", "bytes"), &AstraVfxBundle::set_scratch_buffer_bytes);
	ClassDB::bind_method(D_METHOD("get_scratch_buffer_bytes"), &AstraVfxBundle::get_scratch_buffer_bytes);
	ClassDB::bind_method(D_METHOD("set_param_0", "value"), &AstraVfxBundle::set_param_0);
	ClassDB::bind_method(D_METHOD("get_param_0"), &AstraVfxBundle::get_param_0);
	ClassDB::bind_method(D_METHOD("set_param_1", "value"), &AstraVfxBundle::set_param_1);
	ClassDB::bind_method(D_METHOD("get_param_1"), &AstraVfxBundle::get_param_1);
	ClassDB::bind_method(D_METHOD("set_param_2", "value"), &AstraVfxBundle::set_param_2);
	ClassDB::bind_method(D_METHOD("get_param_2"), &AstraVfxBundle::get_param_2);
	ClassDB::bind_method(D_METHOD("set_param_3", "value"), &AstraVfxBundle::set_param_3);
	ClassDB::bind_method(D_METHOD("get_param_3"), &AstraVfxBundle::get_param_3);
	ClassDB::bind_method(D_METHOD("set_baked_flipbook", "texture"), &AstraVfxBundle::set_baked_flipbook);
	ClassDB::bind_method(D_METHOD("get_baked_flipbook"), &AstraVfxBundle::get_baked_flipbook);
	ClassDB::bind_method(D_METHOD("set_baked_material", "material"), &AstraVfxBundle::set_baked_material);
	ClassDB::bind_method(D_METHOD("get_baked_material"), &AstraVfxBundle::get_baked_material);
	ClassDB::bind_method(D_METHOD("get_content_hash"), &AstraVfxBundle::get_content_hash);
	ClassDB::bind_method(D_METHOD("get_revision"), &AstraVfxBundle::get_revision);
	ClassDB::bind_method(D_METHOD("has_valid_shaders"), &AstraVfxBundle::has_valid_shaders);
	ClassDB::bind_method(D_METHOD("has_precompiled_spirv"), &AstraVfxBundle::has_precompiled_spirv);
	ClassDB::bind_method(D_METHOD("load_from_json_file", "path"), &AstraVfxBundle::load_from_json_file);
	ClassDB::bind_method(D_METHOD("save_to_json_file", "path"), &AstraVfxBundle::save_to_json_file);
	ClassDB::bind_method(D_METHOD("reload_from_disk"), &AstraVfxBundle::reload_from_disk);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "effect_name"), "set_effect_name", "get_effect_name");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "source_directory", PROPERTY_HINT_DIR), "set_source_directory", "get_source_directory");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_particles", PROPERTY_HINT_RANGE, "1,1000000,1"), "set_max_particles", "get_max_particles");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "workgroup_size", PROPERTY_HINT_RANGE, "1,1024,1"), "set_workgroup_size", "get_workgroup_size");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "vertices_per_instance", PROPERTY_HINT_RANGE, "3,64,1"), "set_vertices_per_instance", "get_vertices_per_instance");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "blend_mode", PROPERTY_HINT_ENUM, "Additive,Alpha Premultiplied,Alpha Straight"), "set_blend_mode", "get_blend_mode");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "depth_test"), "set_depth_test", "get_depth_test");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "soft_depth_fade", PROPERTY_HINT_RANGE, "0,10,0.01"), "set_soft_depth_fade", "get_soft_depth_fade");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "scratch_buffer_bytes", PROPERTY_HINT_RANGE, "0,16777216,16"), "set_scratch_buffer_bytes", "get_scratch_buffer_bytes");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR4, "param_0"), "set_param_0", "get_param_0");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR4, "param_1"), "set_param_1", "get_param_1");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR4, "param_2"), "set_param_2", "get_param_2");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR4, "param_3"), "set_param_3", "get_param_3");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "compute_glsl", PROPERTY_HINT_MULTILINE_TEXT), "set_compute_glsl", "get_compute_glsl");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "vertex_glsl", PROPERTY_HINT_MULTILINE_TEXT), "set_vertex_glsl", "get_vertex_glsl");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "fragment_glsl", PROPERTY_HINT_MULTILINE_TEXT), "set_fragment_glsl", "get_fragment_glsl");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_BYTE_ARRAY, "compute_spirv"), "set_compute_spirv", "get_compute_spirv");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_BYTE_ARRAY, "vertex_spirv"), "set_vertex_spirv", "get_vertex_spirv");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_BYTE_ARRAY, "fragment_spirv"), "set_fragment_spirv", "get_fragment_spirv");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "baked_flipbook", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_baked_flipbook", "get_baked_flipbook");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "baked_material", PROPERTY_HINT_RESOURCE_TYPE, "Material"), "set_baked_material", "get_baked_material");
}

Ref<Resource> ResourceFormatLoaderAstraVfxBundle::load(const String &p_path, const String &p_original_path, Error *r_error, bool p_use_sub_threads, float *r_progress, CacheMode p_cache_mode) {
	Ref<AstraVfxBundle> bundle;
	bundle.instantiate();
	const Error err = bundle->load_from_json_file(p_path);
	if (r_error) {
		*r_error = err;
	}
	if (err != OK) {
		return Ref<Resource>();
	}
	return bundle;
}

void ResourceFormatLoaderAstraVfxBundle::get_recognized_extensions(List<String> *p_extensions) const {
	p_extensions->push_back("astravfx.json");
	p_extensions->push_back("astravfx");
}

bool ResourceFormatLoaderAstraVfxBundle::handles_type(const String &p_type) const {
	return p_type == "AstraVfxBundle";
}

String ResourceFormatLoaderAstraVfxBundle::get_resource_type(const String &p_path) const {
	const String lower = p_path.to_lower();
	if (lower.ends_with(".astravfx.json") || lower.ends_with(".astravfx")) {
		return "AstraVfxBundle";
	}
	return "";
}

Error ResourceFormatSaverAstraVfxBundle::save(const Ref<Resource> &p_resource, const String &p_path, uint32_t p_flags) {
	Ref<AstraVfxBundle> bundle = p_resource;
	ERR_FAIL_COND_V(bundle.is_null(), ERR_INVALID_PARAMETER);
	return bundle->save_to_json_file(p_path);
}

void ResourceFormatSaverAstraVfxBundle::get_recognized_extensions(const Ref<Resource> &p_resource, List<String> *p_extensions) const {
	if (Object::cast_to<AstraVfxBundle>(p_resource.ptr())) {
		p_extensions->push_back("astravfx.json");
		p_extensions->push_back("astravfx");
	}
}

bool ResourceFormatSaverAstraVfxBundle::recognize(const Ref<Resource> &p_resource) const {
	return Object::cast_to<AstraVfxBundle>(p_resource.ptr()) != nullptr;
}

bool ResourceFormatSaverAstraVfxBundle::recognize_path(const Ref<Resource> &p_resource, const String &p_path) const {
	if (!recognize(p_resource)) {
		return false;
	}
	const String lower = p_path.to_lower();
	return lower.ends_with(".astravfx.json") || lower.ends_with(".astravfx");
}
