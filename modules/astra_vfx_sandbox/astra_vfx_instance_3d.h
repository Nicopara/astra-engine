#pragma once

#include "astra_vfx_bundle.h"
#include "astra_vfx_types.h"

#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/node_3d.h"
#include "scene/resources/3d/primitive_meshes.h"

class AstraVfxInstance3D : public Node3D {
	GDCLASS(AstraVfxInstance3D, Node3D);

private:
	uint32_t instance_id = 0u;
	Ref<AstraVfxBundle> bundle;

	bool playing = true;
	bool loop = true;
	float time_scale = 1.0f;
	float sim_time = 0.0f;
	uint32_t frame_index = 0u;
	uint32_t seed = 1u;
	uint32_t render_layers = 1u;
	int fallback_mode = ASTRA_VFX_FALLBACK_AUTO_TIER;

	Vector4 user_params[4] = {
		Vector4(1.35f, 2.2f, 2.8f, 0.0f),
		Vector4(0.25f, 0.78f, 1.0f, 2.4f),
		Vector4(1.0f, 0.42f, 0.12f, 1.0f),
		Vector4(0.08f, 0.16f, 0.0f, 0.0f),
	};
	bool params_overridden = false;

	MeshInstance3D *fallback_mesh = nullptr;
	Ref<QuadMesh> fallback_quad;

	bool _should_use_fallback() const;
	void _sync_fallback_visual(bool p_use_fallback);
	void _sync_to_server(float p_delta);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	AstraVfxInstance3D();

	uint32_t get_sandbox_instance_id() const { return instance_id; }

	void set_bundle(const Ref<AstraVfxBundle> &p_bundle);
	Ref<AstraVfxBundle> get_bundle() const { return bundle; }

	void set_playing(bool p_playing);
	bool is_playing() const { return playing; }

	void set_loop(bool p_loop) { loop = p_loop; }
	bool is_looping() const { return loop; }

	void set_time_scale(float p_scale) { time_scale = p_scale; }
	float get_time_scale() const { return time_scale; }

	void set_seed(uint32_t p_seed) { seed = p_seed; }
	uint32_t get_seed() const { return seed; }

	void set_render_layers(uint32_t p_layers);
	uint32_t get_render_layers() const { return render_layers; }

	void set_fallback_mode(int p_mode);
	int get_fallback_mode() const { return fallback_mode; }

	void set_param_0(const Vector4 &p_v);
	Vector4 get_param_0() const { return user_params[0]; }
	void set_param_1(const Vector4 &p_v);
	Vector4 get_param_1() const { return user_params[1]; }
	void set_param_2(const Vector4 &p_v);
	Vector4 get_param_2() const { return user_params[2]; }
	void set_param_3(const Vector4 &p_v);
	Vector4 get_param_3() const { return user_params[3]; }

	void restart();
	void step_manual(float p_delta);
	Error reload_bundle();
};
