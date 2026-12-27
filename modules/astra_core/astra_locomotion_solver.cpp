#include "astra_locomotion_solver.h"

#include "astra_gravity_server.h"

#include "core/object/class_db.h"
#include "servers/physics_3d/physics_server_3d.h"

AstraLocomotionSolver::~AstraLocomotionSolver() {
	dispose();
}

bool AstraLocomotionSolver::setup(const RID &p_space_rid, const Vector3 &p_position, float p_radius, float p_height, uint32_t p_collision_mask, const RID &p_exclude_body) {
	dispose();
	ERR_FAIL_COND_V(!p_space_rid.is_valid(), false);
	ERR_FAIL_COND_V(p_radius <= 0.0f || p_height < p_radius * 2.0f, false);

	PhysicsServer3D *ps = PhysicsServer3D::get_singleton();
	ERR_FAIL_NULL_V(ps, false);

	space_rid = p_space_rid;
	position = p_position;
	radius = p_radius;
	height = p_height;

	shape_rid = ps->capsule_shape_create();
	ERR_FAIL_COND_V(!shape_rid.is_valid(), false);
	Dictionary cap_data;
	cap_data["radius"] = radius;
	cap_data["height"] = height;
	ps->shape_set_data(shape_rid, cap_data);

	body_rid = ps->body_create();
	if (!body_rid.is_valid()) {
		ps->free_rid(shape_rid);
		shape_rid = RID();
		return false;
	}
	ps->body_set_mode(body_rid, PhysicsServer3DEnums::BODY_MODE_KINEMATIC);
	ps->body_set_collision_layer(body_rid, 0);
	collision_mask = p_collision_mask;
	ps->body_set_collision_mask(body_rid, collision_mask);
	ps->body_add_shape(body_rid, shape_rid, Transform3D());
	current_basis = _resolve_basis(position);
	ps->body_set_state(body_rid, PhysicsServer3DEnums::BODY_STATE_TRANSFORM, Transform3D(current_basis, position));
	ps->body_set_space(body_rid, space_rid);

	exclude_bodies.clear();
	if (p_exclude_body.is_valid()) {
		exclude_bodies.insert(p_exclude_body);
	}
	return true;
}

void AstraLocomotionSolver::dispose() {
	PhysicsServer3D *ps = PhysicsServer3D::get_singleton();
	if (ps) {
		if (body_rid.is_valid()) {
			ps->free_rid(body_rid);
		}
		if (shape_rid.is_valid()) {
			ps->free_rid(shape_rid);
		}
	}
	body_rid = RID();
	shape_rid = RID();
	space_rid = RID();
	exclude_bodies.clear();
}

void AstraLocomotionSolver::set_collision_mask(uint32_t p_mask) {
	collision_mask = p_mask;
	if (body_rid.is_valid() && PhysicsServer3D::get_singleton()) {
		PhysicsServer3D::get_singleton()->body_set_collision_mask(body_rid, collision_mask);
	}
}

void AstraLocomotionSolver::teleport(const Vector3 &p_position) {
	position = p_position;
	current_basis = _resolve_basis(position);
	if (body_rid.is_valid() && PhysicsServer3D::get_singleton()) {
		PhysicsServer3D::get_singleton()->body_set_state(body_rid, PhysicsServer3DEnums::BODY_STATE_TRANSFORM, Transform3D(current_basis, position));
	}
}

Vector3 AstraLocomotionSolver::_resolve_up(const Vector3 &p_pos) const {
	if (use_gravity_server) {
		if (AstraGravityServer *gs = AstraGravityServer::get_singleton()) {
			return gs->get_up(p_pos);
		}
	}
	return up_direction;
}

Basis AstraLocomotionSolver::align_basis_to_up(const Basis &p_current, const Vector3 &p_target_up) {
	Vector3 target_up = p_target_up.length_squared() > 1e-6f ? p_target_up.normalized() : Vector3(0, 1, 0);
	Basis ortho = p_current.orthonormalized();
	Vector3 current_up = ortho.get_column(1);
	if (current_up.length_squared() < 1e-6f) {
		current_up = Vector3(0, 1, 0);
	} else {
		current_up.normalize();
	}

	float d = CLAMP(current_up.dot(target_up), -1.0f, 1.0f);
	if (d > 0.99999f) {
		return ortho;
	}
	if (d < -0.99999f) {
		Vector3 axis = ortho.get_column(0);
		if (axis.length_squared() < 1e-6f || Math::abs(axis.normalized().dot(current_up)) > 0.99f) {
			axis = Vector3(1, 0, 0);
			if (Math::abs(axis.dot(current_up)) > 0.99f) {
				axis = Vector3(0, 0, 1);
			}
		}
		axis.normalize();
		return (Basis(axis, (float)Math::PI) * ortho).orthonormalized();
	}

	Vector3 axis = current_up.cross(target_up).normalized();
	float angle = Math::acos(d);
	return (Basis(axis, angle) * ortho).orthonormalized();
}

Basis AstraLocomotionSolver::_resolve_basis(const Vector3 &p_pos) const {
	if (!use_gravity_server) {
		return Basis();
	}
	return align_basis_to_up(current_basis, _resolve_up(p_pos));
}

bool AstraLocomotionSolver::_is_walkable(const Vector3 &p_normal, const Vector3 &p_up) const {
	float up_dot = CLAMP(p_normal.dot(p_up), -1.0f, 1.0f);
	return Math::acos(up_dot) <= max_slope_angle;
}

Vector3 AstraLocomotionSolver::_clip_against_planes(const Vector3 &p_vec, const Vector3 *p_planes, int p_count) {
	Vector3 v = p_vec;
	for (int i = 0; i < p_count; i++) {
		float d = v.dot(p_planes[i]);
		if (d < 0.0f) {
			v -= p_planes[i] * d;
		}
	}
	return v;
}

bool AstraLocomotionSolver::_sweep(Vector3 &r_pos, const Vector3 &p_motion, const Vector3 &p_up, SweepContacts &r_contacts, bool p_slide) {
	PhysicsServer3D *ps = PhysicsServer3D::get_singleton();
	if (!ps || !body_rid.is_valid()) {
		return false;
	}

	Vector3 rem = p_motion;
	bool collided_any = false;
	PS3DT::MotionParameters params;
	params.margin = 0.001f;
	params.max_collisions = 8;
	params.recovery_as_collision = true;
	params.exclude_bodies = exclude_bodies;
	PS3DT::MotionResult res;

	for (int iter = 0; iter < MAX_SLIDE_ITERATIONS; iter++) {
		if (rem.length_squared() <= 1e-6f && iter > 0) {
			break;
		}
		params.from = Transform3D(_resolve_basis(r_pos), r_pos);
		params.motion = rem;

		if (!ps->body_test_motion(body_rid, params, &res)) {
			r_pos += rem;
			r_contacts.requested_travel += rem;
			break;
		}

		collided_any = true;
		r_pos += res.travel;
		// travel also includes depenetration. Keep it out of the reported movement velocity.
		r_contacts.requested_travel += rem * res.collision_safe_fraction;
		rem = res.remainder;

		for (int c = 0; c < res.collision_count; c++) {
			const PS3DT::MotionCollision &col = res.collisions[c];
			Vector3 n = col.normal.normalized();
			if (_is_walkable(n, p_up)) {
				if (!r_contacts.is_grounded || n.dot(p_up) > r_contacts.ground_normal.dot(p_up)) {
					r_contacts.is_grounded = true;
					r_contacts.ground_normal = n;
					r_contacts.floor_velocity = col.collider_velocity;
				}
			} else if (n.dot(p_up) < 0.5f) {
				r_contacts.hit_wall = true;
			}

			bool dup = false;
			for (int p = 0; p < r_contacts.plane_count; p++) {
				if (r_contacts.planes[p].dot(n) > 0.999f) {
					dup = true;
					break;
				}
			}
			if (!dup && r_contacts.plane_count < MAX_SLIDE_PLANES) {
				r_contacts.planes[r_contacts.plane_count++] = n;
			}
		}

		rem = _clip_against_planes(rem, r_contacts.planes, r_contacts.plane_count);
		if (!p_slide || rem.length_squared() <= 1e-6f) {
			break;
		}
	}
	return collided_any;
}

bool AstraLocomotionSolver::_try_step(const Vector3 &p_start, const Vector3 &p_direct, const Vector3 &p_planar_motion, const Vector3 &p_up, float p_max_step, Vector3 &r_step_pos, SweepContacts &r_contacts) {
	Vector3 pos = p_start;
	SweepContacts up_contacts;
	_sweep(pos, p_up * p_max_step, p_up, up_contacts);
	float climbed = (pos - p_start).dot(p_up);
	if (climbed <= 0.01f) {
		return false;
	}

	SweepContacts fwd_contacts;
	_sweep(pos, p_planar_motion, p_up, fwd_contacts);

	SweepContacts down_contacts;
	_sweep(pos, -p_up * (climbed + p_max_step * 0.5f), p_up, down_contacts, false);
	if (!down_contacts.is_grounded) {
		return false;
	}

	Vector3 direct_delta = p_direct - p_start;
	Vector3 direct_planar = direct_delta - p_up * direct_delta.dot(p_up);
	Vector3 step_delta = pos - p_start;
	Vector3 step_planar = step_delta - p_up * step_delta.dot(p_up);
	if (step_planar.length_squared() <= direct_planar.length_squared() + 1e-4f) {
		return false;
	}

	r_step_pos = pos;
	r_contacts = down_contacts;
	r_contacts.requested_travel = fwd_contacts.requested_travel;
	return true;
}

Vector3 AstraLocomotionSolver::move_and_slide(const Vector3 &p_velocity, double p_delta) {
	if (suspended || p_delta <= 0.0 || !body_rid.is_valid()) {
		velocity = p_velocity;
		return position;
	}

	Vector3 up = _resolve_up(position);
	up_direction = up;
	current_basis = _resolve_basis(position);

	float dt = (float)MIN(p_delta, 0.25);
	bool was_grounded = grounded;
	Vector3 carry = was_grounded ? floor_velocity : Vector3();
	Vector3 req = (p_velocity + carry) * dt;

	grounded = false;
	ground_normal = up;
	floor_velocity = Vector3();

	Vector3 start = position;
	Vector3 direct_pos = start;
	SweepContacts contacts;
	_sweep(direct_pos, req, up, contacts);

	Vector3 resolved = direct_pos;
	Vector3 planar = req - up * req.dot(up);
	if ((was_grounded || contacts.is_grounded) && contacts.hit_wall && max_step_height > 0.001f && planar.length_squared() > 1e-6f) {
		Vector3 step_pos = start;
		SweepContacts step_contacts;
		if (_try_step(start, direct_pos, planar, up, max_step_height, step_pos, step_contacts)) {
			resolved = step_pos;
			contacts = step_contacts;
		}
	}

	if (!contacts.is_grounded && was_grounded && p_velocity.dot(up) <= 0.05f && ground_snap_distance > 0.001f) {
		Vector3 snap_pos = resolved;
		SweepContacts snap_contacts;
		if (_sweep(snap_pos, -up * ground_snap_distance, up, snap_contacts, false) && snap_contacts.is_grounded) {
			resolved = snap_pos;
			snap_contacts.requested_travel = contacts.requested_travel;
			contacts = snap_contacts;
		}
	}

	grounded = contacts.is_grounded;
	if (grounded) {
		ground_normal = contacts.ground_normal;
		floor_velocity = contacts.floor_velocity;
	}

	position = resolved;
	current_basis = _resolve_basis(position);
	velocity = contacts.requested_travel / dt;
	float up_speed = velocity.dot(up);
	if (grounded && up_speed < 0.0f) {
		velocity -= up * up_speed;
	}

	if (PhysicsServer3D::get_singleton()) {
		PhysicsServer3D::get_singleton()->body_set_state(body_rid, PhysicsServer3DEnums::BODY_STATE_TRANSFORM, Transform3D(current_basis, position));
	}
	return position;
}

void AstraLocomotionSolver::_bind_methods() {
	ClassDB::bind_method(D_METHOD("setup", "space_rid", "position", "radius", "height", "collision_mask", "exclude_body"),
			&AstraLocomotionSolver::setup, DEFVAL(0.42f), DEFVAL(1.8f), DEFVAL(1u), DEFVAL(RID()));
	ClassDB::bind_method(D_METHOD("dispose"), &AstraLocomotionSolver::dispose);
	ClassDB::bind_method(D_METHOD("move_and_slide", "velocity", "delta"), &AstraLocomotionSolver::move_and_slide);
	ClassDB::bind_method(D_METHOD("teleport", "position"), &AstraLocomotionSolver::teleport);

	ClassDB::bind_method(D_METHOD("set_collision_mask", "mask"), &AstraLocomotionSolver::set_collision_mask);
	ClassDB::bind_method(D_METHOD("get_collision_mask"), &AstraLocomotionSolver::get_collision_mask);

	ClassDB::bind_method(D_METHOD("set_suspended", "suspended"), &AstraLocomotionSolver::set_suspended);
	ClassDB::bind_method(D_METHOD("is_suspended"), &AstraLocomotionSolver::is_suspended);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "suspended"), "set_suspended", "is_suspended");

	ClassDB::bind_method(D_METHOD("get_position"), &AstraLocomotionSolver::get_position);
	ClassDB::bind_method(D_METHOD("get_velocity"), &AstraLocomotionSolver::get_velocity);
	ClassDB::bind_method(D_METHOD("is_grounded"), &AstraLocomotionSolver::is_grounded);
	ClassDB::bind_method(D_METHOD("get_ground_normal"), &AstraLocomotionSolver::get_ground_normal);
	ClassDB::bind_method(D_METHOD("get_floor_velocity"), &AstraLocomotionSolver::get_floor_velocity);

	ClassDB::bind_method(D_METHOD("set_up_direction", "up"), &AstraLocomotionSolver::set_up_direction);
	ClassDB::bind_method(D_METHOD("get_up_direction"), &AstraLocomotionSolver::get_up_direction);
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "up_direction"), "set_up_direction", "get_up_direction");

	ClassDB::bind_method(D_METHOD("set_use_gravity_server", "enabled"), &AstraLocomotionSolver::set_use_gravity_server);
	ClassDB::bind_method(D_METHOD("is_use_gravity_server"), &AstraLocomotionSolver::is_use_gravity_server);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "use_gravity_server"), "set_use_gravity_server", "is_use_gravity_server");

	ClassDB::bind_method(D_METHOD("set_max_slope_angle", "radians"), &AstraLocomotionSolver::set_max_slope_angle);
	ClassDB::bind_method(D_METHOD("get_max_slope_angle"), &AstraLocomotionSolver::get_max_slope_angle);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_slope_angle"), "set_max_slope_angle", "get_max_slope_angle");

	ClassDB::bind_method(D_METHOD("set_max_step_height", "height"), &AstraLocomotionSolver::set_max_step_height);
	ClassDB::bind_method(D_METHOD("get_max_step_height"), &AstraLocomotionSolver::get_max_step_height);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_step_height"), "set_max_step_height", "get_max_step_height");

	ClassDB::bind_method(D_METHOD("set_ground_snap_distance", "distance"), &AstraLocomotionSolver::set_ground_snap_distance);
	ClassDB::bind_method(D_METHOD("get_ground_snap_distance"), &AstraLocomotionSolver::get_ground_snap_distance);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ground_snap_distance"), "set_ground_snap_distance", "get_ground_snap_distance");
}
