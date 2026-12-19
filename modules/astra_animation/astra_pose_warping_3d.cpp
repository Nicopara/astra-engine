#include "astra_pose_warping_3d.h"

#include "core/object/class_db.h"

#ifndef PHYSICS_3D_DISABLED
#include "scene/resources/3d/world_3d.h"
#include "servers/physics_3d/direct_states/physics_direct_space_state_3d.h"
#endif

namespace {

const Vector3 WORLD_UP(0, 1, 0);

void rotate_bone(Skeleton3D *p_skeleton, int p_bone, const Vector3 &p_skeleton_axis, real_t p_angle) {
	Vector3 axis = p_skeleton_axis;
	int parent = p_skeleton->get_bone_parent(p_bone);
	if (parent >= 0) {
		const Basis parent_basis = p_skeleton->get_bone_global_pose(parent).basis;
		if (!parent_basis.is_finite() || parent_basis.determinant() == 0.0) {
			return;
		}
		axis = parent_basis.inverse().xform(axis).normalized();
	}
	const Quaternion rotation = Quaternion(axis, p_angle) * p_skeleton->get_bone_pose_rotation(p_bone);
	p_skeleton->set_bone_pose_rotation(p_bone, rotation.normalized());
}

} // namespace

void AstraPoseWarping3D::set_pelvis_bone(const StringName &p_bone) {
	pelvis_bone = p_bone;
	update_configuration_warnings();
}

StringName AstraPoseWarping3D::get_pelvis_bone() const {
	return pelvis_bone;
}

void AstraPoseWarping3D::set_spine_bones(const PackedStringArray &p_bones) {
	spine_bones = p_bones;
}

PackedStringArray AstraPoseWarping3D::get_spine_bones() const {
	return spine_bones;
}

void AstraPoseWarping3D::set_max_yaw(real_t p_angle) {
	ERR_FAIL_COND(!Math::is_finite(p_angle));
	max_yaw = CLAMP(p_angle, 0.0, Math::PI);
	yaw = CLAMP(yaw, -max_yaw, max_yaw);
	update_configuration_warnings();
}

real_t AstraPoseWarping3D::get_max_yaw() const {
	return max_yaw;
}

void AstraPoseWarping3D::set_turn_speed(real_t p_speed) {
	ERR_FAIL_COND(!Math::is_finite(p_speed));
	turn_speed = MAX(p_speed, 0.0);
}

real_t AstraPoseWarping3D::get_turn_speed() const {
	return turn_speed;
}

void AstraPoseWarping3D::set_ground_adaptation(bool p_enabled) {
	ground_adaptation = p_enabled;
	if (!ground_adaptation) {
		clear_foot_locks();
	}
}

bool AstraPoseWarping3D::is_ground_adaptation_enabled() const {
	return ground_adaptation;
}

void AstraPoseWarping3D::set_foot_locking(bool p_enabled) {
	foot_locking = p_enabled;
	if (!foot_locking) {
		clear_foot_locks();
	}
}

bool AstraPoseWarping3D::is_foot_locking_enabled() const {
	return foot_locking;
}

void AstraPoseWarping3D::set_ground_mask(uint32_t p_mask) {
	ground_mask = p_mask;
	clear_foot_locks();
}

uint32_t AstraPoseWarping3D::get_ground_mask() const {
	return ground_mask;
}

void AstraPoseWarping3D::set_foot_height(real_t p_height) {
	ERR_FAIL_COND(!Math::is_finite(p_height) || p_height < 0.0);
	foot_height = p_height;
	clear_foot_locks();
}

real_t AstraPoseWarping3D::get_foot_height() const {
	return foot_height;
}

void AstraPoseWarping3D::set_ground_excluded_body(const RID &p_body) {
	ground_excluded_body = p_body;
	clear_foot_locks();
}

void AstraPoseWarping3D::set_foot_contact(int p_leg, real_t p_contact) {
	ERR_FAIL_INDEX(p_leg, int(feet.size()));
	ERR_FAIL_COND(!Math::is_finite(p_contact));
	feet[p_leg].contact = CLAMP(p_contact, -1.0, 1.0);
}

bool AstraPoseWarping3D::is_foot_locked(int p_leg) const {
	ERR_FAIL_INDEX_V(p_leg, int(feet.size()), false);
	return feet[p_leg].locked;
}

void AstraPoseWarping3D::clear_foot_locks() {
	for (FootState &foot : feet) {
		foot.locked = false;
		foot.can_lock = true;
		foot.locked_while_moving = false;
		foot.release_weight = 0.0;
	}
}

void AstraPoseWarping3D::set_setting_count(int p_count) {
	TwoBoneIK3D::set_setting_count(p_count);
	feet.resize(tb_settings.size());
	clear_foot_locks();
}

void AstraPoseWarping3D::clear_settings() {
	TwoBoneIK3D::clear_settings();
	feet.clear();
}

void AstraPoseWarping3D::set_motion(const Vector3 &p_velocity, const Vector3 &p_animated_direction, real_t p_animated_speed, bool p_grounded) {
	ERR_FAIL_COND(!p_velocity.is_finite() || !p_animated_direction.is_finite() || !Math::is_finite(p_animated_speed));
	velocity = Vector3(p_velocity.x, 0, p_velocity.z);
	animated_direction = Vector3(p_animated_direction.x, 0, p_animated_direction.z).normalized();
	animated_speed = MAX(p_animated_speed, 0.0);
	grounded = p_grounded;
	if (!grounded) {
		was_moving = false;
		clear_foot_locks();
	}
}

void AstraPoseWarping3D::_set_active(bool p_active) {
	if (!p_active) {
		yaw = 0.0;
		was_moving = false;
		last_skeleton = ObjectID();
		clear_foot_locks();
	}
}

void AstraPoseWarping3D::_process_ik(Skeleton3D *p_skeleton, double p_delta) {
	if (!grounded) {
		yaw = 0.0;
		was_moving = false;
		last_skeleton = ObjectID();
		return;
	}

	const Transform3D space = p_skeleton->get_global_transform();
	if (!space.is_finite() || space.basis.determinant() == 0.0) {
		was_moving = false;
		clear_foot_locks();
		return;
	}
	const ObjectID current_skeleton = p_skeleton->get_instance_id();
	const bool teleported = last_skeleton == current_skeleton && last_origin.distance_squared_to(space.origin) > 0.75 * 0.75;
	last_skeleton = current_skeleton;
	last_origin = space.origin;
	if (teleported) {
		yaw = 0.0;
		was_moving = false;
		clear_foot_locks();
		return;
	}

	Vector3 stride_axis;
	real_t stride_scale = 1.0;
	const real_t speed = velocity.length();
	const bool moving = speed >= 0.05 && !animated_direction.is_zero_approx();
	if (moving) {
		const Basis world_to_skeleton = space.basis.inverse();
		const real_t angle = CLAMP(animated_direction.signed_angle_to(velocity / speed, WORLD_UP), -max_yaw, max_yaw);
		yaw = turn_speed > 0.0 ? Math::move_toward(yaw, angle, real_t(turn_speed * MAX(p_delta, 0.0))) : angle;
		_warp_orientation(p_skeleton, world_to_skeleton.xform(WORLD_UP).normalized());
		stride_scale = animated_speed > 0.05 ? CLAMP(speed / animated_speed, 0.6, 1.4) : 1.0;
		stride_axis = world_to_skeleton.xform(animated_direction.rotated(WORLD_UP, yaw)).normalized();
	} else {
		yaw = 0.0;
	}
	was_moving = moving;
	if (ground_adaptation || !Math::is_equal_approx(stride_scale, real_t(1.0))) {
		_warp_legs(p_skeleton, p_delta, stride_axis, stride_scale, space, moving);
	}
}

void AstraPoseWarping3D::_warp_orientation(Skeleton3D *p_skeleton, const Vector3 &p_up) {
	const int pelvis = p_skeleton->find_bone(pelvis_bone);
	if (pelvis < 0 || Math::is_zero_approx(yaw)) {
		return;
	}
	rotate_bone(p_skeleton, pelvis, p_up, yaw);

	// An ordered spine chain distributes counter-rotation back up to the chest.
	spine_chain.clear();
	int previous = pelvis;
	for (int i = 0; i < spine_bones.size(); i++) {
		const int bone = p_skeleton->find_bone(spine_bones[i]);
		if (bone >= 0 && p_skeleton->is_bone_parent_of(bone, previous)) {
			spine_chain.push_back(bone);
			previous = bone;
		}
	}
	for (int bone : spine_chain) {
		rotate_bone(p_skeleton, bone, p_up, -yaw / spine_chain.size());
	}
}

bool AstraPoseWarping3D::_find_ground(PhysicsDirectSpaceState3D *p_space_state, const Vector3 &p_point, Vector3 &r_contact, Vector3 &r_normal) const {
#ifndef PHYSICS_3D_DISABLED
	PS3DT::RayParameters ray;
	ray.from = p_point + WORLD_UP * 0.30;
	ray.to = p_point - WORLD_UP * 0.45;
	ray.collision_mask = ground_mask;
	if (ground_excluded_body.is_valid()) {
		ray.exclude.insert(ground_excluded_body);
	}
	PS3DT::RayResult hit;
	if (p_space_state->intersect_ray(ray, hit) && hit.normal.dot(WORLD_UP) >= 0.65) {
		r_contact = hit.position + WORLD_UP * foot_height;
		r_normal = hit.normal.normalized();
		return true;
	}
#endif
	return false;
}

void AstraPoseWarping3D::_place_foot(PhysicsDirectSpaceState3D *p_space_state, FootState &p_foot, double p_delta, bool p_moving, Vector3 &r_target, Vector3 &r_normal, real_t &r_alignment) {
	const bool was_locked = p_foot.locked;
	Vector3 floor;
	const bool on_ground = _find_ground(p_space_state, r_target, floor, r_normal);
	const real_t clearance = r_target.y - floor.y;
	const bool contacting = on_ground && (p_foot.contact >= 0.0 ? p_foot.contact >= (was_locked ? 0.25 : 0.75) : clearance <= (was_locked ? 0.085 : 0.035));
	if (!contacting) {
		p_foot.locked = false;
		p_foot.locked_while_moving = false;
		p_foot.can_lock = true;
	} else if (p_foot.locked && !p_moving && p_foot.locked_while_moving) {
		// Release locomotion-acquired anchors on moving -> stopped so the foot settles back to Idle.
		p_foot.locked = false;
		p_foot.locked_while_moving = false;
		p_foot.can_lock = true;
	}
	if (p_foot.locked) {
		Vector3 anchor_floor;
		Vector3 anchor_normal;
		const Vector3 error = r_target - p_foot.anchor;
		if (Vector2(error.x, error.z).length_squared() <= 0.30 * 0.30 &&
				Math::abs(error.y) <= 0.18 && _find_ground(p_space_state, p_foot.anchor, anchor_floor, anchor_normal) &&
				Math::abs(anchor_floor.y - p_foot.anchor.y) <= 0.05) {
			if (p_moving) {
				p_foot.locked_while_moving = true;
			}
			r_target = p_foot.anchor;
			r_normal = anchor_normal;
			r_alignment = 1.0;
			return;
		}
		p_foot.locked = false;
		p_foot.locked_while_moving = false;
		// Wait for the next swing before acquiring another stationary anchor.
		p_foot.can_lock = false;
	}

	if (was_locked) {
		p_foot.release_offset = Vector2(p_foot.anchor.x - r_target.x, p_foot.anchor.z - r_target.z).limit_length(0.30);
		p_foot.release_weight = 1.0;
	}
	if (p_foot.release_weight > 0.0) {
		// Blend horizontal release while the clip stays in control of lift-off height.
		p_foot.release_weight = MAX(p_foot.release_weight - MAX(p_delta, 0.0) / 0.08, 0.0);
		r_target.x += p_foot.release_offset.x * p_foot.release_weight;
		r_target.z += p_foot.release_offset.y * p_foot.release_weight;
	}
	if (on_ground) {
		r_alignment = contacting ? 1.0 : CLAMP(1.0 - clearance / 0.08, 0.0, 1.0);
		r_target.y = Math::lerp(r_target.y, floor.y, r_alignment);
	}
	if (foot_locking && p_foot.can_lock && contacting && p_foot.release_weight == 0.0) {
		p_foot.anchor = r_target;
		p_foot.locked = true;
		p_foot.locked_while_moving = p_moving;
	}
}

Vector3 AstraPoseWarping3D::_compute_leg_bend_direction(Skeleton3D *p_skeleton, int p_thigh, int p_knee, int p_foot, const Vector3 &p_thigh_pos, const Vector3 &p_knee_pos, const Vector3 &p_foot_pos) const {
	Vector3 animated_bend_dir;
	const Vector3 animated_leg = p_foot_pos - p_thigh_pos;
	const Vector3 animated_knee = p_knee_pos - p_thigh_pos;
	const real_t animated_len = animated_leg.length();
	if (animated_len > CMP_EPSILON) {
		const Vector3 animated_unit = animated_leg / animated_len;
		const Vector3 perp = animated_knee - animated_unit * animated_knee.dot(animated_unit);
		const real_t perp_len = perp.length();
		if (perp_len > animated_len * 0.01) {
			return perp / perp_len;
		}
		if (perp_len > CMP_EPSILON) {
			animated_bend_dir = perp / perp_len;
		}
	}

	// Fall back to the rest-pose bend plane transformed into the current parent frame.
	const Transform3D thigh_rest = p_skeleton->get_bone_global_rest(p_thigh);
	const Transform3D knee_rest = p_skeleton->get_bone_global_rest(p_knee);
	const Transform3D foot_rest = p_skeleton->get_bone_global_rest(p_foot);
	const Vector3 rest_leg = foot_rest.origin - thigh_rest.origin;
	const Vector3 rest_knee = knee_rest.origin - thigh_rest.origin;
	const real_t rest_len = rest_leg.length();
	if (rest_len > CMP_EPSILON) {
		const Vector3 rest_unit = rest_leg / rest_len;
		const Vector3 rest_perp = rest_knee - rest_unit * rest_knee.dot(rest_unit);
		const real_t rest_perp_len = rest_perp.length();
		if (rest_perp_len > MAX(rest_len * 0.001, real_t(CMP_EPSILON))) {
			Vector3 rest_bend = rest_perp / rest_perp_len;
			const int parent = p_skeleton->get_bone_parent(p_thigh);
			if (parent >= 0) {
				const Basis rest_parent_basis = p_skeleton->get_bone_global_rest(parent).basis;
				const Basis pose_parent_basis = p_skeleton->get_bone_global_pose(parent).basis;
				if (rest_parent_basis.is_finite() && rest_parent_basis.determinant() != 0.0 && pose_parent_basis.is_finite() && pose_parent_basis.determinant() != 0.0) {
					const Quaternion rest_parent_rot = rest_parent_basis.orthonormalized().get_rotation_quaternion();
					const Quaternion pose_parent_rot = pose_parent_basis.orthonormalized().get_rotation_quaternion();
					rest_bend = (pose_parent_rot * rest_parent_rot.inverse()).xform(rest_bend);
				}
			}
			if (rest_bend.length_squared() > CMP_EPSILON * CMP_EPSILON) {
				return rest_bend.normalized();
			}
		}
	}

	return animated_bend_dir;
}

void AstraPoseWarping3D::_warp_legs(Skeleton3D *p_skeleton, double p_delta, const Vector3 &p_axis, real_t p_scale, const Transform3D &p_space, bool p_moving) {
	PhysicsDirectSpaceState3D *space_state = nullptr;
#ifndef PHYSICS_3D_DISABLED
	if (ground_adaptation && ground_mask != 0 && p_skeleton->is_inside_world()) {
		space_state = p_skeleton->get_world_3d()->get_direct_space_state();
	}
#endif
	if (!space_state) {
		clear_foot_locks();
	}
	const Transform3D world_to_skeleton = p_space.affine_inverse();
	for (uint32_t i = 0; i < tb_settings.size(); i++) {
		TwoBoneIK3DSetting *leg = tb_settings[i];
		const int thigh = leg->root_bone.bone;
		const int knee = leg->middle_bone.bone;
		const int foot = leg->end_bone.bone;
		FootState &foot_state = feet[i];
		if (foot_state.bone != foot) {
			foot_state.bone = foot;
			foot_state.locked = false;
			foot_state.locked_while_moving = false;
			foot_state.can_lock = true;
			foot_state.release_weight = 0.0;
		}
		if (leg->use_virtual_end || leg->extend_end_bone || thigh < 0 || knee < 0 || foot < 0 || !p_skeleton->is_bone_parent_of(foot, knee) || !p_skeleton->is_bone_parent_of(knee, thigh)) {
			foot_state.locked = false;
			foot_state.locked_while_moving = false;
			continue;
		}
		const Transform3D foot_pose = p_skeleton->get_bone_global_pose(foot);
		const Vector3 thigh_position = p_skeleton->get_bone_global_pose(thigh).origin;
		const Vector3 knee_position = p_skeleton->get_bone_global_pose(knee).origin;
		const real_t stride_offset = p_axis.dot(foot_pose.origin - thigh_position) * (p_scale - 1.0);
		const Vector3 animated_target = foot_pose.origin + p_axis * stride_offset;
		Vector3 target = animated_target;
		Vector3 ground_normal = WORLD_UP;
		real_t ground_alignment = 0.0;
		if (space_state) {
			Vector3 world_target = p_space.xform(target);
			_place_foot(space_state, foot_state, p_delta, p_moving, world_target, ground_normal, ground_alignment);
			target = world_to_skeleton.xform(world_target);
		}
		const Vector3 target_vector = target - thigh_position;
		Vector3 pole_target = knee_position;
		bool has_pole = false;
		if (!target_vector.is_zero_approx()) {
			const Vector3 bend_dir = _compute_leg_bend_direction(p_skeleton, thigh, knee, foot, thigh_position, knee_position, foot_pose.origin);
			if (!bend_dir.is_zero_approx()) {
				const Vector3 target_unit = target_vector.normalized();
				const Vector3 perp = bend_dir - target_unit * bend_dir.dot(target_unit);
				if (perp.length_squared() > CMP_EPSILON * CMP_EPSILON) {
					const Vector3 projected_pole = perp.normalized();
					const real_t leg_length = MAX(knee_position.distance_to(thigh_position) + foot_pose.origin.distance_to(knee_position), real_t(0.1));
					pole_target = (thigh_position + target) * 0.5 + projected_pole * leg_length;
					has_pole = true;
				}
			}
		}
		const bool needs_ik = !target.is_equal_approx(foot_pose.origin) && !target_vector.is_zero_approx() && (has_pole || !target_vector.cross(knee_position - thigh_position).is_zero_approx());
		if ((!needs_ik && ground_alignment == 0.0) || !foot_pose.basis.is_finite() || foot_pose.basis.determinant() == 0.0) {
			continue;
		}

		if (needs_ik) {
			_init_joints(p_skeleton, i);
			if (!leg->is_valid()) {
				foot_state.locked = false;
				foot_state.locked_while_moving = false;
				continue;
			}
			leg->root_pos = thigh_position;
			leg->mid_pos = knee_position;
			leg->end_pos = foot_pose.origin;
			leg->cache_current_joint_rotations(p_skeleton, pole_target);
			_process_joints(p_delta, p_skeleton, leg, target, pole_target);
			// A nearly straight leg can still hold an anchor within the solver's reach tolerance.
			const Vector3 solved = p_skeleton->get_bone_global_pose(foot).origin;
			if (foot_state.locked && p_space.basis.xform(solved - target).length_squared() > 0.025 * 0.025) {
				foot_state.locked = false;
				foot_state.locked_while_moving = false;
				foot_state.can_lock = false;
				const Vector3 release = p_space.basis.xform(solved - animated_target);
				foot_state.release_offset = Vector2(release.x, release.z).limit_length(0.30);
				foot_state.release_weight = 1.0;
			}
		}
		Quaternion foot_rotation = foot_pose.basis.get_rotation_quaternion();
		if (ground_alignment > 0.0 && !ground_normal.is_equal_approx(WORLD_UP)) {
			const Vector3 local_up = world_to_skeleton.basis.xform(WORLD_UP).normalized();
			const Vector3 local_normal = world_to_skeleton.basis.xform(ground_normal).normalized();
			foot_rotation = Quaternion().slerp(Quaternion(local_up, local_normal), ground_alignment) * foot_rotation;
		}
		p_skeleton->set_bone_pose_rotation(foot, get_local_pose_rotation(p_skeleton, foot, foot_rotation));
	}
}

PackedStringArray AstraPoseWarping3D::get_configuration_warnings() const {
	PackedStringArray warnings = SkeletonModifier3D::get_configuration_warnings();
	Skeleton3D *skeleton = get_skeleton();
	if (skeleton && max_yaw > 0.0 && skeleton->find_bone(pelvis_bone) < 0) {
		warnings.push_back(RTR("Set a valid pelvis bone to enable orientation warping."));
	}
	return warnings;
}

void AstraPoseWarping3D::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name.begins_with("settings/") && (p_property.name.ends_with("/target_node") || p_property.name.ends_with("/pole_node") || p_property.name.ends_with("/use_virtual_end") || p_property.name.ends_with("/extend_end_bone"))) {
		p_property.usage &= ~PROPERTY_USAGE_EDITOR;
	}
}

void AstraPoseWarping3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_pelvis_bone", "bone"), &AstraPoseWarping3D::set_pelvis_bone);
	ClassDB::bind_method(D_METHOD("get_pelvis_bone"), &AstraPoseWarping3D::get_pelvis_bone);
	ClassDB::bind_method(D_METHOD("set_spine_bones", "bones"), &AstraPoseWarping3D::set_spine_bones);
	ClassDB::bind_method(D_METHOD("get_spine_bones"), &AstraPoseWarping3D::get_spine_bones);
	ClassDB::bind_method(D_METHOD("set_max_yaw", "angle"), &AstraPoseWarping3D::set_max_yaw);
	ClassDB::bind_method(D_METHOD("get_max_yaw"), &AstraPoseWarping3D::get_max_yaw);
	ClassDB::bind_method(D_METHOD("set_turn_speed", "speed"), &AstraPoseWarping3D::set_turn_speed);
	ClassDB::bind_method(D_METHOD("get_turn_speed"), &AstraPoseWarping3D::get_turn_speed);
	ClassDB::bind_method(D_METHOD("set_motion", "velocity", "animated_direction", "animated_speed", "grounded"), &AstraPoseWarping3D::set_motion);
	ClassDB::bind_method(D_METHOD("set_ground_adaptation", "enabled"), &AstraPoseWarping3D::set_ground_adaptation);
	ClassDB::bind_method(D_METHOD("is_ground_adaptation_enabled"), &AstraPoseWarping3D::is_ground_adaptation_enabled);
	ClassDB::bind_method(D_METHOD("set_foot_locking", "enabled"), &AstraPoseWarping3D::set_foot_locking);
	ClassDB::bind_method(D_METHOD("is_foot_locking_enabled"), &AstraPoseWarping3D::is_foot_locking_enabled);
	ClassDB::bind_method(D_METHOD("set_ground_mask", "mask"), &AstraPoseWarping3D::set_ground_mask);
	ClassDB::bind_method(D_METHOD("get_ground_mask"), &AstraPoseWarping3D::get_ground_mask);
	ClassDB::bind_method(D_METHOD("set_foot_height", "height"), &AstraPoseWarping3D::set_foot_height);
	ClassDB::bind_method(D_METHOD("get_foot_height"), &AstraPoseWarping3D::get_foot_height);
	ClassDB::bind_method(D_METHOD("set_ground_excluded_body", "body"), &AstraPoseWarping3D::set_ground_excluded_body);
	ClassDB::bind_method(D_METHOD("set_foot_contact", "leg", "contact"), &AstraPoseWarping3D::set_foot_contact);
	ClassDB::bind_method(D_METHOD("is_foot_locked", "leg"), &AstraPoseWarping3D::is_foot_locked);
	ClassDB::bind_method(D_METHOD("clear_foot_locks"), &AstraPoseWarping3D::clear_foot_locks);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "pelvis_bone"), "set_pelvis_bone", "get_pelvis_bone");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "spine_bones"), "set_spine_bones", "get_spine_bones");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_yaw", PROPERTY_HINT_RANGE, "0,180,0.1,radians_as_degrees"), "set_max_yaw", "get_max_yaw");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "turn_speed", PROPERTY_HINT_RANGE, "0,20,0.1,or_greater,suffix:rad/s"), "set_turn_speed", "get_turn_speed");
	ADD_GROUP("Ground", "");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "ground_adaptation"), "set_ground_adaptation", "is_ground_adaptation_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "foot_locking"), "set_foot_locking", "is_foot_locking_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "ground_mask", PROPERTY_HINT_LAYERS_3D_PHYSICS), "set_ground_mask", "get_ground_mask");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "foot_height", PROPERTY_HINT_RANGE, "0,0.5,0.001,or_greater,suffix:m"), "set_foot_height", "get_foot_height");
}
