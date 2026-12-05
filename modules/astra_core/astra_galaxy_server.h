#pragma once

#include "core/math/quaternion.h"
#include "core/math/vector3.h"
#include "core/math/vector3i.h"
#include "core/object/object.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/variant/dictionary.h"

#include <cstdint>

class AstraGalaxyServer : public Object {
	GDCLASS(AstraGalaxyServer, Object);

public:
	// 1e12 meters per sector (~6.68 AU). int32 sector coords span ~226,000 light-years.
	static constexpr double GALAXY_SECTOR_SIZE = 1.0e12;

	struct GalaxyPos64 {
		Vector3i sector;
		double x = 0.0;
		double y = 0.0;
		double z = 0.0;

		void normalize();
	};

private:
	struct StarSystem {
		uint64_t id = 0;
		GalaxyPos64 origin;
	};

	struct CelestialBody {
		uint64_t id = 0;
		uint64_t parent_body_id = 0;
		uint64_t system_id = 0;
		double radius_m = 1000.0;
		double soi_radius_m = 5000.0;
		float surface_gravity = 9.81f;
		double semi_major_axis_m = 0.0;
		double eccentricity = 0.0;
		double inclination_rad = 0.0;
		double period_sec = 0.0;
		double phase0_rad = 0.0;
		double axial_tilt_rad = 0.0;
		double spin_rate_rad_s = 0.0;

		uint64_t gravity_handle = 0;
		GalaxyPos64 cached_pos;
		double cached_vx = 0.0;
		double cached_vy = 0.0;
		double cached_vz = 0.0;
		Quaternion cached_rot;
		double cached_time = -1.0e30;
	};

	struct ShipFrame {
		uint64_t id = 0;
		uint64_t parent_frame_id = 0;
		double lx = 0.0;
		double ly = 0.0;
		double lz = 0.0;
		Quaternion rot;
	};

	static AstraGalaxyServer *singleton;

	HashMap<uint64_t, StarSystem> systems;
	HashMap<uint64_t, CelestialBody> bodies;
	HashMap<uint64_t, ShipFrame> ships;
	LocalVector<uint64_t> body_order;

	uint64_t active_frame_id = 0;
	double last_sim_time = 0.0;

	void compute_body_kinematics(uint64_t p_body_id, double p_sim_time, GalaxyPos64 &r_pos, double &r_vx, double &r_vy, double &r_vz, Quaternion &r_rot);
	void compute_local_orbit(const CelestialBody &p_body, double p_sim_time, double &r_x, double &r_y, double &r_z, Quaternion &r_rot) const;
	void get_frame_world_pose(uint64_t p_frame_id, double p_sim_time, GalaxyPos64 &r_pos, double &r_vx, double &r_vy, double &r_vz, Quaternion &r_rot);

protected:
	static void _bind_methods();

public:
	static AstraGalaxyServer *get_singleton() { return singleton; }

	AstraGalaxyServer();
	~AstraGalaxyServer();

	void register_star_system(uint64_t p_system_id, const Vector3i &p_galaxy_sector, const Vector3 &p_local_offset_m = Vector3());
	void register_celestial_body(
			uint64_t p_body_id,
			uint64_t p_parent_body_id,
			uint64_t p_system_id,
			double p_radius_m,
			double p_soi_radius_m,
			float p_surface_gravity,
			double p_semi_major_axis_m,
			double p_eccentricity = 0.0,
			double p_inclination_rad = 0.0,
			double p_period_sec = 0.0,
			double p_phase0_rad = 0.0,
			double p_axial_tilt_rad = 0.0,
			double p_spin_rate_rad_s = 0.0);
	void register_ship_frame(uint64_t p_ship_id, uint64_t p_parent_frame_id, const Vector3 &p_local_pos, const Quaternion &p_rot = Quaternion());
	void update_ship_frame(uint64_t p_ship_id, uint64_t p_parent_frame_id, const Vector3 &p_local_pos, const Quaternion &p_rot = Quaternion());
	void clear_all();

	void set_active_frame(uint64_t p_frame_id) { active_frame_id = p_frame_id; }
	uint64_t get_active_frame() const { return active_frame_id; }

	void step(double p_sim_time);

	Dictionary get_body_state(uint64_t p_body_id, double p_sim_time);
	Dictionary evaluate_player_frame(uint64_t p_current_frame_id, const Vector3 &p_local_pos, const Vector3 &p_local_vel, double p_sim_time);
	Dictionary get_render_proxy(
			uint64_t p_body_id,
			uint64_t p_observer_frame_id,
			const Vector3 &p_observer_local_pos,
			double p_sim_time,
			double p_max_render_dist = 900000.0);

	int get_system_count() const { return (int)systems.size(); }
	int get_body_count() const { return (int)bodies.size(); }
};
