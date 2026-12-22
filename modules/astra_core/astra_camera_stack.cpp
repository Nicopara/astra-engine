#include "astra_camera_stack.h"

#include "core/object/class_db.h"

#include <cmath>

void AstraCameraStack::_step_spring(double &r_pos, double &r_vel, double p_target, double p_omega, double p_dt) {
	// Critically damped spring: x'' + 2*w*x' + w^2*(x - target) = 0
	double f = 1.0 + 2.0 * p_dt * p_omega;
	double oo = p_omega * p_omega;
	double hoo = p_dt * oo;
	double hhoo = p_dt * hoo;
	double det_inv = 1.0 / (f + hhoo);
	double det_x = f * r_pos + p_dt * r_vel + hhoo * p_target;
	double det_v = r_vel + hoo * (p_target - r_pos);
	r_pos = det_x * det_inv;
	r_vel = det_v * det_inv;
}

void AstraCameraStack::set_origin(double p_ox, double p_oy, double p_oz) {
	origin_x = p_ox;
	origin_y = p_oy;
	origin_z = p_oz;
}

void AstraCameraStack::reset_pose(double p_ax, double p_ay, double p_az, const Quaternion &p_rot, float p_fov) {
	current_x = p_ax;
	current_y = p_ay;
	current_z = p_az;
	vel_x = vel_y = vel_z = 0.0;
	current_rot = p_rot.normalized();
	current_fov = CLAMP(p_fov, 1.0f, 179.0f);
}

void AstraCameraStack::set_mode_target(CameraMode p_mode, double p_ax, double p_ay, double p_az, const Quaternion &p_rot, float p_fov, float p_weight) {
	int idx = (int)p_mode;
	ERR_FAIL_INDEX(idx, 5);
	modes[idx].x = p_ax;
	modes[idx].y = p_ay;
	modes[idx].z = p_az;
	modes[idx].rotation = p_rot.normalized();
	modes[idx].fov = CLAMP(p_fov, 1.0f, 179.0f);
	modes[idx].weight = MAX(0.0f, p_weight);
	modes[idx].has_pose = true;
}

void AstraCameraStack::set_mode_weight(CameraMode p_mode, float p_weight) {
	int idx = (int)p_mode;
	ERR_FAIL_INDEX(idx, 5);
	modes[idx].weight = MAX(0.0f, p_weight);
}

bool AstraCameraStack::pop_mode(CameraMode p_mode) {
	int idx = (int)p_mode;
	ERR_FAIL_INDEX_V(idx, 5, false);
	if (!modes[idx].has_pose) {
		return false;
	}
	modes[idx].weight = 0.0f;
	modes[idx].has_pose = false;
	return true;
}

Vector2 AstraCameraStack::compute_near_far_clip(double p_altitude_meters) const {
	double t = CLAMP(p_altitude_meters / 40000.0, 0.0, 1.0);
	float near_c = (float)Math::lerp((double)min_near_clip, (double)max_near_clip, t);
	float far_c = (float)Math::lerp((double)min_far_clip, (double)max_far_clip, t);
	return Vector2(near_c, far_c);
}

void AstraCameraStack::advance(double p_delta) {
	double total_w = 0.0;
	double tx = 0.0, ty = 0.0, tz = 0.0;
	float tfov = 0.0f;
	Quaternion trot;
	bool first_rot = true;

	for (int i = 0; i < 5; i++) {
		if (!modes[i].has_pose || modes[i].weight <= 0.0f) {
			continue;
		}
		double w = modes[i].weight;
		tx += modes[i].x * w;
		ty += modes[i].y * w;
		tz += modes[i].z * w;
		tfov += modes[i].fov * (float)w;
		if (first_rot) {
			trot = modes[i].rotation;
			first_rot = false;
		} else {
			trot = trot.slerp(modes[i].rotation, (real_t)(w / (total_w + w)));
		}
		total_w += w;
	}

	if (total_w > 1e-6) {
		tx /= total_w;
		ty /= total_w;
		tz /= total_w;
		tfov /= (float)total_w;
		double dt = CLAMP(p_delta, 0.0, 0.25);
		if (dt > 0.0) {
			_step_spring(current_x, vel_x, tx, spring_frequency, dt);
			_step_spring(current_y, vel_y, ty, spring_frequency, dt);
			_step_spring(current_z, vel_z, tz, spring_frequency, dt);
			float rot_alpha = (float)(1.0 - std::exp(-spring_frequency * dt));
			current_rot = current_rot.slerp(trot, rot_alpha).normalized();
			current_fov = Math::lerp(current_fov, tfov, rot_alpha);
		}
	}

}

Vector3 AstraCameraStack::get_local_position() const {
	return Vector3((real_t)(current_x - origin_x), (real_t)(current_y - origin_y), (real_t)(current_z - origin_z));
}

Dictionary AstraCameraStack::step(double p_delta) {
	advance(p_delta);
	// Keys are built once: a String from a literal allocates, a copy of one doesn't.
	static const String k_local_position = "local_position";
	static const String k_rotation = "rotation";
	static const String k_fov = "fov";
	static const String k_clip = "clip";
	Dictionary out;
	out[k_local_position] = get_local_position();
	out[k_rotation] = current_rot;
	out[k_fov] = current_fov;
	out[k_clip] = get_clip();
	return out;
}

void AstraCameraStack::_bind_methods() {
	BIND_ENUM_CONSTANT(MODE_ORBIT);
	BIND_ENUM_CONSTANT(MODE_SHOULDER_AIM);
	BIND_ENUM_CONSTANT(MODE_STRATOSPHERE_FLIGHT);
	BIND_ENUM_CONSTANT(MODE_VEHICLE);
	BIND_ENUM_CONSTANT(MODE_RAGDOLL_DEATH);

	ClassDB::bind_method(D_METHOD("set_origin", "ox", "oy", "oz"), &AstraCameraStack::set_origin);
	ClassDB::bind_method(D_METHOD("reset_pose", "ax", "ay", "az", "rotation", "fov"), &AstraCameraStack::reset_pose, DEFVAL(70.0f));
	ClassDB::bind_method(D_METHOD("set_mode_target", "mode", "ax", "ay", "az", "rotation", "fov", "weight"), &AstraCameraStack::set_mode_target, DEFVAL(70.0f), DEFVAL(1.0f));
	ClassDB::bind_method(D_METHOD("set_mode_weight", "mode", "weight"), &AstraCameraStack::set_mode_weight);
	ClassDB::bind_method(D_METHOD("pop_mode", "mode"), &AstraCameraStack::pop_mode);
	ClassDB::bind_method(D_METHOD("step", "delta"), &AstraCameraStack::step);
	ClassDB::bind_method(D_METHOD("advance", "delta"), &AstraCameraStack::advance);
	ClassDB::bind_method(D_METHOD("get_local_position"), &AstraCameraStack::get_local_position);
	ClassDB::bind_method(D_METHOD("get_rotation"), &AstraCameraStack::get_rotation);
	ClassDB::bind_method(D_METHOD("get_fov"), &AstraCameraStack::get_fov);
	ClassDB::bind_method(D_METHOD("get_clip"), &AstraCameraStack::get_clip);
	ClassDB::bind_method(D_METHOD("compute_near_far_clip", "altitude_meters"), &AstraCameraStack::compute_near_far_clip);

	ClassDB::bind_method(D_METHOD("set_spring_frequency", "frequency"), &AstraCameraStack::set_spring_frequency);
	ClassDB::bind_method(D_METHOD("get_spring_frequency"), &AstraCameraStack::get_spring_frequency);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "spring_frequency"), "set_spring_frequency", "get_spring_frequency");
}
