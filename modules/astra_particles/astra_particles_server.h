#pragma once

#include "astra_particles_ecs.h"

#include "core/object/object.h"
#include "core/variant/dictionary.h"
#include "core/variant/typed_array.h"

class AstraParticlesServer : public Object {
	GDCLASS(AstraParticlesServer, Object);

private:
	static AstraParticlesServer *singleton;
	AstraParticlesEcsWorld ecs_world;
	// Reused by poll_events(): grown to the largest requested batch once, never shrunk, so steady-
	// state polling allocates no event buffer.
	LocalVector<AstraParticleEvent> event_scratch;

protected:
	static void _bind_methods();

public:
	static AstraParticlesServer *get_singleton() { return singleton; }

	AstraParticlesServer();
	~AstraParticlesServer() override;

	AstraParticlesEcsWorld &get_ecs_world() { return ecs_world; }
	const AstraParticlesEcsWorld &get_ecs_world() const { return ecs_world; }

	uint32_t create_emitter(const Dictionary &p_config);
	bool destroy_emitter(uint32_t p_id);
	bool set_emitter_transform(uint32_t p_id, const Transform3D &p_xform, RID p_scenario = RID());
	bool set_emitter_active(uint32_t p_id, bool p_active);
	bool set_emitter_paused(uint32_t p_id, bool p_paused);
	bool set_emitter_muted(uint32_t p_id, bool p_muted);
	bool set_emitter_solo(uint32_t p_id, bool p_solo);
	bool update_emitter_config(uint32_t p_id, const Dictionary &p_config);
	bool emit_burst(uint32_t p_id, uint32_t p_count);
	bool clear_emitter(uint32_t p_id);

	void step_simulation(double p_delta);
	uint32_t render_gpu_indirect(RID p_framebuffer, const Transform3D &p_cam_xform, const Projection &p_view_proj);

	void set_global_quality_tier(int p_tier);
	int get_global_quality_tier() const;
	void set_global_quality_scale(float p_scale);
	float get_global_quality_scale() const;
	void set_global_wind(const Vector3 &p_wind);
	Vector3 get_global_wind() const;
	void set_headless_render_disabled(bool p_disabled);
	void set_physics_space_rid(RID p_space);
	void set_camera_position(const Vector3 &p_pos, bool p_enabled = true);
	void set_particle_blocks_enabled(bool p_enabled);
	bool is_particle_blocks_enabled() const;

	Dictionary get_telemetry() const;
	PackedInt32Array get_emitter_ids() const;
	Dictionary get_emitter_audit(uint32_t p_id) const;
	TypedArray<Dictionary> get_all_emitter_audits() const;
	Dictionary get_emitter_timing(uint32_t p_id) const;
	TypedArray<Dictionary> get_all_emitter_timings() const;
	String get_all_emitter_timings_json() const;
	// The native, allocation-free event drain: copies up to p_max_events events, oldest first,
	// into the caller's buffer and returns how many. Whatever is left unread stays queued for the
	// next call, it is not dropped. poll_events() is the Dictionary wrapper of the same queue,
	// for scripts.
	uint32_t drain_events_typed(AstraParticleEvent *p_out, uint32_t p_max_events);
	TypedArray<Dictionary> poll_events(int p_max_events = 64);

	static AstraParticleArchetypeDesc dict_to_desc(const Dictionary &p_config, const AstraParticleArchetypeDesc &p_base = AstraParticleArchetypeDesc());
};
