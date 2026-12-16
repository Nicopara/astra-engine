#pragma once

#include "astra_vfx_types.h"

#include "core/io/resource.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/math/vector4.h"
#include "scene/resources/material.h"
#include "scene/resources/texture.h"

class AstraVfxBundle : public Resource {
	GDCLASS(AstraVfxBundle, Resource);

private:
	String effect_name = "unnamed_vfx";
	String source_directory;
	String bundle_file_path;
	String compute_shader_rel = "sim.comp.glsl";
	String vertex_shader_rel = "draw.vert.glsl";
	String fragment_shader_rel = "draw.frag.glsl";

	String compute_glsl;
	String vertex_glsl;
	String fragment_glsl;

	PackedByteArray compute_spirv;
	PackedByteArray vertex_spirv;
	PackedByteArray fragment_spirv;

	int max_particles = 512;
	int workgroup_size = 64;
	int vertices_per_instance = 6;
	int blend_mode = ASTRA_VFX_BLEND_ADDITIVE;
	bool depth_test = true;
	float soft_depth_fade = 0.25f;
	int scratch_buffer_bytes = 0;

	Vector4 user_params[4] = {
		Vector4(1.0f, 1.0f, 1.0f, 0.0f),
		Vector4(1.0f, 1.0f, 1.0f, 1.0f),
		Vector4(1.0f, 0.5f, 0.1f, 1.0f),
		Vector4(0.1f, 0.2f, 0.0f, 0.0f),
	};

	Ref<Texture2D> baked_flipbook;
	Ref<Material> baked_material;

	uint64_t content_hash = 0;
	uint64_t revision = 1;

	void _recompute_hash(bool p_bump_revision = true);

protected:
	static void _bind_methods();

public:
	AstraVfxBundle();

	void set_effect_name(const String &p_name);
	String get_effect_name() const { return effect_name; }

	void set_source_directory(const String &p_dir);
	String get_source_directory() const { return source_directory; }

	void set_bundle_file_path(const String &p_path) { bundle_file_path = p_path; }
	String get_bundle_file_path() const { return bundle_file_path; }

	void set_compute_glsl(const String &p_src);
	String get_compute_glsl() const { return compute_glsl; }

	void set_vertex_glsl(const String &p_src);
	String get_vertex_glsl() const { return vertex_glsl; }

	void set_fragment_glsl(const String &p_src);
	String get_fragment_glsl() const { return fragment_glsl; }

	void set_compute_spirv(const PackedByteArray &p_spirv);
	PackedByteArray get_compute_spirv() const { return compute_spirv; }

	void set_vertex_spirv(const PackedByteArray &p_spirv);
	PackedByteArray get_vertex_spirv() const { return vertex_spirv; }

	void set_fragment_spirv(const PackedByteArray &p_spirv);
	PackedByteArray get_fragment_spirv() const { return fragment_spirv; }

	void set_max_particles(int p_count);
	int get_max_particles() const { return max_particles; }

	void set_workgroup_size(int p_size);
	int get_workgroup_size() const { return workgroup_size; }

	void set_vertices_per_instance(int p_verts);
	int get_vertices_per_instance() const { return vertices_per_instance; }

	void set_blend_mode(int p_mode);
	int get_blend_mode() const { return blend_mode; }

	void set_depth_test(bool p_enable);
	bool get_depth_test() const { return depth_test; }

	void set_soft_depth_fade(float p_fade);
	float get_soft_depth_fade() const { return soft_depth_fade; }

	void set_scratch_buffer_bytes(int p_bytes);
	int get_scratch_buffer_bytes() const { return scratch_buffer_bytes; }

	void set_user_param(int p_index, const Vector4 &p_value);
	Vector4 get_user_param(int p_index) const;

	void set_param_0(const Vector4 &p_v) { set_user_param(0, p_v); }
	Vector4 get_param_0() const { return user_params[0]; }
	void set_param_1(const Vector4 &p_v) { set_user_param(1, p_v); }
	Vector4 get_param_1() const { return user_params[1]; }
	void set_param_2(const Vector4 &p_v) { set_user_param(2, p_v); }
	Vector4 get_param_2() const { return user_params[2]; }
	void set_param_3(const Vector4 &p_v) { set_user_param(3, p_v); }
	Vector4 get_param_3() const { return user_params[3]; }

	void set_baked_flipbook(const Ref<Texture2D> &p_tex);
	Ref<Texture2D> get_baked_flipbook() const { return baked_flipbook; }

	void set_baked_material(const Ref<Material> &p_mat);
	Ref<Material> get_baked_material() const { return baked_material; }

	uint64_t get_content_hash() const { return content_hash; }
	uint64_t get_revision() const { return revision; }
	void bump_revision() { revision++; }

	bool has_valid_shaders() const;
	bool has_precompiled_spirv() const;

	Error load_from_json_file(const String &p_path);
	Error save_to_json_file(const String &p_path) const;
	Error reload_from_disk();
};

class ResourceFormatLoaderAstraVfxBundle : public ResourceFormatLoader {
	GDSOFTCLASS(ResourceFormatLoaderAstraVfxBundle, ResourceFormatLoader);

public:
	virtual Ref<Resource> load(const String &p_path, const String &p_original_path = "", Error *r_error = nullptr, bool p_use_sub_threads = false, float *r_progress = nullptr, CacheMode p_cache_mode = CACHE_MODE_REUSE) override;
	virtual void get_recognized_extensions(List<String> *p_extensions) const override;
	virtual bool handles_type(const String &p_type) const override;
	virtual String get_resource_type(const String &p_path) const override;
	virtual ResourceUID::ID get_resource_uid(const String &p_path) const override { return ResourceUID::INVALID_ID; }
	virtual bool has_custom_uid_support() const override { return true; }
};

class ResourceFormatSaverAstraVfxBundle : public ResourceFormatSaver {
	GDSOFTCLASS(ResourceFormatSaverAstraVfxBundle, ResourceFormatSaver);

public:
	virtual Error save(const Ref<Resource> &p_resource, const String &p_path, uint32_t p_flags = 0) override;
	virtual void get_recognized_extensions(const Ref<Resource> &p_resource, List<String> *p_extensions) const override;
	virtual bool recognize(const Ref<Resource> &p_resource) const override;
	virtual bool recognize_path(const Ref<Resource> &p_resource, const String &p_path) const override;
};
