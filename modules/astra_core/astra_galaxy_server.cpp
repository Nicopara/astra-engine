#include "astra_galaxy_server.h"

#include "astra_gravity_server.h"
#include "core/math/math_funcs.h"
#include "core/object/class_db.h"

#include <cmath>

AstraGalaxyServer *AstraGalaxyServer::singleton = nullptr;

static void normalize_axis64(int32_t &r_sector, double &r_offset, double p_sector_size) {
	double half = p_sector_size * 0.5;
	if (r_offset >= half || r_offset < -half) {
		double shift = std::round(r_offset / p_sector_size);
		r_sector += (int32_t)shift;
		r_offset -= shift * p_sector_size;
	}
}

void AstraGalaxyServer::GalaxyPos64::normalize() {
	normalize_axis64(sector.x, x, GALAXY_SECTOR_SIZE);
	normalize_axis64(sector.y, y, GALAXY_SECTOR_SIZE);
	normalize_axis64(sector.z, z, GALAXY_SECTOR_SIZE);
}

static void diff_pos64(
		const AstraGalaxyServer::GalaxyPos64 &p_a,
		const AstraGalaxyServer::GalaxyPos64 &p_b,
		double &r_dx,
		double &r_dy,
		double &r_dz) {
	r_dx = (double)(p_a.sector.x - p_b.sector.x) * AstraGalaxyServer::GALAXY_SECTOR_SIZE + (p_a.x - p_b.x);
	r_dy = (double)(p_a.sector.y - p_b.sector.y) * AstraGalaxyServer::GALAXY_SECTOR_SIZE + (p_a.y - p_b.y);
	r_dz = (double)(p_a.sector.z - p_b.sector.z) * AstraGalaxyServer::GALAXY_SECTOR_SIZE + (p_a.z - p_b.z);
}

AstraGalaxyServer::AstraGalaxyServer() {
	singleton = this;
}

AstraGalaxyServer::~AstraGalaxyServer() {
	if (singleton == this) {
		singleton = nullptr;
	}
}

void AstraGalaxyServer::register_star_system(uint64_t p_system_id, const Vector3i &p_galaxy_sector, const Vector3 &p_local_offset_m) {
	StarSystem sys;
	sys.id = p_system_id;
	sys.origin.sector = p_galaxy_sector;
	sys.origin.x = p_local_offset_m.x;
	sys.origin.y = p_local_offset_m.y;
	sys.origin.z = p_local_offset_m.z;
	sys.origin.normalize();
	systems[p_system_id] = sys;
}

void AstraGalaxyServer::register_celestial_body(
		uint64_t p_body_id,
		uint64_t p_parent_body_id,
		uint64_t p_system_id,
		double p_radius_m,
		double p_soi_radius_m,
		float p_surface_gravity,
		double p_semi_major_axis_m,
		double p_eccentricity,
		double p_inclination_rad,
		double p_period_sec,
		double p_phase0_rad,
		double p_axial_tilt_rad,
		double p_spin_rate_rad_s) {
	CelestialBody b;
	b.id = p_body_id;
	b.parent_body_id = p_parent_body_id;
	b.system_id = p_system_id;
	b.radius_m = MAX(1.0, p_radius_m);
	b.soi_radius_m = MAX(b.radius_m * 1.1, p_soi_radius_m);
	b.surface_gravity = p_surface_gravity;
	b.semi_major_axis_m = MAX(0.0, p_semi_major_axis_m);
	b.eccentricity = CLAMP(p_eccentricity, 0.0, 0.99);
	b.inclination_rad = p_inclination_rad;
	b.period_sec = p_period_sec;
	b.phase0_rad = p_phase0_rad;
	b.axial_tilt_rad = p_axial_tilt_rad;
	b.spin_rate_rad_s = p_spin_rate_rad_s;

	if (AstraGravityServer *gs = AstraGravityServer::get_singleton(); gs && p_surface_gravity > 0.0f) {
		b.gravity_handle = gs->register_planet(Vector3(), (float)b.radius_m, p_surface_gravity, (float)b.soi_radius_m, 0);
	}

	if (!bodies.has(p_body_id)) {
		body_order.push_back(p_body_id);
	}
	bodies[p_body_id] = b;
}

void AstraGalaxyServer::register_ship_frame(uint64_t p_ship_id, uint64_t p_parent_frame_id, const Vector3 &p_local_pos, const Quaternion &p_rot) {
	ShipFrame s;
	s.id = p_ship_id;
	s.parent_frame_id = p_parent_frame_id;
	s.lx = p_local_pos.x;
	s.ly = p_local_pos.y;
	s.lz = p_local_pos.z;
	s.rot = p_rot.normalized();
	ships[p_ship_id] = s;
}

void AstraGalaxyServer::update_ship_frame(uint64_t p_ship_id, uint64_t p_parent_frame_id, const Vector3 &p_local_pos, const Quaternion &p_rot) {
	if (ShipFrame *s = ships.getptr(p_ship_id)) {
		s->parent_frame_id = p_parent_frame_id;
		s->lx = p_local_pos.x;
		s->ly = p_local_pos.y;
		s->lz = p_local_pos.z;
		s->rot = p_rot.normalized();
	} else {
		register_ship_frame(p_ship_id, p_parent_frame_id, p_local_pos, p_rot);
	}
}

void AstraGalaxyServer::clear_all() {
	if (AstraGravityServer *gs = AstraGravityServer::get_singleton()) {
		for (uint32_t i = 0; i < body_order.size(); i++) {
			if (const CelestialBody *b = bodies.getptr(body_order[i]); b && b->gravity_handle != 0) {
				gs->unregister_gravity_source(b->gravity_handle);
			}
		}
	}
	systems.clear();
	bodies.clear();
	ships.clear();
	body_order.clear();
	active_frame_id = 0;
}

void AstraGalaxyServer::compute_local_orbit(const CelestialBody &p_body, double p_sim_time, double &r_x, double &r_y, double &r_z, Quaternion &r_rot) const {
	if (p_body.semi_major_axis_m <= 0.0 || p_body.period_sec <= 0.0) {
		r_x = 0.0;
		r_y = 0.0;
		r_z = 0.0;
	} else {
		double mean_anomaly = p_body.phase0_rad + (Math::TAU / p_body.period_sec) * p_sim_time;
		mean_anomaly = std::fmod(mean_anomaly, Math::TAU);
		double E = mean_anomaly;
		double e = p_body.eccentricity;
		for (int iter = 0; iter < 4; iter++) {
			double f = E - e * std::sin(E) - mean_anomaly;
			double fp = 1.0 - e * std::cos(E);
			if (std::abs(fp) > 1.0e-9) {
				E -= f / fp;
			}
		}
		double cos_e = std::cos(E);
		double sin_e = std::sin(E);
		double ox = p_body.semi_major_axis_m * (cos_e - e);
		double oz = p_body.semi_major_axis_m * std::sqrt(MAX(0.0, 1.0 - e * e)) * sin_e;

		double ci = std::cos(p_body.inclination_rad);
		double si = std::sin(p_body.inclination_rad);
		r_x = ox;
		r_y = oz * si;
		r_z = oz * ci;
	}

	Quaternion tilt(Vector3(0, 0, 1), (real_t)p_body.axial_tilt_rad);
	Quaternion spin(Vector3(0, 1, 0), (real_t)(p_body.spin_rate_rad_s * p_sim_time));
	r_rot = (tilt * spin).normalized();
}

void AstraGalaxyServer::compute_body_kinematics(uint64_t p_body_id, double p_sim_time, GalaxyPos64 &r_pos, double &r_vx, double &r_vy, double &r_vz, Quaternion &r_rot) {
	CelestialBody *b = bodies.getptr(p_body_id);
	if (!b) {
		r_pos = GalaxyPos64();
		r_vx = r_vy = r_vz = 0.0;
		r_rot = Quaternion();
		return;
	}
	if (std::abs(b->cached_time - p_sim_time) <= 1.0e-9) {
		r_pos = b->cached_pos;
		r_vx = b->cached_vx;
		r_vy = b->cached_vy;
		r_vz = b->cached_vz;
		r_rot = b->cached_rot;
		return;
	}

	GalaxyPos64 parent_pos;
	double pvx = 0.0, pvy = 0.0, pvz = 0.0;
	Quaternion parent_rot;
	if (b->parent_body_id != 0 && b->parent_body_id != p_body_id) {
		compute_body_kinematics(b->parent_body_id, p_sim_time, parent_pos, pvx, pvy, pvz, parent_rot);
	} else if (const StarSystem *sys = systems.getptr(b->system_id)) {
		parent_pos = sys->origin;
	}

	double lx = 0.0, ly = 0.0, lz = 0.0;
	Quaternion local_rot;
	compute_local_orbit(*b, p_sim_time, lx, ly, lz, local_rot);

	// Analytic finite-difference orbital velocity (0.01s symmetric)
	const double h = 0.01;
	double lx0, ly0, lz0, lx1, ly1, lz1;
	Quaternion q0, q1;
	compute_local_orbit(*b, p_sim_time - h, lx0, ly0, lz0, q0);
	compute_local_orbit(*b, p_sim_time + h, lx1, ly1, lz1, q1);
	double lvx = (lx1 - lx0) / (2.0 * h);
	double lvy = (ly1 - ly0) / (2.0 * h);
	double lvz = (lz1 - lz0) / (2.0 * h);

	r_pos = parent_pos;
	r_pos.x += lx;
	r_pos.y += ly;
	r_pos.z += lz;
	r_pos.normalize();

	r_vx = pvx + lvx;
	r_vy = pvy + lvy;
	r_vz = pvz + lvz;
	r_rot = local_rot;

	b->cached_pos = r_pos;
	b->cached_vx = r_vx;
	b->cached_vy = r_vy;
	b->cached_vz = r_vz;
	b->cached_rot = r_rot;
	b->cached_time = p_sim_time;
}

void AstraGalaxyServer::get_frame_world_pose(uint64_t p_frame_id, double p_sim_time, GalaxyPos64 &r_pos, double &r_vx, double &r_vy, double &r_vz, Quaternion &r_rot) {
	if (p_frame_id == 0) {
		r_pos = GalaxyPos64();
		r_vx = r_vy = r_vz = 0.0;
		r_rot = Quaternion();
		return;
	}
	if (bodies.has(p_frame_id)) {
		compute_body_kinematics(p_frame_id, p_sim_time, r_pos, r_vx, r_vy, r_vz, r_rot);
		return;
	}
	if (const StarSystem *sys = systems.getptr(p_frame_id)) {
		r_pos = sys->origin;
		r_vx = r_vy = r_vz = 0.0;
		r_rot = Quaternion();
		return;
	}
	if (const ShipFrame *s = ships.getptr(p_frame_id)) {
		GalaxyPos64 ppos;
		double pvx = 0.0, pvy = 0.0, pvz = 0.0;
		Quaternion prot;
		get_frame_world_pose(s->parent_frame_id, p_sim_time, ppos, pvx, pvy, pvz, prot);
		Vector3 world_off = prot.xform(Vector3((real_t)s->lx, (real_t)s->ly, (real_t)s->lz));
		r_pos = ppos;
		r_pos.x += world_off.x;
		r_pos.y += world_off.y;
		r_pos.z += world_off.z;
		r_pos.normalize();
		r_vx = pvx;
		r_vy = pvy;
		r_vz = pvz;
		r_rot = (prot * s->rot).normalized();
		return;
	}
	r_pos = GalaxyPos64();
	r_vx = r_vy = r_vz = 0.0;
	r_rot = Quaternion();
}

void AstraGalaxyServer::step(double p_sim_time) {
	last_sim_time = p_sim_time;

	GalaxyPos64 ref_pos;
	double rvx, rvy, rvz;
	Quaternion ref_rot;
	get_frame_world_pose(active_frame_id, p_sim_time, ref_pos, rvx, rvy, rvz, ref_rot);
	Quaternion inv_ref_rot = ref_rot.inverse();

	AstraGravityServer *gs = AstraGravityServer::get_singleton();

	for (uint32_t i = 0; i < body_order.size(); i++) {
		uint64_t bid = body_order[i];
		GalaxyPos64 bpos;
		double bvx, bvy, bvz;
		Quaternion brot;
		compute_body_kinematics(bid, p_sim_time, bpos, bvx, bvy, bvz, brot);

		const CelestialBody *b = bodies.getptr(bid);
		if (gs && b && b->gravity_handle != 0) {
			double dx, dy, dz;
			diff_pos64(bpos, ref_pos, dx, dy, dz);
			// Only push reasonably near bodies (within 1e7m) into float32 GravityServer
			if (std::abs(dx) < 1.0e7 && std::abs(dy) < 1.0e7 && std::abs(dz) < 1.0e7) {
				Vector3 local_center = inv_ref_rot.xform(Vector3((real_t)dx, (real_t)dy, (real_t)dz));
				gs->update_planet_center(b->gravity_handle, local_center);
			}
		}
	}
}

Dictionary AstraGalaxyServer::get_body_state(uint64_t p_body_id, double p_sim_time) {
	Dictionary out;
	if (!bodies.has(p_body_id)) {
		return out;
	}
	GalaxyPos64 pos;
	double vx, vy, vz;
	Quaternion rot;
	compute_body_kinematics(p_body_id, p_sim_time, pos, vx, vy, vz, rot);
	out["sector"] = pos.sector;
	out["local_offset"] = Vector3((real_t)pos.x, (real_t)pos.y, (real_t)pos.z);
	out["velocity"] = Vector3((real_t)vx, (real_t)vy, (real_t)vz);
	out["rotation"] = rot;
	return out;
}

Dictionary AstraGalaxyServer::evaluate_player_frame(uint64_t p_current_frame_id, const Vector3 &p_local_pos, const Vector3 &p_local_vel, double p_sim_time) {
	GalaxyPos64 cur_pos;
	double cvx, cvy, cvz;
	Quaternion cur_rot;
	get_frame_world_pose(p_current_frame_id, p_sim_time, cur_pos, cvx, cvy, cvz, cur_rot);

	Vector3 world_off = cur_rot.xform(p_local_pos);
	Vector3 world_vel = cur_rot.xform(p_local_vel);
	GalaxyPos64 player_world = cur_pos;
	player_world.x += world_off.x;
	player_world.y += world_off.y;
	player_world.z += world_off.z;
	player_world.normalize();

	double pwx = cvx + world_vel.x;
	double pwy = cvy + world_vel.y;
	double pwz = cvz + world_vel.z;

	// Choose deepest celestial body whose SOI contains the player (with 5% exit hysteresis on current body)
	uint64_t best_frame = p_current_frame_id;
	if (const CelestialBody *cur_b = bodies.getptr(p_current_frame_id)) {
		double dx, dy, dz;
		diff_pos64(player_world, cur_pos, dx, dy, dz);
		double d2 = dx * dx + dy * dy + dz * dz;
		double exit_r = cur_b->soi_radius_m * 1.05;
		if (d2 > exit_r * exit_r) {
			best_frame = cur_b->parent_body_id != 0 ? cur_b->parent_body_id : cur_b->system_id;
		}
	}

	double best_radius = 1.0e30;
	for (uint32_t i = 0; i < body_order.size(); i++) {
		uint64_t bid = body_order[i];
		const CelestialBody *b = bodies.getptr(bid);
		if (!b) {
			continue;
		}
		GalaxyPos64 bpos;
		double bvx, bvy, bvz;
		Quaternion brot;
		compute_body_kinematics(bid, p_sim_time, bpos, bvx, bvy, bvz, brot);

		double dx, dy, dz;
		diff_pos64(player_world, bpos, dx, dy, dz);
		double d2 = dx * dx + dy * dy + dz * dz;
		if (d2 <= b->soi_radius_m * b->soi_radius_m && b->soi_radius_m < best_radius) {
			best_radius = b->soi_radius_m;
			best_frame = bid;
		}
	}

	GalaxyPos64 new_pos;
	double nvx, nvy, nvz;
	Quaternion new_rot;
	get_frame_world_pose(best_frame, p_sim_time, new_pos, nvx, nvy, nvz, new_rot);
	Quaternion inv_new_rot = new_rot.inverse();

	double rdx, rdy, rdz;
	diff_pos64(player_world, new_pos, rdx, rdy, rdz);
	Vector3 out_local_pos = inv_new_rot.xform(Vector3((real_t)rdx, (real_t)rdy, (real_t)rdz));
	Vector3 out_local_vel = inv_new_rot.xform(Vector3((real_t)(pwx - nvx), (real_t)(pwy - nvy), (real_t)(pwz - nvz)));

	active_frame_id = best_frame;

	Dictionary out;
	out["frame_id"] = best_frame;
	out["local_pos"] = out_local_pos;
	out["local_vel"] = out_local_vel;
	out["switched"] = (best_frame != p_current_frame_id);
	return out;
}

Dictionary AstraGalaxyServer::get_render_proxy(
		uint64_t p_body_id,
		uint64_t p_observer_frame_id,
		const Vector3 &p_observer_local_pos,
		double p_sim_time,
		double p_max_render_dist) {
	Dictionary out;
	const CelestialBody *b = bodies.getptr(p_body_id);
	if (!b) {
		return out;
	}

	GalaxyPos64 obs_pos;
	double ovx, ovy, ovz;
	Quaternion obs_rot;
	get_frame_world_pose(p_observer_frame_id, p_sim_time, obs_pos, ovx, ovy, ovz, obs_rot);
	Vector3 obs_off = obs_rot.xform(p_observer_local_pos);
	obs_pos.x += obs_off.x;
	obs_pos.y += obs_off.y;
	obs_pos.z += obs_off.z;
	obs_pos.normalize();

	GalaxyPos64 bpos;
	double bvx, bvy, bvz;
	Quaternion brot;
	compute_body_kinematics(p_body_id, p_sim_time, bpos, bvx, bvy, bvz, brot);

	double dx, dy, dz;
	diff_pos64(bpos, obs_pos, dx, dy, dz);
	double dist = std::sqrt(dx * dx + dy * dy + dz * dz);

	Quaternion inv_obs = obs_rot.inverse();
	double max_d = MAX(1000.0, p_max_render_dist);
	bool proxy = dist > max_d;
	double scale = proxy && dist > 1.0e-6 ? (max_d / dist) : 1.0;

	Vector3 rel_world((real_t)(dx * scale), (real_t)(dy * scale), (real_t)(dz * scale));
	Vector3 rel_local = inv_obs.xform(rel_world);
	double apparent_radius = MAX(0.5, b->radius_m * scale);

	out["position"] = rel_local;
	out["rotation"] = (inv_obs * brot).normalized();
	out["scale"] = (real_t)scale;
	out["apparent_radius"] = apparent_radius;
	out["distance_meters"] = dist;
	out["in_proxy_mode"] = proxy;
	return out;
}

void AstraGalaxyServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("register_star_system", "system_id", "galaxy_sector", "local_offset_m"), &AstraGalaxyServer::register_star_system, DEFVAL(Vector3()));
	ClassDB::bind_method(D_METHOD("register_celestial_body", "body_id", "parent_body_id", "system_id", "radius_m", "soi_radius_m", "surface_gravity", "semi_major_axis_m", "eccentricity", "inclination_rad", "period_sec", "phase0_rad", "axial_tilt_rad", "spin_rate_rad_s"), &AstraGalaxyServer::register_celestial_body, DEFVAL(0.0), DEFVAL(0.0), DEFVAL(0.0), DEFVAL(0.0), DEFVAL(0.0), DEFVAL(0.0));
	ClassDB::bind_method(D_METHOD("register_ship_frame", "ship_id", "parent_frame_id", "local_pos", "rot"), &AstraGalaxyServer::register_ship_frame, DEFVAL(Quaternion()));
	ClassDB::bind_method(D_METHOD("update_ship_frame", "ship_id", "parent_frame_id", "local_pos", "rot"), &AstraGalaxyServer::update_ship_frame, DEFVAL(Quaternion()));
	ClassDB::bind_method(D_METHOD("clear_all"), &AstraGalaxyServer::clear_all);
	ClassDB::bind_method(D_METHOD("set_active_frame", "frame_id"), &AstraGalaxyServer::set_active_frame);
	ClassDB::bind_method(D_METHOD("get_active_frame"), &AstraGalaxyServer::get_active_frame);
	ClassDB::bind_method(D_METHOD("step", "sim_time"), &AstraGalaxyServer::step);
	ClassDB::bind_method(D_METHOD("get_body_state", "body_id", "sim_time"), &AstraGalaxyServer::get_body_state);
	ClassDB::bind_method(D_METHOD("evaluate_player_frame", "current_frame_id", "local_pos", "local_vel", "sim_time"), &AstraGalaxyServer::evaluate_player_frame);
	ClassDB::bind_method(D_METHOD("get_render_proxy", "body_id", "observer_frame_id", "observer_local_pos", "sim_time", "max_render_dist"), &AstraGalaxyServer::get_render_proxy, DEFVAL(900000.0));
	ClassDB::bind_method(D_METHOD("get_system_count"), &AstraGalaxyServer::get_system_count);
	ClassDB::bind_method(D_METHOD("get_body_count"), &AstraGalaxyServer::get_body_count);
}
