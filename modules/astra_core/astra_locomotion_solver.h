#pragma once

#include "core/object/ref_counted.h"
#include "core/templates/hash_set.h"
#include "core/templates/rid.h"

#include <cstdint>

class AstraLocomotionSolver : public RefCounted {
	GDCLASS(AstraLocomotionSolver, RefCounted);

private:
	static constexpr int MAX_SLIDE_ITERATIONS = 6;
	static constexpr int MAX_SLIDE_PLANES = 5;

	RID space_rid;
	RID body_rid;
	RID shape_rid;
	HashSet<RID> exclude_bodies;
	uint32_t collision_mask = 1u;

	Vector3 position;
	Vector3 velocity;
	Vector3 ground_normal = Vector3(0, 1, 0);
	Vector3 floor_velocity;
	Vector3 up_direction = Vector3(0, 1, 0);
	Basis current_basis;
	bool use_gravity_server = true;
	float radius = 0.42f;
	float height = 1.8f;
	float max_slope_angle = Math::deg_to_rad(46.0f);
	float max_step_height = 0.36f;
	float ground_snap_distance = 0.28f;
	bool grounded = false;
	bool suspended = false;

	struct SweepContacts {
		bool is_grounded = false;
		bool hit_wall = false;
		Vector3 ground_normal = Vector3(0, 1, 0);
		Vector3 floor_velocity;
		Vector3 requested_travel;
		int plane_count = 0;
		Vector3 planes[MAX_SLIDE_PLANES];
	};

	bool _sweep(Vector3 &r_pos, const Vector3 &p_motion, const Vector3 &p_up, SweepContacts &r_contacts, bool p_slide = true);
	bool _try_step(const Vector3 &p_start, const Vector3 &p_direct, const Vector3 &p_planar_motion, const Vector3 &p_up, float p_max_step, Vector3 &r_step_pos, SweepContacts &r_contacts);
	bool _is_walkable(const Vector3 &p_normal, const Vector3 &p_up) const;
	Vector3 _resolve_up(const Vector3 &p_pos) const;
	Basis _resolve_basis(const Vector3 &p_pos) const;
	static Vector3 _clip_against_planes(const Vector3 &p_vec, const Vector3 *p_planes, int p_count);

protected:
	static void _bind_methods();

public:
	~AstraLocomotionSolver();

	bool setup(const RID &p_space_rid, const Vector3 &p_position, float p_radius = 0.42f, float p_height = 1.8f, uint32_t p_collision_mask = 1u, const RID &p_exclude_body = RID());
	void dispose();

	Vector3 move_and_slide(const Vector3 &p_velocity, double p_delta);
	void teleport(const Vector3 &p_position);
	void set_suspended(bool p_suspended) { suspended = p_suspended; }
	bool is_suspended() const { return suspended; }

	// The mask of the solver's own body: what it collides with while it moves. The body keeps the mask it was
	// set up with until this is called, so a character whose mask changes must push the new mask here.
	void set_collision_mask(uint32_t p_mask);
	uint32_t get_collision_mask() const { return collision_mask; }

	Vector3 get_position() const { return position; }
	Vector3 get_velocity() const { return velocity; }
	bool is_grounded() const { return grounded; }
	Vector3 get_ground_normal() const { return ground_normal; }
	Vector3 get_floor_velocity() const { return floor_velocity; }
	Basis get_current_basis() const { return current_basis; }
	static Basis align_basis_to_up(const Basis &p_current, const Vector3 &p_target_up);

	void set_up_direction(const Vector3 &p_up) { up_direction = p_up.length_squared() > 1e-6f ? p_up.normalized() : Vector3(0, 1, 0); }
	Vector3 get_up_direction() const { return up_direction; }

	void set_use_gravity_server(bool p_enabled) { use_gravity_server = p_enabled; }
	bool is_use_gravity_server() const { return use_gravity_server; }

	void set_max_slope_angle(float p_rad) { max_slope_angle = CLAMP(p_rad, 0.0f, (float)Math::PI * 0.5f); }
	float get_max_slope_angle() const { return max_slope_angle; }

	void set_max_step_height(float p_h) { max_step_height = MAX(0.0f, p_h); }
	float get_max_step_height() const { return max_step_height; }

	void set_ground_snap_distance(float p_d) { ground_snap_distance = MAX(0.0f, p_d); }
	float get_ground_snap_distance() const { return ground_snap_distance; }
};
