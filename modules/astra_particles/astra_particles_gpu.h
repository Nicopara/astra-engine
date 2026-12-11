#pragma once

#include "astra_particles_types.h"

#include "core/math/projection.h"
#include "core/math/transform_3d.h"
#include "core/templates/hash_map.h"
#include "core/templates/rid.h"
#include "servers/rendering/rendering_device.h"

struct AstraGpuParticleStatePod {
	float pos[3];
	float age;
	float vel[3];
	float lifetime;
	float color[4];
	float size;
	uint32_t alive;
	uint32_t seed;
	float pad;
};

struct AstraGpuRenderGlobalsPod {
	float view_proj[16];
	float camera_right[3];
	float pad0;
	float camera_up[3];
	float pad1;
};

struct AstraGpuSimParamsPod {
	float delta_time;
	float sim_time;
	uint32_t max_particles;
	float gravity_scale;
	float gravity[3];
	float wind_scale;
	float global_wind[3];
	float drag;
	float turbulence_strength;
	float turbulence_freq;
	float collision_plane_y;
	float collision_bounce;
	float color_start[4];
	float color_end[4];
	float size_start;
	float size_end;
	float pad[2];
};

class AstraParticlesGpuBackend {
public:
	struct GpuEmitterResources {
		RID particle_ssbo;
		RID indirect_ssbo;
		RID sim_ubo;
		RID sim_uniform_set;
		RID buffer_uniform_set;
		RID render_ubo;
		RID render_globals_set;
		RID render_ssbo_set;
		uint32_t capacity = 0;
		uint32_t write_cursor = 0;
		uint32_t last_tier = UINT32_MAX;
		bool valid = false;

		// CPU time of this emitter's last indirect draw submission and its smoothed average, in microseconds.
		uint64_t last_render_us = 0;
		double avg_render_us = 0.0;
	};

private:
	RID compute_shaders[4];
	RID compute_pipelines[4];
	RID render_shaders[4];
	HashMap<uint64_t, RID> render_pipelines;
	bool tier_compiled[4] = { false, false, false, false };
	HashMap<uint32_t, GpuEmitterResources> emitter_resources;

	bool _ensure_tier_shaders(uint32_t p_tier);
	RID _ensure_render_pipeline(uint32_t p_tier, RD::FramebufferFormatID p_fb_format);

public:
	~AstraParticlesGpuBackend();

	bool is_rd_available() const;
	bool ensure_emitter(uint32_t p_emitter_id, uint32_t p_capacity, uint32_t p_tier);
	void destroy_emitter(uint32_t p_emitter_id);
	bool upload_particles(uint32_t p_emitter_id, const AstraGpuParticleStatePod *p_data, uint32_t p_count);
	double dispatch_compute(uint32_t p_emitter_id, double p_delta, double p_sim_time, const AstraParticleArchetypeDesc &p_desc, const Vector3 &p_global_wind, uint32_t p_tier);
	bool draw_indirect(RD::DrawListID p_draw_list, RID p_render_pipeline, uint32_t p_emitter_id, uint32_t p_tier, const Transform3D &p_cam_xform, const Projection &p_view_proj);
	uint32_t render_all_indirect(RID p_framebuffer, const Transform3D &p_cam_xform, const Projection &p_view_proj, uint32_t p_tier);
	void get_emitter_render_timing(uint32_t p_emitter_id, uint64_t &r_last_us, double &r_avg_us) const;
	void invalidate_shaders();
	void shutdown();

	RID get_particle_ssbo(uint32_t p_emitter_id) const;
	RID get_indirect_ssbo(uint32_t p_emitter_id) const;
	RID get_render_shader(uint32_t p_tier) const;
};
