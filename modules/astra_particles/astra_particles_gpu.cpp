#include "astra_particles_gpu.h"

#include "core/os/time.h"
#include "modules/astra_slang/slang_compiler_rd.h"
#include "servers/rendering/rendering_device.h"

#include <cstring>

AstraParticlesGpuBackend::~AstraParticlesGpuBackend() {
	shutdown();
}

bool AstraParticlesGpuBackend::is_rd_available() const {
	return RenderingDevice::get_singleton() != nullptr;
}

static RID _create_rd_shader_from_spirv(RenderingDevice *p_rd, const Ref<RDShaderSPIRV> &p_spirv, const String &p_name) {
	if (!p_rd || p_spirv.is_null()) {
		return RID();
	}
	Vector<RD::ShaderStageSPIRVData> stages;
	const RD::ShaderStage check_stages[] = { RD::SHADER_STAGE_VERTEX, RD::SHADER_STAGE_FRAGMENT, RD::SHADER_STAGE_COMPUTE };
	for (RD::ShaderStage st : check_stages) {
		PackedByteArray bc = p_spirv->get_stage_bytecode(st);
		if (!bc.is_empty()) {
			RD::ShaderStageSPIRVData sd;
			sd.shader_stage = st;
			sd.spirv = bc;
			stages.push_back(sd);
		}
	}
	if (stages.is_empty()) {
		return RID();
	}
	return p_rd->shader_create_from_spirv(stages, p_name);
}

bool AstraParticlesGpuBackend::_ensure_tier_shaders(uint32_t p_tier) {
	const uint32_t tier = MIN(p_tier, 3u);
	if (tier_compiled[tier]) {
		return compute_pipelines[tier].is_valid();
	}
	tier_compiled[tier] = true;

	RenderingDevice *rd = RenderingDevice::get_singleton();
	SlangCompilerRD *slang = SlangCompilerRD::get_singleton();
	if (!rd || !slang || !slang->is_slang_available()) {
		return false;
	}

	Dictionary spec;
	spec["ASTRA_QUALITY_TIER"] = int(tier);

	Ref<RDShaderSPIRV> sim_spirv;
	Dictionary sim_refl;
	String sim_err;
	if (slang->compile_file_to_spirv("modules/astra_slang/shaders/particle_sim.slang", spec, sim_spirv, sim_refl, sim_err) && sim_spirv.is_valid()) {
		compute_shaders[tier] = _create_rd_shader_from_spirv(rd, sim_spirv, vformat("astra_particle_sim_t%d", tier));
		if (compute_shaders[tier].is_valid()) {
			compute_pipelines[tier] = rd->compute_pipeline_create(compute_shaders[tier]);
		}
	}

	Ref<RDShaderSPIRV> render_spirv;
	Dictionary render_refl;
	String render_err;
	if (slang->compile_file_to_spirv("modules/astra_slang/shaders/particle_render.slang", spec, render_spirv, render_refl, render_err) && render_spirv.is_valid()) {
		render_shaders[tier] = _create_rd_shader_from_spirv(rd, render_spirv, vformat("astra_particle_render_t%d", tier));
	}

	return compute_pipelines[tier].is_valid();
}

bool AstraParticlesGpuBackend::ensure_emitter(uint32_t p_emitter_id, uint32_t p_capacity, uint32_t p_tier) {
	RenderingDevice *rd = RenderingDevice::get_singleton();
	if (!rd || !_ensure_tier_shaders(p_tier)) {
		return false;
	}
	const uint32_t tier = MIN(p_tier, 3u);

	GpuEmitterResources *res = emitter_resources.getptr(p_emitter_id);
	if (res && res->valid && res->capacity == p_capacity && res->last_tier == tier) {
		return true;
	}
	if (res) {
		destroy_emitter(p_emitter_id);
	}

	GpuEmitterResources nr;
	nr.capacity = MAX(16u, p_capacity);
	nr.last_tier = tier;

	Vector<uint8_t> empty_particles;
	empty_particles.resize(int64_t(nr.capacity) * sizeof(AstraGpuParticleStatePod));
	std::memset(empty_particles.ptrw(), 0, size_t(empty_particles.size()));
	nr.particle_ssbo = rd->storage_buffer_create(uint32_t(empty_particles.size()), empty_particles);

	uint32_t indirect_init[4] = { 6u, 0u, 0u, 0u };
	Vector<uint8_t> indirect_bytes;
	indirect_bytes.resize(16);
	std::memcpy(indirect_bytes.ptrw(), indirect_init, 16);
	nr.indirect_ssbo = rd->storage_buffer_create(16, indirect_bytes, RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);

	Vector<uint8_t> ubo_bytes;
	ubo_bytes.resize(sizeof(AstraGpuSimParamsPod));
	std::memset(ubo_bytes.ptrw(), 0, sizeof(AstraGpuSimParamsPod));
	nr.sim_ubo = rd->uniform_buffer_create(uint32_t(sizeof(AstraGpuSimParamsPod)), ubo_bytes);

	Vector<RD::Uniform> set0_uniforms;
	RD::Uniform u_ubo(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 0, nr.sim_ubo);
	set0_uniforms.push_back(u_ubo);
	nr.sim_uniform_set = rd->uniform_set_create(set0_uniforms, compute_shaders[tier], 0);

	Vector<RD::Uniform> set1_uniforms;
	RD::Uniform u_part(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, nr.particle_ssbo);
	RD::Uniform u_ind(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, nr.indirect_ssbo);
	set1_uniforms.push_back(u_part);
	set1_uniforms.push_back(u_ind);
	nr.buffer_uniform_set = rd->uniform_set_create(set1_uniforms, compute_shaders[tier], 1);

	if (render_shaders[tier].is_valid()) {
		Vector<uint8_t> rubo_bytes;
		rubo_bytes.resize(sizeof(AstraGpuRenderGlobalsPod));
		std::memset(rubo_bytes.ptrw(), 0, sizeof(AstraGpuRenderGlobalsPod));
		nr.render_ubo = rd->uniform_buffer_create(uint32_t(sizeof(AstraGpuRenderGlobalsPod)), rubo_bytes);

		Vector<RD::Uniform> rset0;
		rset0.push_back(RD::Uniform(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 0, nr.render_ubo));
		nr.render_globals_set = rd->uniform_set_create(rset0, render_shaders[tier], 0);

		Vector<RD::Uniform> rset1;
		rset1.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, nr.particle_ssbo));
		nr.render_ssbo_set = rd->uniform_set_create(rset1, render_shaders[tier], 1);
	}

	nr.valid = nr.particle_ssbo.is_valid() && nr.indirect_ssbo.is_valid() && nr.sim_ubo.is_valid() && nr.sim_uniform_set.is_valid() && nr.buffer_uniform_set.is_valid();
	emitter_resources[p_emitter_id] = nr;
	return nr.valid;
}

void AstraParticlesGpuBackend::destroy_emitter(uint32_t p_emitter_id) {
	GpuEmitterResources *res = emitter_resources.getptr(p_emitter_id);
	if (!res) {
		return;
	}
	RenderingDevice *rd = RenderingDevice::get_singleton();
	if (rd) {
		if (res->render_globals_set.is_valid()) rd->free_rid(res->render_globals_set);
		if (res->render_ssbo_set.is_valid()) rd->free_rid(res->render_ssbo_set);
		if (res->render_ubo.is_valid()) rd->free_rid(res->render_ubo);
		if (res->sim_uniform_set.is_valid()) rd->free_rid(res->sim_uniform_set);
		if (res->buffer_uniform_set.is_valid()) rd->free_rid(res->buffer_uniform_set);
		if (res->particle_ssbo.is_valid()) rd->free_rid(res->particle_ssbo);
		if (res->indirect_ssbo.is_valid()) rd->free_rid(res->indirect_ssbo);
		if (res->sim_ubo.is_valid()) rd->free_rid(res->sim_ubo);
	}
	emitter_resources.erase(p_emitter_id);
}

bool AstraParticlesGpuBackend::upload_particles(uint32_t p_emitter_id, const AstraGpuParticleStatePod *p_data, uint32_t p_count) {
	RenderingDevice *rd = RenderingDevice::get_singleton();
	GpuEmitterResources *res = emitter_resources.getptr(p_emitter_id);
	if (!rd || !res || !res->valid || !p_data || p_count == 0) {
		return false;
	}
	const uint32_t count = MIN(p_count, res->capacity);
	const uint32_t offset_idx = res->write_cursor % res->capacity;
	const uint32_t first_chunk = MIN(count, res->capacity - offset_idx);
	rd->buffer_update(res->particle_ssbo, offset_idx * sizeof(AstraGpuParticleStatePod), first_chunk * sizeof(AstraGpuParticleStatePod), p_data);
	if (first_chunk < count) {
		rd->buffer_update(res->particle_ssbo, 0, (count - first_chunk) * sizeof(AstraGpuParticleStatePod), p_data + first_chunk);
	}
	res->write_cursor = (offset_idx + count) % res->capacity;
	return true;
}

double AstraParticlesGpuBackend::dispatch_compute(uint32_t p_emitter_id, double p_delta, double p_sim_time, const AstraParticleArchetypeDesc &p_desc, const Vector3 &p_global_wind, uint32_t p_tier) {
	RenderingDevice *rd = RenderingDevice::get_singleton();
	const uint32_t tier = MIN(p_tier, 3u);
	GpuEmitterResources *res = emitter_resources.getptr(p_emitter_id);
	if (!rd || !res || !res->valid || !compute_pipelines[tier].is_valid()) {
		return 0.0;
	}
	const uint64_t t0 = Time::get_singleton()->get_ticks_usec();

	uint32_t indirect_reset[4] = { 6u, 0u, 0u, 0u };
	rd->buffer_update(res->indirect_ssbo, 0, 16, indirect_reset);

	AstraGpuSimParamsPod ubo = {};
	ubo.delta_time = float(p_delta);
	ubo.sim_time = float(p_sim_time);
	ubo.max_particles = res->capacity;
	ubo.gravity_scale = p_desc.gravity_scale;
	ubo.gravity[0] = p_desc.gravity.x;
	ubo.gravity[1] = p_desc.gravity.y;
	ubo.gravity[2] = p_desc.gravity.z;
	ubo.wind_scale = p_desc.wind_scale;
	ubo.global_wind[0] = p_global_wind.x;
	ubo.global_wind[1] = p_global_wind.y;
	ubo.global_wind[2] = p_global_wind.z;
	ubo.drag = p_desc.drag;
	ubo.turbulence_strength = p_desc.turbulence_strength;
	ubo.turbulence_freq = p_desc.turbulence_frequency;
	ubo.collision_plane_y = p_desc.collision_plane_y;
	ubo.collision_bounce = p_desc.collision_bounce;
	ubo.color_start[0] = p_desc.color_start.r;
	ubo.color_start[1] = p_desc.color_start.g;
	ubo.color_start[2] = p_desc.color_start.b;
	ubo.color_start[3] = p_desc.color_start.a;
	ubo.color_end[0] = p_desc.color_end.r;
	ubo.color_end[1] = p_desc.color_end.g;
	ubo.color_end[2] = p_desc.color_end.b;
	ubo.color_end[3] = p_desc.color_end.a;
	ubo.size_start = p_desc.size_start;
	ubo.size_end = p_desc.size_end;
	rd->buffer_update(res->sim_ubo, 0, sizeof(AstraGpuSimParamsPod), &ubo);

	RD::ComputeListID cl = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(cl, compute_pipelines[tier]);
	rd->compute_list_bind_uniform_set(cl, res->sim_uniform_set, 0);
	rd->compute_list_bind_uniform_set(cl, res->buffer_uniform_set, 1);
	rd->compute_list_dispatch(cl, (res->capacity + 63u) / 64u, 1u, 1u);
	rd->compute_list_end();

	return double(Time::get_singleton()->get_ticks_usec() - t0);
}

RID AstraParticlesGpuBackend::_ensure_render_pipeline(uint32_t p_tier, RD::FramebufferFormatID p_fb_format) {
	const uint32_t tier = MIN(p_tier, 3u);
	if (!_ensure_tier_shaders(tier) || !render_shaders[tier].is_valid()) {
		return RID();
	}
	const uint64_t key = (uint64_t(tier) << 48) ^ uint64_t(p_fb_format);
	if (RID *existing = render_pipelines.getptr(key)) {
		return *existing;
	}
	RenderingDevice *rd = RenderingDevice::get_singleton();
	if (!rd) {
		return RID();
	}
	RD::PipelineRasterizationState rast;
	rast.cull_mode = RD::POLYGON_CULL_DISABLED;
	RD::PipelineMultisampleState ms;
	RD::PipelineDepthStencilState ds;
	ds.enable_depth_test = true;
	ds.enable_depth_write = false;
	ds.depth_compare_operator = RD::COMPARE_OP_LESS_OR_EQUAL;
	RD::PipelineColorBlendState blend = RD::PipelineColorBlendState::create_blend(1);
	RID pipe = rd->render_pipeline_create(
			render_shaders[tier],
			p_fb_format,
			RD::INVALID_FORMAT_ID,
			RD::RENDER_PRIMITIVE_TRIANGLES,
			rast,
			ms,
			ds,
			blend,
			0);
	render_pipelines[key] = pipe;
	return pipe;
}

uint32_t AstraParticlesGpuBackend::render_all_indirect(RID p_framebuffer, const Transform3D &p_cam_xform, const Projection &p_view_proj, uint32_t p_tier) {
	if (emitter_resources.is_empty() || !p_framebuffer.is_valid()) {
		return 0u;
	}
	RenderingDevice *rd = RenderingDevice::get_singleton();
	if (!rd) {
		return 0u;
	}
	const RD::FramebufferFormatID fb_fmt = rd->framebuffer_get_format(p_framebuffer);
	const RID pipe = _ensure_render_pipeline(p_tier, fb_fmt);
	if (!pipe.is_valid()) {
		return 0u;
	}
	RD::DrawListID dl = rd->draw_list_begin(p_framebuffer, RD::DRAW_DEFAULT_ALL);
	uint32_t drawn = 0u;
	for (const KeyValue<uint32_t, GpuEmitterResources> &kv : emitter_resources) {
		if (kv.value.valid && draw_indirect(dl, pipe, kv.key, p_tier, p_cam_xform, p_view_proj)) {
			drawn++;
		}
	}
	rd->draw_list_end();
	return drawn;
}

bool AstraParticlesGpuBackend::draw_indirect(RD::DrawListID p_draw_list, RID p_render_pipeline, uint32_t p_emitter_id, uint32_t p_tier, const Transform3D &p_cam_xform, const Projection &p_view_proj) {
	RenderingDevice *rd = RenderingDevice::get_singleton();
	GpuEmitterResources *res = emitter_resources.getptr(p_emitter_id);
	if (!rd || !res || !res->valid || !p_render_pipeline.is_valid() || !res->render_globals_set.is_valid() || !res->render_ssbo_set.is_valid()) {
		return false;
	}
	AstraGpuRenderGlobalsPod rg = {};
	for (int c = 0; c < 4; ++c) {
		for (int r = 0; r < 4; ++r) {
			rg.view_proj[c * 4 + r] = p_view_proj.columns[c][r];
		}
	}
	const Vector3 right = p_cam_xform.basis.get_column(Vector3::AXIS_X);
	const Vector3 up = p_cam_xform.basis.get_column(Vector3::AXIS_Y);
	rg.camera_right[0] = right.x; rg.camera_right[1] = right.y; rg.camera_right[2] = right.z;
	rg.camera_up[0] = up.x; rg.camera_up[1] = up.y; rg.camera_up[2] = up.z;
	rd->buffer_update(res->render_ubo, 0, sizeof(AstraGpuRenderGlobalsPod), &rg);

	rd->draw_list_bind_render_pipeline(p_draw_list, p_render_pipeline);
	rd->draw_list_bind_uniform_set(p_draw_list, res->render_globals_set, 0);
	rd->draw_list_bind_uniform_set(p_draw_list, res->render_ssbo_set, 1);
	rd->draw_list_draw_indirect(p_draw_list, false, res->indirect_ssbo, 0, 1, 0);
	return true;
}

void AstraParticlesGpuBackend::invalidate_shaders() {
	RenderingDevice *rd = RenderingDevice::get_singleton();
	if (rd) {
		for (const KeyValue<uint64_t, RID> &kv : render_pipelines) {
			if (kv.value.is_valid()) rd->free_rid(kv.value);
		}
		render_pipelines.clear();
		for (int i = 0; i < 4; ++i) {
			if (compute_pipelines[i].is_valid()) rd->free_rid(compute_pipelines[i]);
			if (compute_shaders[i].is_valid()) rd->free_rid(compute_shaders[i]);
			if (render_shaders[i].is_valid()) rd->free_rid(render_shaders[i]);
			compute_pipelines[i] = RID();
			compute_shaders[i] = RID();
			render_shaders[i] = RID();
			tier_compiled[i] = false;
		}
	}
}

void AstraParticlesGpuBackend::shutdown() {
	LocalVector<uint32_t> ids;
	for (const KeyValue<uint32_t, GpuEmitterResources> &kv : emitter_resources) {
		ids.push_back(kv.key);
	}
	for (uint32_t i = 0; i < ids.size(); ++i) {
		destroy_emitter(ids[i]);
	}
	invalidate_shaders();
}

RID AstraParticlesGpuBackend::get_particle_ssbo(uint32_t p_emitter_id) const {
	const GpuEmitterResources *res = emitter_resources.getptr(p_emitter_id);
	return res ? res->particle_ssbo : RID();
}

RID AstraParticlesGpuBackend::get_indirect_ssbo(uint32_t p_emitter_id) const {
	const GpuEmitterResources *res = emitter_resources.getptr(p_emitter_id);
	return res ? res->indirect_ssbo : RID();
}

RID AstraParticlesGpuBackend::get_render_shader(uint32_t p_tier) const {
	return render_shaders[MIN(p_tier, 3u)];
}
