#pragma once

#include "scene/3d/two_bone_ik_3d.h"

class PhysicsDirectSpaceState3D;

class AstraPoseWarping3D : public TwoBoneIK3D {
	GDCLASS(AstraPoseWarping3D, TwoBoneIK3D);

	StringName pelvis_bone;
	PackedStringArray spine_bones;
	LocalVector<int> spine_chain;
	real_t max_yaw = Math::PI / 3.0;
	real_t turn_speed = 8.0;
	bool ground_adaptation = false;
	bool foot_locking = true;
	uint32_t ground_mask = 1;
	real_t foot_height = 0.1;
	RID ground_excluded_body;

	struct FootState {
		Vector3 anchor;
		Vector2 release_offset;
		real_t release_weight = 0.0;
		real_t contact = -1.0;
		int bone = -1;
		bool locked = false;
		bool can_lock = true;
		bool locked_while_moving = false;
	};
	LocalVector<FootState> feet;
	ObjectID last_skeleton;
	Vector3 last_origin;

	Vector3 velocity;
	Vector3 animated_direction;
	real_t animated_speed = 0.0;
	bool grounded = false;
	bool was_moving = false;
	real_t yaw = 0.0;

	void _warp_orientation(Skeleton3D *p_skeleton, const Vector3 &p_up);
	void _warp_legs(Skeleton3D *p_skeleton, double p_delta, const Vector3 &p_axis, real_t p_scale, const Transform3D &p_space, bool p_moving);
	void _place_foot(PhysicsDirectSpaceState3D *p_space_state, FootState &p_foot, double p_delta, bool p_moving, Vector3 &r_target, Vector3 &r_normal, real_t &r_alignment);
	Vector3 _compute_leg_bend_direction(Skeleton3D *p_skeleton, int p_thigh, int p_knee, int p_foot, const Vector3 &p_thigh_pos, const Vector3 &p_knee_pos, const Vector3 &p_foot_pos) const;
	bool _find_ground(PhysicsDirectSpaceState3D *p_space_state, const Vector3 &p_point, Vector3 &r_contact, Vector3 &r_normal) const;

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;
	void _set_active(bool p_active) override;
	void _process_ik(Skeleton3D *p_skeleton, double p_delta) override;

public:
	void set_pelvis_bone(const StringName &p_bone);
	StringName get_pelvis_bone() const;
	void set_spine_bones(const PackedStringArray &p_bones);
	PackedStringArray get_spine_bones() const;
	void set_max_yaw(real_t p_angle);
	real_t get_max_yaw() const;
	void set_turn_speed(real_t p_speed);
	real_t get_turn_speed() const;
	void set_ground_adaptation(bool p_enabled);
	bool is_ground_adaptation_enabled() const;
	void set_foot_locking(bool p_enabled);
	bool is_foot_locking_enabled() const;
	void set_ground_mask(uint32_t p_mask);
	uint32_t get_ground_mask() const;
	void set_foot_height(real_t p_height);
	real_t get_foot_height() const;
	void set_ground_excluded_body(const RID &p_body);
	void set_foot_contact(int p_leg, real_t p_contact);
	bool is_foot_locked(int p_leg) const;
	void clear_foot_locks();
	void set_setting_count(int p_count) override;
	void clear_settings() override;

	void set_motion(const Vector3 &p_velocity, const Vector3 &p_animated_direction, real_t p_animated_speed, bool p_grounded);
	PackedStringArray get_configuration_warnings() const override;
};
