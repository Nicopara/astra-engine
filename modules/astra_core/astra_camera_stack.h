#pragma once

#include "core/math/quaternion.h"
#include "core/object/ref_counted.h"
#include "core/variant/binder_common.h"

class AstraCameraStack : public RefCounted {
	GDCLASS(AstraCameraStack, RefCounted);

public:
	enum CameraMode {
		MODE_ORBIT = 0,
		MODE_SHOULDER_AIM = 1,
		MODE_STRATOSPHERE_FLIGHT = 2,
		MODE_VEHICLE = 3,
		MODE_RAGDOLL_DEATH = 4,
	};

private:
	struct ModeEntry {
		double x = 0.0;
		double y = 0.0;
		double z = 0.0;
		Quaternion rotation;
		float fov = 70.0f;
		float weight = 0.0f;
		bool has_pose = false;
	};

	ModeEntry modes[5];
	double origin_x = 0.0;
	double origin_y = 0.0;
	double origin_z = 0.0;
	double current_x = 0.0;
	double current_y = 0.0;
	double current_z = 0.0;
	double vel_x = 0.0;
	double vel_y = 0.0;
	double vel_z = 0.0;
	Quaternion current_rot;
	float current_fov = 70.0f;

	double spring_frequency = 8.0;
	float min_near_clip = 0.05f;
	float max_near_clip = 0.5f;
	float min_far_clip = 8000.0f;
	float max_far_clip = 1200000.0f;

	static void _step_spring(double &r_pos, double &r_vel, double p_target, double p_omega, double p_dt);

protected:
	static void _bind_methods();

public:
	void set_origin(double p_ox, double p_oy, double p_oz);
	void reset_pose(double p_ax, double p_ay, double p_az, const Quaternion &p_rot, float p_fov = 70.0f);

	void set_mode_target(CameraMode p_mode, double p_ax, double p_ay, double p_az, const Quaternion &p_rot, float p_fov = 70.0f, float p_weight = 1.0f);
	void set_mode_weight(CameraMode p_mode, float p_weight);
	bool pop_mode(CameraMode p_mode);

	// Advances the springs and returns the pose as a Dictionary (local_position, rotation, fov, clip).
	Dictionary step(double p_delta);
	// The same step without building a Dictionary; read the pose with the getters below.
	void advance(double p_delta);
	Vector3 get_local_position() const;
	Quaternion get_rotation() const { return current_rot; }
	float get_fov() const { return current_fov; }
	Vector2 get_clip() const { return compute_near_far_clip(current_y); }
	Vector2 compute_near_far_clip(double p_altitude_meters) const;

	void set_spring_frequency(double p_freq) { spring_frequency = MAX(0.1, p_freq); }
	double get_spring_frequency() const { return spring_frequency; }
};

VARIANT_ENUM_CAST(AstraCameraStack::CameraMode);
