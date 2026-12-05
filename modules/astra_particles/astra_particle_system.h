#pragma once

#include "scene/3d/node_3d.h"

class AstraParticleSystem : public Node3D {
	GDCLASS(AstraParticleSystem, Node3D);

private:
	uint32_t emitter_id = 0;
	bool emitting = true;
	int max_particles = 2048;
	float emission_rate = 120.0f;
	float lifetime_min = 0.8f;
	float lifetime_max = 1.6f;
	float speed_min = 2.0f;
	float speed_max = 5.0f;
	float gravity_scale = 1.0f;
	float wind_scale = 0.5f;
	float turbulence_strength = 1.2f;
	bool gpu_preferred = false;

	void _sync_to_server();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	uint32_t get_emitter_id() const { return emitter_id; }

	void set_emitting(bool p_emitting);
	bool is_emitting() const { return emitting; }

	void set_max_particles(int p_max);
	int get_max_particles() const { return max_particles; }

	void set_emission_rate(float p_rate);
	float get_emission_rate() const { return emission_rate; }

	void set_gpu_preferred(bool p_gpu);
	bool is_gpu_preferred() const { return gpu_preferred; }

	void emit_burst(int p_count);
	void clear();
};
