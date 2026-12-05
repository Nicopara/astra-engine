#include "astra_clock.h"

#include "core/object/class_db.h"

#include <climits>
#include <cmath>

int AstraClock::_consume(double &r_acc, double p_step_seconds) {
	double ready = std::floor((r_acc + 1e-12) / p_step_seconds);
	if (ready <= 0.0) {
		return 0;
	}
	if (ready >= (double)INT_MAX) {
		r_acc -= (double)INT_MAX * p_step_seconds;
		return INT_MAX;
	}
	int ticks = (int)ready;
	r_acc -= (double)ticks * p_step_seconds;
	if (r_acc < 0.0 && r_acc > -1e-10) {
		r_acc = 0.0;
	}
	return ticks;
}

void AstraClock::set_time_scale(double p_scale) {
	ERR_FAIL_COND(!std::isfinite(p_scale) || p_scale < 0.0);
	time_scale = p_scale;
}

Vector3i AstraClock::advance(double p_real_delta_seconds) {
	ERR_FAIL_COND_V(!std::isfinite(p_real_delta_seconds) || p_real_delta_seconds < 0.0, Vector3i());

	double scaled = p_real_delta_seconds * time_scale;
	if (scaled > 0.0) {
		physics_accumulator += scaled;
		ai_accumulator += scaled;
		streaming_accumulator += scaled;
	}

	int phys = _consume(physics_accumulator, PHYSICS_STEP_SECONDS);
	int ai = _consume(ai_accumulator, AI_STEP_SECONDS);
	int stream = _consume(streaming_accumulator, STREAMING_STEP_SECONDS);
	return Vector3i(phys, ai, stream);
}

void AstraClock::reset() {
	physics_accumulator = 0.0;
	ai_accumulator = 0.0;
	streaming_accumulator = 0.0;
}

void AstraClock::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_time_scale", "scale"), &AstraClock::set_time_scale);
	ClassDB::bind_method(D_METHOD("get_time_scale"), &AstraClock::get_time_scale);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "time_scale"), "set_time_scale", "get_time_scale");

	ClassDB::bind_method(D_METHOD("get_physics_remainder_seconds"), &AstraClock::get_physics_remainder_seconds);
	ClassDB::bind_method(D_METHOD("get_ai_remainder_seconds"), &AstraClock::get_ai_remainder_seconds);
	ClassDB::bind_method(D_METHOD("get_streaming_remainder_seconds"), &AstraClock::get_streaming_remainder_seconds);

	ClassDB::bind_method(D_METHOD("advance", "real_delta_seconds"), &AstraClock::advance);
	ClassDB::bind_method(D_METHOD("reset"), &AstraClock::reset);
}
