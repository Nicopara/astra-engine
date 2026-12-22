#include "astra_ballistics_server.h"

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

TypedArray<Dictionary> AstraBallisticsServer::step_with_raycasts(
		const RID &p_space_rid,
		double p_delta,
		const Vector3i &p_origin_sector,
		uint32_t p_collision_mask,
		const RID &p_multimesh_rid,
		float p_visual_scale,
		bool p_use_gravity_server) {
	TypedArray<Dictionary> impacts;
	if (p_delta <= 0.0 || pool.is_empty()) {
		return impacts;
	}

	float dt = (float)MIN(p_delta, 0.25);
	PhysicsDirectSpaceState3D *space_state = nullptr;
	if (p_space_rid.is_valid() && PhysicsServer3D::get_singleton()) {
		space_state = PhysicsServer3D::get_singleton()->space_get_direct_state(p_space_rid);
	}

	int visible_count = 0;
	float *mm_dst = nullptr;
	if (p_multimesh_rid.is_valid()) {
		const int floats = (int)pool.size() * 12;
		if (mm_buffer.size() != floats) {
			mm_buffer.resize(floats);
			if (floats > 0) {
				memset(mm_buffer.ptrw(), 0, (size_t)floats * sizeof(float));
			}
			mm_buffer_resizes++;
			mm_written = 0;
		}
		mm_dst = mm_buffer.ptrw();
	}

	PS3DT::RayParameters ray_params;
	ray_params.collision_mask = p_collision_mask;
	ray_params.collide_with_bodies = true;
	ray_params.collide_with_areas = false;
	PS3DT::RayResult ray_res;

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
		Vector3 end_local = start_local + disp;

		bool hit_something = false;
		if (space_state && disp.length_squared() > 1e-8f) {
			ray_params.from = start_local;
			ray_params.to = end_local;
			if (space_state->intersect_ray(ray_params, ray_res)) {
				hit_something = true;
				p.alive = false;
				// Keys are built once: a String from a literal allocates, a copy of one doesn't.
				static const String k_projectile_index = "projectile_index";
				static const String k_position = "position";
				static const String k_normal = "normal";
				static const String k_collider_id = "collider_id";
				static const String k_shape = "shape";
				static const String k_face_index = "face_index";
				static const String k_impact_speed = "impact_speed";
				static const String k_user_data = "user_data";
				Dictionary d;
				d[k_projectile_index] = (int)i;
				d[k_position] = ray_res.position;
				d[k_normal] = ray_res.normal;
				d[k_collider_id] = (uint64_t)ray_res.collider_id;
				d[k_shape] = ray_res.shape;
				d[k_face_index] = ray_res.face_index;
				d[k_impact_speed] = p.velocity.length();
				d[k_user_data] = p.user_data;
				impacts.push_back(d);
			}
		}

		if (!hit_something) {
			p.lx += disp.x;
			p.ly += disp.y;
			p.lz += disp.z;
			_normalize_axis(p.sx, p.lx, sector_size_meters);
			_normalize_axis(p.sy, p.ly, sector_size_meters);
			_normalize_axis(p.sz, p.lz, sector_size_meters);

			if (mm_dst) {
				Vector3 fwd = p.velocity.length_squared() > 1e-6f ? p.velocity.normalized() : Vector3(0, 0, -1);
				Basis b = Basis::looking_at(fwd, Vector3(0, 1, 0)).scaled(Vector3(p_visual_scale, p_visual_scale, p_visual_scale));
				int ofs = visible_count * 12;
				float *dst = mm_dst;
				dst[ofs + 0] = (float)b.rows[0][0]; dst[ofs + 1] = (float)b.rows[0][1]; dst[ofs + 2] = (float)b.rows[0][2]; dst[ofs + 3] = end_local.x;
				dst[ofs + 4] = (float)b.rows[1][0]; dst[ofs + 5] = (float)b.rows[1][1]; dst[ofs + 6] = (float)b.rows[1][2]; dst[ofs + 7] = end_local.y;
				dst[ofs + 8] = (float)b.rows[2][0]; dst[ofs + 9] = (float)b.rows[2][1]; dst[ofs + 10] = (float)b.rows[2][2]; dst[ofs + 11] = end_local.z;
				visible_count++;
			}
		}
	}

	if (p_multimesh_rid.is_valid() && RenderingServer::get_singleton()) {
		RenderingServer *rs = RenderingServer::get_singleton();
		if (visible_count > 0) {
			// Instances the last step drew past this step's count go back to zero, as in a new buffer.
			if (mm_written > visible_count) {
				memset(mm_dst + (size_t)visible_count * 12, 0, (size_t)(mm_written - visible_count) * 12 * sizeof(float));
			}
			mm_written = visible_count;
			rs->multimesh_set_buffer(p_multimesh_rid, mm_buffer);
		}
		rs->multimesh_set_visible_instances(p_multimesh_rid, visible_count);
	}

	return impacts;
}

void AstraBallisticsServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("configure", "capacity", "sector_size_meters"), &AstraBallisticsServer::configure, DEFVAL(1024), DEFVAL(128.0));
	ClassDB::bind_method(D_METHOD("clear"), &AstraBallisticsServer::clear);
	ClassDB::bind_method(D_METHOD("get_alive_count"), &AstraBallisticsServer::get_alive_count);
	ClassDB::bind_method(D_METHOD("add_projectile", "sector", "local_pos", "velocity", "caliber_meters", "drag_coefficient", "gravity", "user_data"),
			&AstraBallisticsServer::add_projectile, DEFVAL(0.00762f), DEFVAL(0.25f), DEFVAL(9.81f), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("step_with_raycasts", "space_rid", "delta", "origin_sector", "collision_mask", "multimesh_rid", "visual_scale", "use_gravity_server"),
			&AstraBallisticsServer::step_with_raycasts, DEFVAL(UINT32_MAX), DEFVAL(RID()), DEFVAL(1.0f), DEFVAL(true));
}
