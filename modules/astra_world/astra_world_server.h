#pragma once

#include "core/object/object.h"
#include "core/variant/binder_common.h"
#include "core/variant/dictionary.h"
#include "scene/3d/camera_3d.h"

class AstraWorldServer : public Object {
	GDCLASS(AstraWorldServer, Object);

public:
	enum SignificanceTier {
		TIER_CRITICAL = 0,
		TIER_HIGH = 1,
		TIER_MEDIUM = 2,
		TIER_ULTRA_FAR_IMPOSTOR = 3,
		TIER_LOW_CULLED = 4,
	};

	enum AnimRenderMode {
		RENDER_HERO_SKELETON = 0,
		RENDER_GPU_MULTIMESH = 1,
		RENDER_IMPOSTOR_8BAND = 2,
	};

	enum EntityFlags {
		FLAG_FORCE_HERO = 1 << 0,
		FLAG_VIRTUALIZED = 1 << 1,
	};

private:
	static AstraWorldServer *singleton;

protected:
	static void _bind_methods();

public:
	static AstraWorldServer *get_singleton() { return singleton; }

	AstraWorldServer();
	~AstraWorldServer();

	bool is_sphere_in_frustum(Camera3D *p_camera, const Vector3 &p_center, float p_radius) const;

	Dictionary evaluate_significance_batch(
			Camera3D *p_camera,
			const PackedVector3Array &p_positions,
			const PackedInt32Array &p_prev_render_modes,
			const PackedInt32Array &p_flags,
			float p_hero_to_gpu = 25.0f,
			float p_gpu_to_hero = 21.0f,
			float p_gpu_to_impostor = 65.0f,
			float p_impostor_to_gpu = 58.0f,
			float p_cull_distance = 180.0f,
			float p_frustum_margin = 1.6f) const;

	Dictionary compute_streaming_cells(
			const Vector3 &p_anchor_pos,
			const Vector3 &p_anchor_vel,
			float p_cell_size,
			int p_load_radius,
			int p_unload_radius,
			float p_lookahead_sec,
			float p_max_bias,
			const PackedVector2Array &p_loaded_coords) const;

	Dictionary compute_streaming_chunks_3d(
			int64_t p_planet_id,
			const Vector3 &p_anchor_pos,
			const Vector3 &p_anchor_vel,
			float p_chunk_size,
			int p_load_radius,
			int p_unload_radius,
			float p_lookahead_sec,
			float p_max_bias,
			const TypedArray<Vector3i> &p_loaded_chunks) const;

	PackedInt32Array select_evicted_ragdolls(
			const PackedInt32Array &p_handles,
			const PackedFloat32Array &p_scores,
			int p_max_active) const;
};

VARIANT_ENUM_CAST(AstraWorldServer::SignificanceTier);
VARIANT_ENUM_CAST(AstraWorldServer::AnimRenderMode);
