#include "astra_ballistics_server.h"

#include "astra_ballistics_step_result.h"
#include "astra_gravity_server.h"

#include "core/object/class_db.h"
#include "servers/physics_3d/physics_server_3d.h"
#include "servers/rendering/rendering_server.h"

#include <cmath>
#include <cstring>

AstraBallisticsServer *AstraBallisticsServer::singleton = nullptr;

AstraBallisticsServer::AstraBallisticsServer() {
	singleton = this;
	pool.reserve(capacity);
	segments.reserve(capacity);
#ifdef MODULE_ASTRA_PHYSX_ABI_ENABLED
	ray_queries.reserve(capacity);
	ray_results.reserve(capacity);
#endif
	mm_buf.resize(capacity * 12);
}

AstraBallisticsServer::~AstraBallisticsServer() {
	if (singleton == this) {
		singleton = nullptr;
	}
}

void AstraBallisticsServer::_normalize_axis(int64_t &r_sector, double &r_local, double p_sector_size) {
	if (r_local >= p_sector_size || r_local < 0.0) {
		double shift = std::floor(r_local / p_sector_size);
		r_sector += (int64_t)shift;
		r_local -= shift * p_sector_size;
	}
}

void AstraBallisticsServer::configure(int p_capacity, double p_sector_size_meters) {
	ERR_FAIL_COND(p_capacity < 1 || p_sector_size_meters <= 0.0);
	capacity = p_capacity;
	sector_size_meters = p_sector_size_meters;
	pool.clear();
	pool.reserve(capacity);
	segments.clear();
	segments.reserve(capacity);
#ifdef MODULE_ASTRA_PHYSX_ABI_ENABLED
	ray_queries.clear();
	ray_queries.reserve(capacity);
	ray_results.clear();
	ray_results.reserve(capacity);
#endif
	mm_buf.resize(capacity * 12);
}

void AstraBallisticsServer::clear() {
	pool.clear();
}

int AstraBallisticsServer::get_alive_count() const {
	int c = 0;
	for (uint32_t i = 0; i < pool.size(); i++) {
		if (pool[i].alive) {
			c++;
		}
	}
	return c;
}

int AstraBallisticsServer::add_projectile(
		const Vector3i &p_sector,
		const Vector3 &p_local_pos,
		const Vector3 &p_velocity,
		float p_caliber_meters,
		float p_drag_coefficient,
		float p_gravity,
		uint32_t p_user_data) {
	Projectile p;
	p.sx = p_sector.x;
	p.sy = p_sector.y;
	p.sz = p_sector.z;
	p.lx = p_local_pos.x;
	p.ly = p_local_pos.y;
	p.lz = p_local_pos.z;
	_normalize_axis(p.sx, p.lx, sector_size_meters);
	_normalize_axis(p.sy, p.ly, sector_size_meters);
	_normalize_axis(p.sz, p.lz, sector_size_meters);
	p.velocity = p_velocity;
	p.caliber_meters = p_caliber_meters;
	p.drag_coefficient = p_drag_coefficient;
	p.gravity = p_gravity;
	p.alive = true;
	p.user_data = p_user_data;

	for (uint32_t i = 0; i < pool.size(); i++) {
		if (!pool[i].alive) {
			pool[i] = p;
			return (int)i;
		}
	}
	if ((int)pool.size() >= capacity) {
		return -1;
	}
	int idx = (int)pool.size();
	pool.push_back(p);
	return idx;
}

bool AstraBallisticsServer::_physx_batch_available() const {
#ifdef MODULE_ASTRA_PHYSX_ABI_ENABLED
	// The ABI export is only live when a PhysX-enabled build with the ABI module
	// is active; it reports 0 otherwise.
	return astra_physx_abi_version() != 0;
#else
	return false;
#endif
}

Ref<AstraBallisticsStepResult> AstraBallisticsServer::_acquire_step_result() {
	// Reuse a result whose only remaining owner is the pool: a reference count
	// of 1 means every caller has released it, so refilling its packed arrays
	// in place cannot mutate a result a caller still holds.
	for (uint32_t i = 0; i < result_pool.size(); i++) {
		if (result_pool[i].is_valid() && result_pool[i]->get_reference_count() == 1) {
			return result_pool[i];
		}
	}
	if (result_pool.size() < RESULT_POOL_MAX) {
		Ref<AstraBallisticsStepResult> fresh = memnew(AstraBallisticsStepResult);
		result_pool.push_back(fresh);
		return fresh;
	}
	// Every pooled result is still held by a caller: hand out a fresh,
	// unretained one. The pool bound is never exceeded and the caller still
	// gets one output object for this call, not one per impact.
	return memnew(AstraBallisticsStepResult);
}

Ref<AstraBallisticsStepResult> AstraBallisticsServer::step_with_raycasts(
		const RID &p_space_rid,
		double p_delta,
		const Vector3i &p_origin_sector,
		uint32_t p_collision_mask,
		const RID &p_multimesh_rid,
		float p_visual_scale,
		bool p_use_gravity_server) {
	Ref<AstraBallisticsStepResult> result = _acquire_step_result();
	last_step_backend = "none";
	if (p_delta <= 0.0 || pool.is_empty()) {
		// A reused result still carries the previous step's impacts; hand the
		// caller an empty one without replacing the pooled object.
		result->projectile_indices_buf().resize(0);
		result->positions_buf().resize(0);
		result->normals_buf().resize(0);
		result->impact_speeds_buf().resize(0);
		result->user_data_buf().resize(0);
		return result;
	}

	float dt = (float)MIN(p_delta, 0.25);

	// Phase 1: integrate every live projectile and record its swept segment.
	segments.clear();
	for (uint32_t i = 0; i < pool.size(); i++) {
		Projectile &p = pool[i];
		if (!p.alive) {
			continue;
		}

		Vector3 start_local(
				(float)((double)(p.sx - p_origin_sector.x) * sector_size_meters + p.lx),
				(float)((double)(p.sy - p_origin_sector.y) * sector_size_meters + p.ly),
				(float)((double)(p.sz - p_origin_sector.z) * sector_size_meters + p.lz));

		// Quadratic aerodynamic drag + gravity
		float speed = p.velocity.length();
		if (speed > 0.001f && p.drag_coefficient > 0.0f) {
			float area = 0.25f * (float)Math::PI * p.caliber_meters * p.caliber_meters;
			float decel = 0.5f * 1.225f * p.drag_coefficient * area * speed * speed / MAX(0.001f, p.caliber_meters * 1.2f);
			float new_speed = MAX(0.0f, speed - decel * dt);
			p.velocity *= (new_speed / speed);
		}
		if (p_use_gravity_server && AstraGravityServer::get_singleton() && AstraGravityServer::get_singleton()->get_source_count() > 0) {
			Vector3 g_vec = AstraGravityServer::get_singleton()->get_gravity(start_local);
			p.velocity += g_vec * (p.gravity / 9.81f) * dt;
		} else {
			p.velocity.y -= p.gravity * dt;
		}

		Vector3 disp = p.velocity * dt;
		Segment s;
		s.pool_index = i;
		s.start = start_local;
		s.end = start_local + disp;
		s.length = disp.length();
		segments.push_back(s);
	}

	// Phase 2: resolve the swept segments. One in-process PhysX raycast batch when
	// a PhysX-enabled build with the ABI is active; otherwise one generic direct
	// space state raycast per segment (Jolt / generic Godot, inactive PhysX, or
	// non-PhysX builds).
	bool use_physx_batch = !force_generic_raycasts && p_space_rid.is_valid() && _physx_batch_available();
	if (use_physx_batch) {
#ifdef MODULE_ASTRA_PHYSX_ABI_ENABLED
		const int32_t n = (int32_t)segments.size();
		ray_queries.resize(n);
		ray_results.resize(n);
		// Static world geometry (heightfields + SDF volumes) and dynamic bodies
		// with both-sided mesh hits: the same coverage as the generic path's
		// RayParameters defaults (collide_with_bodies = true, hit_back_faces = true).
		constexpr uint32_t batch_flags = ARCH_RAY_INCLUDE_HEIGHTFIELDS | ARCH_RAY_INCLUDE_SDF_VOLUMES |
				ARCH_RAY_INCLUDE_DYNAMIC_BODIES | ARCH_RAY_HIT_BACK_FACES;
		AstraRayQuery *q = ray_queries.ptr();
		for (int32_t i = 0; i < n; i++) {
			const Segment &s = segments[i];
			const Vector3 seg = s.end - s.start;
			q[i] = AstraRayQuery{};
			q[i].origin = { (float)s.start.x, (float)s.start.y, (float)s.start.z };
			q[i].direction = { (float)seg.x, (float)seg.y, (float)seg.z };
			q[i].max_distance = s.length;
			q[i].collision_mask = p_collision_mask;
			q[i].exclude_body = 0;
			q[i].flags = batch_flags;
		}
		// Synchronous: astra_physx_raycast_batch blocks until the physics thread
		// has filled ray_results (run_on_physics_thread with wait), so the
		// results are valid on return.
		const int32_t rc = astra_physx_raycast_batch(p_space_rid.get_id(), ray_queries.ptr(), ray_results.ptr(), n);
		if (rc >= 0) {
			last_step_backend = "physx";
			const AstraRayHitResult *hits = ray_results.ptr();
			for (int32_t i = 0; i < n; i++) {
				if ((hits[i].flags & ARCH_HIT_FLAG_HIT) != 0) {
					segments[i].hit = true;
					segments[i].hit_position = Vector3(hits[i].position.x, hits[i].position.y, hits[i].position.z);
					segments[i].hit_normal = Vector3(hits[i].normal.x, hits[i].normal.y, hits[i].normal.z);
				}
			}
		} else {
			// Space unknown to the PhysX server (e.g. it came from another
			// engine or the server is shutting down): this step falls back to
			// the generic path below.
			use_physx_batch = false;
		}
#else
		CRASH_NOW_MSG("PhysX batch path requires MODULE_ASTRA_PHYSX_ABI_ENABLED");
#endif
	}

	if (!use_physx_batch) {
		PhysicsDirectSpaceState3D *space_state = nullptr;
		if (p_space_rid.is_valid() && PhysicsServer3D::get_singleton()) {
			space_state = PhysicsServer3D::get_singleton()->space_get_direct_state(p_space_rid);
		}
		if (space_state) {
			last_step_backend = "generic";
			PS3DT::RayParameters ray_params;
			ray_params.collision_mask = p_collision_mask;
			ray_params.collide_with_bodies = true;
			ray_params.collide_with_areas = false;
			PS3DT::RayResult ray_res;
			for (uint32_t i = 0; i < segments.size(); i++) {
				Segment &s = segments[i];
				if (s.length * s.length <= 1e-8f) {
					continue;
				}
				ray_params.from = s.start;
				ray_params.to = s.end;
				if (space_state->intersect_ray(ray_params, ray_res)) {
					s.hit = true;
					s.hit_position = ray_res.position;
					s.hit_normal = ray_res.normal;
				}
			}
		}
	}

	// Phase 3: apply impacts, advance survivors, fill the packed SoA result in
	// place, and upload one packed MultiMesh buffer.
	if (p_multimesh_rid.is_valid()) {
		if ((int)mm_buf.size() != (int)pool.size() * 12) {
			mm_buf.resize((int)pool.size() * 12);
		}
	}

	// Size the result arrays once to the worst case (one impact per segment),
	// fill by index, then trim to the actual impact count. A reused, warmed
	// result with the same segment count reallocates nothing.
	const int32_t seg_count = (int32_t)segments.size();
	PackedInt32Array &out_indices = result->projectile_indices_buf();
	PackedVector3Array &out_positions = result->positions_buf();
	PackedVector3Array &out_normals = result->normals_buf();
	PackedFloat32Array &out_speeds = result->impact_speeds_buf();
	PackedInt64Array &out_user_data = result->user_data_buf();
	out_indices.resize(seg_count);
	out_positions.resize(seg_count);
	out_normals.resize(seg_count);
	out_speeds.resize(seg_count);
	out_user_data.resize(seg_count);

	int32_t impact_count = 0;
	int visible_count = 0;
	for (uint32_t i = 0; i < segments.size(); i++) {
		Segment &s = segments[i];
		Projectile &p = pool[s.pool_index];
		if (s.hit) {
			p.alive = false;
			out_indices.set(impact_count, (int32_t)s.pool_index);
			out_positions.set(impact_count, s.hit_position);
			out_normals.set(impact_count, s.hit_normal);
			out_speeds.set(impact_count, p.velocity.length());
			out_user_data.set(impact_count, (int64_t)p.user_data);
			impact_count++;
			continue;
		}

		// Advance the survivor in double precision sector space.
		const Vector3 disp = s.end - s.start;
		p.lx += disp.x;
		p.ly += disp.y;
		p.lz += disp.z;
		_normalize_axis(p.sx, p.lx, sector_size_meters);
		_normalize_axis(p.sy, p.ly, sector_size_meters);
		_normalize_axis(p.sz, p.lz, sector_size_meters);

		if (p_multimesh_rid.is_valid()) {
			Vector3 fwd = p.velocity.length_squared() > 1e-6f ? p.velocity.normalized() : Vector3(0, 0, -1);
			Basis b = Basis::looking_at(fwd, Vector3(0, 1, 0)).scaled(Vector3(p_visual_scale, p_visual_scale, p_visual_scale));
			int ofs = visible_count * 12;
			float *dst = mm_buf.ptrw();
			dst[ofs + 0] = (float)b.rows[0][0]; dst[ofs + 1] = (float)b.rows[0][1]; dst[ofs + 2] = (float)b.rows[0][2]; dst[ofs + 3] = s.end.x;
			dst[ofs + 4] = (float)b.rows[1][0]; dst[ofs + 5] = (float)b.rows[1][1]; dst[ofs + 6] = (float)b.rows[1][2]; dst[ofs + 7] = s.end.y;
			dst[ofs + 8] = (float)b.rows[2][0]; dst[ofs + 9] = (float)b.rows[2][1]; dst[ofs + 10] = (float)b.rows[2][2]; dst[ofs + 11] = s.end.z;
			visible_count++;
		}
	}

	// Trim to the actual impact count (no-op when every segment hit).
	if (impact_count < seg_count) {
		out_indices.resize(impact_count);
		out_positions.resize(impact_count);
		out_normals.resize(impact_count);
		out_speeds.resize(impact_count);
		out_user_data.resize(impact_count);
	}

	if (p_multimesh_rid.is_valid() && RenderingServer::get_singleton()) {
		RenderingServer *rs = RenderingServer::get_singleton();
		const int instance_count = rs->multimesh_get_instance_count(p_multimesh_rid);
		if (instance_count > 0) {
			const int upload_count = MIN(visible_count, instance_count);
			if (upload_count > 0) {
				const int upload_size = instance_count * 12;
				if (mm_upload_buf.size() != upload_size) {
					mm_upload_buf.resize_initialized(upload_size);
				}
				const int copy_floats = upload_count * 12;
				memcpy(mm_upload_buf.ptrw(), mm_buf.ptr(), copy_floats * sizeof(float));
				rs->multimesh_set_buffer(p_multimesh_rid, mm_upload_buf);
			}
			rs->multimesh_set_visible_instances(p_multimesh_rid, upload_count);
		}
	}

	return result;
}

void AstraBallisticsServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("configure", "capacity", "sector_size_meters"), &AstraBallisticsServer::configure, DEFVAL(1024), DEFVAL(128.0));
	ClassDB::bind_method(D_METHOD("clear"), &AstraBallisticsServer::clear);
	ClassDB::bind_method(D_METHOD("get_alive_count"), &AstraBallisticsServer::get_alive_count);
	ClassDB::bind_method(D_METHOD("add_projectile", "sector", "local_pos", "velocity", "caliber_meters", "drag_coefficient", "gravity", "user_data"),
			&AstraBallisticsServer::add_projectile, DEFVAL(0.00762f), DEFVAL(0.25f), DEFVAL(9.81f), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("step_with_raycasts", "space_rid", "delta", "origin_sector", "collision_mask", "multimesh_rid", "visual_scale", "use_gravity_server"),
			&AstraBallisticsServer::step_with_raycasts, DEFVAL(UINT32_MAX), DEFVAL(RID()), DEFVAL(1.0f), DEFVAL(true));
	ClassDB::bind_method(D_METHOD("set_force_generic_raycasts", "force"), &AstraBallisticsServer::set_force_generic_raycasts);
	ClassDB::bind_method(D_METHOD("get_force_generic_raycasts"), &AstraBallisticsServer::get_force_generic_raycasts);
	ClassDB::bind_method(D_METHOD("get_last_step_backend"), &AstraBallisticsServer::get_last_step_backend);
}
