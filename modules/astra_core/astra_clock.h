#pragma once

#include "core/math/vector3i.h"
#include "core/object/ref_counted.h"

class AstraClock : public RefCounted {
	GDCLASS(AstraClock, RefCounted);

public:
	static constexpr int PHYSICS_RATE_HZ = 60;
	static constexpr int AI_RATE_HZ = 20;
	static constexpr int STREAMING_RATE_HZ = 5;

	static constexpr double PHYSICS_STEP_SECONDS = 1.0 / PHYSICS_RATE_HZ;
	static constexpr double AI_STEP_SECONDS = 1.0 / AI_RATE_HZ;
	static constexpr double STREAMING_STEP_SECONDS = 1.0 / STREAMING_RATE_HZ;

private:
	double physics_accumulator = 0.0;
	double ai_accumulator = 0.0;
	double streaming_accumulator = 0.0;
	double time_scale = 1.0;

	static int _consume(double &r_acc, double p_step_seconds);

protected:
	static void _bind_methods();

public:
	void set_time_scale(double p_scale);
	double get_time_scale() const { return time_scale; }

	double get_physics_remainder_seconds() const { return physics_accumulator; }
	double get_ai_remainder_seconds() const { return ai_accumulator; }
	double get_streaming_remainder_seconds() const { return streaming_accumulator; }

	Vector3i advance(double p_real_delta_seconds);
	void reset();
};
