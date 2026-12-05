#include "astra_world_server.h"

#include "core/object/class_db.h"
#include "core/templates/local_vector.h"

#include <algorithm>
#include <cmath>

AstraWorldServer *AstraWorldServer::singleton = nullptr;

AstraWorldServer::AstraWorldServer() {
	singleton = this;
}

AstraWorldServer::~AstraWorldServer() {
	if (singleton == this) {
		singleton = nullptr;
	}
}

bool AstraWorldServer::is_sphere_in_frustum(Camera3D *p_camera, const Vector3 &p_center, float p_radius) const {
	if (!p_camera || !p_camera->is_inside_tree()) {
		return false;
	}
	Vector<Plane> planes = p_camera->get_frustum();
	for (int i = 0; i < planes.size(); i++) {
		if (planes[i].distance_to(p_center) > p_radius) {
			return false;
		}
	}
	return true;
}

Dictionary AstraWorldServer::evaluate_significance_batch(
		Camera3D *p_camera,
		const PackedVector3Array &p_positions,
		const PackedInt32Array &p_prev_render_modes,
		const PackedInt32Array &p_flags,
		float p_hero_to_gpu,
		float p_gpu_to_hero,
		float p_gpu_to_impostor,
		float p_impostor_to_gpu,
		float p_cull_distance,
		float p_frustum_margin) const {
	Dictionary out;
	int n = p_positions.size();
	PackedInt32Array tiers;
	PackedInt32Array modes;
	PackedByteArray in_frustum_arr;
	PackedFloat32Array dist_sq_arr;
	PackedFloat32Array sig_arr;
	PackedInt32Array counts;
	counts.resize(5);
	for (int i = 0; i < 5; i++) {
		counts.write[i] = 0;
	}

	if (!p_camera || !p_camera->is_inside_tree() || n == 0) {
		out["tiers"] = tiers;
		out["render_modes"] = modes;
		out["in_frustum"] = in_frustum_arr;
		out["dist_sq"] = dist_sq_arr;
		out["significance"] = sig_arr;
		out["counts"] = counts;
		return out;
	}

	tiers.resize(n);
	modes.resize(n);
	in_frustum_arr.resize(n);
	dist_sq_arr.resize(n);
	sig_arr.resize(n);

	Vector3 cam_pos = p_camera->get_global_position();
	Vector<Plane> planes = p_camera->get_frustum();
	int plane_count = planes.size();
	const Plane *plane_ptr = planes.ptr();

	float to_gpu_sq = p_hero_to_gpu * p_hero_to_gpu;
	float to_hero_sq = p_gpu_to_hero * p_gpu_to_hero;
	float to_imp_sq = p_gpu_to_impostor * p_gpu_to_impostor;
	float from_imp_sq = p_impostor_to_gpu * p_impostor_to_gpu;
	float cull_sq = p_cull_distance * p_cull_distance;

	const Vector3 *pos_ptr = p_positions.ptr();
	const int32_t *prev_mode_ptr = p_prev_render_modes.size() >= n ? p_prev_render_modes.ptr() : nullptr;
	const int32_t *flag_ptr = p_flags.size() >= n ? p_flags.ptr() : nullptr;

	int32_t *tier_w = tiers.ptrw();
	int32_t *mode_w = modes.ptrw();
	uint8_t *frustum_w = in_frustum_arr.ptrw();
	float *dist_w = dist_sq_arr.ptrw();
	float *sig_w = sig_arr.ptrw();
	int32_t *cnt_w = counts.ptrw();

	for (int i = 0; i < n; i++) {
		Vector3 world_pos = pos_ptr[i];
		world_pos.y += 0.9f;
		float d2 = world_pos.distance_squared_to(cam_pos);
		int32_t f = flag_ptr ? flag_ptr[i] : 0;
		bool force_hero = (f & FLAG_FORCE_HERO) != 0;
		bool is_virt = (f & FLAG_VIRTUALIZED) != 0;
		int32_t prev_mode = prev_mode_ptr ? prev_mode_ptr[i] : RENDER_GPU_MULTIMESH;

		bool in_frustum = force_hero;
		if (!in_frustum) {
			in_frustum = true;
			for (int p = 0; p < plane_count; p++) {
				if (plane_ptr[p].distance_to(world_pos) > p_frustum_margin) {
					in_frustum = false;
					break;
				}
			}
		}

		dist_w[i] = d2;
		frustum_w[i] = in_frustum ? 1 : 0;

		if (force_hero) {
			tier_w[i] = TIER_CRITICAL;
			mode_w[i] = RENDER_HERO_SKELETON;
			sig_w[i] = 1.0f;
			cnt_w[0]++;
		} else if (is_virt || !in_frustum || d2 > cull_sq) {
			tier_w[i] = TIER_LOW_CULLED;
			mode_w[i] = prev_mode;
			sig_w[i] = 0.02f;
			cnt_w[4]++;
		} else if (d2 <= to_hero_sq || (prev_mode == RENDER_HERO_SKELETON && d2 <= to_gpu_sq)) {
			tier_w[i] = TIER_HIGH;
			mode_w[i] = RENDER_HERO_SKELETON;
			sig_w[i] = 0.80f;
			cnt_w[1]++;
		} else if (d2 > to_imp_sq || (prev_mode == RENDER_IMPOSTOR_8BAND && d2 > from_imp_sq)) {
			tier_w[i] = TIER_ULTRA_FAR_IMPOSTOR;
			mode_w[i] = RENDER_IMPOSTOR_8BAND;
			sig_w[i] = 0.15f;
			cnt_w[3]++;
		} else {
			tier_w[i] = TIER_MEDIUM;
			mode_w[i] = RENDER_GPU_MULTIMESH;
			sig_w[i] = CLAMP(1.0f - std::sqrt(d2) / MAX(0.001f, p_gpu_to_impostor), 0.25f, 0.65f);
			cnt_w[2]++;
		}
	}

	out["tiers"] = tiers;
	out["render_modes"] = modes;
	out["in_frustum"] = in_frustum_arr;
	out["dist_sq"] = dist_sq_arr;
	out["significance"] = sig_arr;
	out["counts"] = counts;
	return out;
}

Dictionary AstraWorldServer::compute_streaming_cells(
		const Vector3 &p_anchor_pos,
		const Vector3 &p_anchor_vel,
		float p_cell_size,
		int p_load_radius,
		int p_unload_radius,
		float p_lookahead_sec,
		float p_max_bias,
		const PackedVector2Array &p_loaded_coords) const {
	float size = MAX(1.0f, p_cell_size);
	Vector3 vel(
			std::isfinite(p_anchor_vel.x) ? p_anchor_vel.x : 0.0f,
			0.0f,
			std::isfinite(p_anchor_vel.z) ? p_anchor_vel.z : 0.0f);
	Vector3 bias = vel * MAX(0.0f, p_lookahead_sec);
	float len = Vector2(bias.x, bias.z).length();
	if (len > p_max_bias && len > 0.0f) {
		float s = MAX(0.0f, p_max_bias) / len;
		bias.x *= s;
		bias.z *= s;
	}
	Vector3 target = p_anchor_pos + bias;
	Vector2i anchor_cell(Math::floor(target.x / size), Math::floor(target.z / size));

	PackedVector2Array to_load;
	for (int dx = -p_load_radius; dx <= p_load_radius; dx++) {
		for (int dz = -p_load_radius; dz <= p_load_radius; dz++) {
			Vector2 c((real_t)(anchor_cell.x + dx), (real_t)(anchor_cell.y + dz));
			bool already = false;
			for (int i = 0; i < p_loaded_coords.size(); i++) {
				if ((int)p_loaded_coords[i].x == (int)c.x && (int)p_loaded_coords[i].y == (int)c.y) {
					already = true;
					break;
				}
			}
			if (!already) {
				to_load.push_back(c);
			}
		}
	}

	PackedVector2Array to_unload;
	for (int i = 0; i < p_loaded_coords.size(); i++) {
		int cx = (int)p_loaded_coords[i].x;
		int cz = (int)p_loaded_coords[i].y;
		int cheb = MAX(Math::abs(cx - anchor_cell.x), Math::abs(cz - anchor_cell.y));
		if (cheb > p_unload_radius) {
			to_unload.push_back(p_loaded_coords[i]);
		}
	}

	Dictionary out;
	out["anchor_cell"] = anchor_cell;
	out["to_load"] = to_load;
	out["to_unload"] = to_unload;
	return out;
}

Dictionary AstraWorldServer::compute_streaming_chunks_3d(
		int64_t p_planet_id,
		const Vector3 &p_anchor_pos,
		const Vector3 &p_anchor_vel,
		float p_chunk_size,
		int p_load_radius,
		int p_unload_radius,
		float p_lookahead_sec,
		float p_max_bias,
		const TypedArray<Vector3i> &p_loaded_chunks) const {
	float size = MAX(1.0f, p_chunk_size);
	Vector3 vel(
			std::isfinite(p_anchor_vel.x) ? p_anchor_vel.x : 0.0f,
			std::isfinite(p_anchor_vel.y) ? p_anchor_vel.y : 0.0f,
			std::isfinite(p_anchor_vel.z) ? p_anchor_vel.z : 0.0f);
	Vector3 bias = vel * MAX(0.0f, p_lookahead_sec);
	float len = bias.length();
	if (len > p_max_bias && len > 0.0f) {
		bias *= (MAX(0.0f, p_max_bias) / len);
	}
	Vector3 target = p_anchor_pos + bias;
	Vector3i anchor_chunk(
			(int)Math::floor(target.x / size),
			(int)Math::floor(target.y / size),
			(int)Math::floor(target.z / size));

	TypedArray<Vector3i> to_load;
	for (int dx = -p_load_radius; dx <= p_load_radius; dx++) {
		for (int dy = -p_load_radius; dy <= p_load_radius; dy++) {
			for (int dz = -p_load_radius; dz <= p_load_radius; dz++) {
				Vector3i c(anchor_chunk.x + dx, anchor_chunk.y + dy, anchor_chunk.z + dz);
				bool already = false;
				for (int i = 0; i < p_loaded_chunks.size(); i++) {
					if ((Vector3i)p_loaded_chunks[i] == c) {
						already = true;
						break;
					}
				}
				if (!already) {
					to_load.push_back(c);
				}
			}
		}
	}

	TypedArray<Vector3i> to_unload;
	for (int i = 0; i < p_loaded_chunks.size(); i++) {
		Vector3i lc = p_loaded_chunks[i];
		int cheb = MAX(Math::abs(lc.x - anchor_chunk.x), MAX(Math::abs(lc.y - anchor_chunk.y), Math::abs(lc.z - anchor_chunk.z)));
		if (cheb > p_unload_radius) {
			to_unload.push_back(lc);
		}
	}

	Dictionary out;
	out["planet_id"] = p_planet_id;
	out["anchor_chunk"] = anchor_chunk;
	out["to_load"] = to_load;
	out["to_unload"] = to_unload;
	return out;
}

PackedInt32Array AstraWorldServer::select_evicted_ragdolls(
		const PackedInt32Array &p_handles,
		const PackedFloat32Array &p_scores,
		int p_max_active) const {
	PackedInt32Array evicted;
	int n = MIN(p_handles.size(), p_scores.size());
	if (n <= p_max_active) {
		return evicted;
	}
	struct Candidate {
		int handle;
		float score;
	};
	LocalVector<Candidate> list;
	list.resize(n);
	for (int i = 0; i < n; i++) {
		list[i] = { p_handles[i], p_scores[i] };
	}
	std::sort(list.ptr(), list.ptr() + n, [](const Candidate &a, const Candidate &b) {
		return a.score > b.score;
	});
	for (int i = MAX(0, p_max_active); i < n; i++) {
		evicted.push_back(list[i].handle);
	}
	return evicted;
}

void AstraWorldServer::_bind_methods() {
	BIND_ENUM_CONSTANT(TIER_CRITICAL);
	BIND_ENUM_CONSTANT(TIER_HIGH);
	BIND_ENUM_CONSTANT(TIER_MEDIUM);
	BIND_ENUM_CONSTANT(TIER_ULTRA_FAR_IMPOSTOR);
	BIND_ENUM_CONSTANT(TIER_LOW_CULLED);

	BIND_ENUM_CONSTANT(RENDER_HERO_SKELETON);
	BIND_ENUM_CONSTANT(RENDER_GPU_MULTIMESH);
	BIND_ENUM_CONSTANT(RENDER_IMPOSTOR_8BAND);

	ClassDB::bind_method(D_METHOD("is_sphere_in_frustum", "camera", "center", "radius"), &AstraWorldServer::is_sphere_in_frustum);
	ClassDB::bind_method(D_METHOD("evaluate_significance_batch", "camera", "positions", "prev_render_modes", "flags", "hero_to_gpu", "gpu_to_hero", "gpu_to_impostor", "impostor_to_gpu", "cull_distance", "frustum_margin"),
			&AstraWorldServer::evaluate_significance_batch,
			DEFVAL(25.0f), DEFVAL(21.0f), DEFVAL(65.0f), DEFVAL(58.0f), DEFVAL(180.0f), DEFVAL(1.6f));
	ClassDB::bind_method(D_METHOD("compute_streaming_cells", "anchor_pos", "anchor_vel", "cell_size", "load_radius", "unload_radius", "lookahead_sec", "max_bias", "loaded_coords"),
			&AstraWorldServer::compute_streaming_cells);
	ClassDB::bind_method(D_METHOD("compute_streaming_chunks_3d", "planet_id", "anchor_pos", "anchor_vel", "chunk_size", "load_radius", "unload_radius", "lookahead_sec", "max_bias", "loaded_chunks"),
			&AstraWorldServer::compute_streaming_chunks_3d);
	ClassDB::bind_method(D_METHOD("select_evicted_ragdolls", "handles", "scores", "max_active"),
			&AstraWorldServer::select_evicted_ragdolls);
}
