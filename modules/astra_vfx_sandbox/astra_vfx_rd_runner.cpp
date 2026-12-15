#include "astra_vfx_rd_runner.h"

#include "core/os/mutex.h"

#include <cstring>

static Mutex &get_spirv_compile_mutex() {
	static Mutex m;
	return m;
}

static uint64_t _rd_id(RID p_rid) {
	return p_rid.is_valid() ? p_rid.get_id() : 0ULL;
}

static void _pack_projection(float p_dst[16], const Projection &p_proj) {
	for (int c = 0; c < 4; ++c) {
		for (int r = 0; r < 4; ++r) {
			p_dst[c * 4 + r] = float(p_proj.columns[c][r]);
		}
	}
}

static void _pack_frame_uniforms(AstraVfxFrameUniformsPod &r_ubo, const AstraVfxViewContext &p_view, const AstraVfxInstanceSnapshot &p_snap, const Ref<AstraVfxBundle> &p_bundle) {
	std::memset(&r_ubo, 0, sizeof(r_ubo));

	_pack_projection(r_ubo.view_proj, p_view.view_projection);
	_pack_projection(r_ubo.inv_view_proj, p_view.view_projection.inverse());

	const Vector3 cam_pos = p_view.camera_transform.origin;
	const Vector3 cam_right = p_view.camera_transform.basis.get_column(Vector3::AXIS_X);
	const Vector3 cam_up = p_view.camera_transform.basis.get_column(Vector3::AXIS_Y);

	r_ubo.camera_pos[0] = float(cam_pos.x);
	r_ubo.camera_pos[1] = float(cam_pos.y);
	r_ubo.camera_pos[2] = float(cam_pos.z);
	r_ubo.camera_pos[3] = p_view.z_near;

	r_ubo.camera_right[0] = float(cam_right.x);
	r_ubo.camera_right[1] = float(cam_right.y);
	r_ubo.camera_right[2] = float(cam_right.z);
	r_ubo.camera_right[3] = p_view.z_far;

	r_ubo.camera_up[0] = float(cam_up.x);
	r_ubo.camera_up[1] = float(cam_up.y);
	r_ubo.camera_up[2] = float(cam_up.z);
	r_ubo.camera_up[3] = p_bundle.is_valid() ? p_bundle->get_soft_depth_fade() : 0.25f;

	const Basis &b = p_snap.global_transform.basis;
	const Vector3 &o = p_snap.global_transform.origin;
	r_ubo.instance_xform[0] = float(b.rows[0][0]);
	r_ubo.instance_xform[1] = float(b.rows[0][1]);
	r_ubo.instance_xform[2] = float(b.rows[0][2]);
	r_ubo.instance_xform[3] = float(o.x);
	r_ubo.instance_xform[4] = float(b.rows[1][0]);
	r_ubo.instance_xform[5] = float(b.rows[1][1]);
	r_ubo.instance_xform[6] = float(b.rows[1][2]);
	r_ubo.instance_xform[7] = float(o.y);
	r_ubo.instance_xform[8] = float(b.rows[2][0]);
	r_ubo.instance_xform[9] = float(b.rows[2][1]);
	r_ubo.instance_xform[10] = float(b.rows[2][2]);
	r_ubo.instance_xform[11] = float(o.z);

	r_ubo.wind_and_time[0] = float(p_view.global_wind.x);
	r_ubo.wind_and_time[1] = float(p_view.global_wind.y);
	r_ubo.wind_and_time[2] = float(p_view.global_wind.z);
	r_ubo.wind_and_time[3] = p_snap.sim_time;

	const float inv_w = p_view.viewport_size.x > 0 ? (1.0f / float(p_view.viewport_size.x)) : 0.0f;
	const float inv_h = p_view.viewport_size.y > 0 ? (1.0f / float(p_view.viewport_size.y)) : 0.0f;
	r_ubo.delta_and_res[0] = p_snap.delta_time;
	r_ubo.delta_and_res[1] = inv_w;
	r_ubo.delta_and_res[2] = inv_h;
	r_ubo.delta_and_res[3] = float(p_snap.frame_index);

	for (int i = 0; i < 4; ++i) {
		r_ubo.user_params[i][0] = float(p_snap.user_params[i].x);
		r_ubo.user_params[i][1] = float(p_snap.user_params[i].y);
		r_ubo.user_params[i][2] = float(p_snap.user_params[i].z);
		r_ubo.user_params[i][3] = float(p_snap.user_params[i].w);
	}
}

AstraVfxRdRunner::AstraVfxRdRunner(RenderingDevice *p_rd, bool p_is_main_rd) :
		rd(p_rd), is_main_rd(p_is_main_rd) {
}

AstraVfxRdRunner::~AstraVfxRdRunner() {
	shutdown();
}

bool AstraVfxRdRunner::compile_bundle_spirv(RenderingDevice *p_rd, const Ref<AstraVfxBundle> &p_bundle, PackedByteArray &r_comp, PackedByteArray &r_vert, PackedByteArray &r_frag, String &r_error) {
	r_error = String();
	if (!p_rd || p_bundle.is_null() || !p_bundle->has_valid_shaders()) {
		r_error = "Invalid RenderingDevice or empty shader stages in bundle.";
		return false;
	}

	auto compile_stage = [&](RD::ShaderStage p_stage, const String &p_src, const PackedByteArray &p_cached, PackedByteArray &r_out, const char *p_label) -> bool {
		if (!p_cached.is_empty()) {
			r_out = p_cached;
			return true;
		}
		if (p_src.is_empty()) {
			r_error = vformat("Missing %s shader source.", p_label);
			return false;
		}
		String err;
		Vector<uint8_t> spv;
		{
			MutexLock lock(get_spirv_compile_mutex());
			spv = p_rd->shader_compile_spirv_from_source(p_stage, p_src, RD::SHADER_LANGUAGE_GLSL, &err, false);
		}
		if (spv.is_empty() || !err.is_empty()) {
			r_error = vformat("[%s] %s", p_label, err.is_empty() ? String("SPIR-V compile failed.") : err);
			return false;
		}
		r_out = spv;
		return true;
	};

	if (!compile_stage(RD::SHADER_STAGE_COMPUTE, p_bundle->get_compute_glsl(), p_bundle->get_compute_spirv(), r_comp, "compute")) {
		return false;
	}
	if (!compile_stage(RD::SHADER_STAGE_VERTEX, p_bundle->get_vertex_glsl(), p_bundle->get_vertex_spirv(), r_vert, "vertex")) {
		return false;
	}
	if (!compile_stage(RD::SHADER_STAGE_FRAGMENT, p_bundle->get_fragment_glsl(), p_bundle->get_fragment_spirv(), r_frag, "fragment")) {
		return false;
	}
	return true;
}

bool AstraVfxRdRunner::_ensure_common_resources() {
	if (!rd) {
		return false;
	}
	if (!dummy_depth_tex.is_valid()) {
		RD::TextureFormat tf;
		tf.format = RD::DATA_FORMAT_R32_SFLOAT;
		tf.width = 1;
		tf.height = 1;
		tf.usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_CAN_UPDATE_BIT;
		Vector<uint8_t> zbytes;
		zbytes.resize(4);
		float zero_depth = 0.0f;
		std::memcpy(zbytes.ptrw(), &zero_depth, 4);
		Vector<Vector<uint8_t>> data;
		data.push_back(zbytes);
		dummy_depth_tex = rd->texture_create(tf, RD::TextureView(), data);
	}
	if (!depth_sampler.is_valid()) {
		RD::SamplerState ss;
		ss.mag_filter = RD::SAMPLER_FILTER_NEAREST;
		ss.min_filter = RD::SAMPLER_FILTER_NEAREST;
		ss.mip_filter = RD::SAMPLER_FILTER_NEAREST;
		ss.repeat_u = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
		ss.repeat_v = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
		ss.repeat_w = RD::SAMPLER_REPEAT_MODE_CLAMP_TO_EDGE;
		depth_sampler = rd->sampler_create(ss);
	}
	return dummy_depth_tex.is_valid() && depth_sampler.is_valid();
}

void AstraVfxRdRunner::_destroy_bundle_entry(BundleGpuEntry &r_entry) {
	if (!rd) {
		return;
	}
	for (const KeyValue<uint64_t, RID> &kv : r_entry.render_pipelines) {
		if (kv.value.is_valid()) {
			rd->free_rid(kv.value);
		}
	}
	r_entry.render_pipelines.clear();
	if (r_entry.compute_pipeline.is_valid()) {
		rd->free_rid(r_entry.compute_pipeline);
		r_entry.compute_pipeline = RID();
	}
	if (r_entry.compute_shader.is_valid()) {
		rd->free_rid(r_entry.compute_shader);
		r_entry.compute_shader = RID();
	}
	if (r_entry.render_shader.is_valid()) {
		rd->free_rid(r_entry.render_shader);
		r_entry.render_shader = RID();
	}
}

void AstraVfxRdRunner::_destroy_instance_entry(InstanceGpuEntry &r_entry) {
	if (rd) {
		for (const KeyValue<uint64_t, RID> &kv : r_entry.render_set0_by_depth) {
			if (kv.value.is_valid() && rd->uniform_set_is_valid(kv.value)) {
				rd->free_rid(kv.value);
			}
		}
		if (r_entry.render_set1.is_valid() && rd->uniform_set_is_valid(r_entry.render_set1)) {
			rd->free_rid(r_entry.render_set1);
		}
		if (r_entry.compute_set0.is_valid() && rd->uniform_set_is_valid(r_entry.compute_set0)) {
			rd->free_rid(r_entry.compute_set0);
		}
		if (r_entry.compute_set1.is_valid() && rd->uniform_set_is_valid(r_entry.compute_set1)) {
			rd->free_rid(r_entry.compute_set1);
		}
		if (r_entry.particle_ssbo.is_valid()) {
			rd->free_rid(r_entry.particle_ssbo);
		}
		if (r_entry.indirect_ssbo.is_valid()) {
			rd->free_rid(r_entry.indirect_ssbo);
		}
		if (r_entry.scratch_ssbo.is_valid()) {
			rd->free_rid(r_entry.scratch_ssbo);
		}
		if (r_entry.frame_ubo.is_valid()) {
			rd->free_rid(r_entry.frame_ubo);
		}
	}
	r_entry.render_set0_by_depth.clear();
	r_entry.render_set1 = RID();
	r_entry.compute_set0 = RID();
	r_entry.compute_set1 = RID();
	r_entry.particle_ssbo = RID();
	r_entry.indirect_ssbo = RID();
	r_entry.scratch_ssbo = RID();
	r_entry.frame_ubo = RID();
	r_entry.valid = false;
}

AstraVfxRdRunner::BundleGpuEntry *AstraVfxRdRunner::_ensure_bundle_compiled(const Ref<AstraVfxBundle> &p_bundle) {
	if (!rd || p_bundle.is_null() || !p_bundle->has_valid_shaders()) {
		return nullptr;
	}
	const uint64_t bid = uint64_t(p_bundle->get_instance_id());
	const uint64_t rev = p_bundle->get_revision();
	const uint64_t hash = p_bundle->get_content_hash();

	BundleGpuEntry *existing = bundles.getptr(bid);
	if (existing && existing->revision == rev && existing->content_hash == hash) {
		return existing->compile_failed ? nullptr : existing;
	}

	// Free instance uniform sets tied to stale shader revisions before destroying old shaders.
	for (KeyValue<uint32_t, InstanceGpuEntry> &kv : instances) {
		if (kv.value.bound_bundle_id == bid) {
			_destroy_instance_entry(kv.value);
		}
	}

	if (existing) {
		_destroy_bundle_entry(*existing);
	}

	BundleGpuEntry entry;
	entry.revision = rev;
	entry.content_hash = hash;

	PackedByteArray comp_spv;
	PackedByteArray vert_spv;
	PackedByteArray frag_spv;
	String err;
	if (!compile_bundle_spirv(rd, p_bundle, comp_spv, vert_spv, frag_spv, err)) {
		entry.compile_failed = true;
		entry.last_error = err;
		last_compile_error = err;
		last_error_code = 1u;
		bundles[bid] = entry;
		ERR_PRINT(vformat("AstraVfxRdRunner shader compile error (%s): %s", p_bundle->get_effect_name(), err));
		return nullptr;
	}

	Vector<RD::ShaderStageSPIRVData> comp_stages;
	RD::ShaderStageSPIRVData c_stage;
	c_stage.shader_stage = RD::SHADER_STAGE_COMPUTE;
	c_stage.spirv = comp_spv;
	comp_stages.push_back(c_stage);
	entry.compute_shader = rd->shader_create_from_spirv(comp_stages, p_bundle->get_effect_name() + "_comp");
	if (entry.compute_shader.is_valid()) {
		entry.compute_pipeline = rd->compute_pipeline_create(entry.compute_shader);
	}

	Vector<RD::ShaderStageSPIRVData> gfx_stages;
	RD::ShaderStageSPIRVData v_stage;
	v_stage.shader_stage = RD::SHADER_STAGE_VERTEX;
	v_stage.spirv = vert_spv;
	RD::ShaderStageSPIRVData f_stage;
	f_stage.shader_stage = RD::SHADER_STAGE_FRAGMENT;
	f_stage.spirv = frag_spv;
	gfx_stages.push_back(v_stage);
	gfx_stages.push_back(f_stage);
	entry.render_shader = rd->shader_create_from_spirv(gfx_stages, p_bundle->get_effect_name() + "_gfx");

	if (!entry.compute_shader.is_valid() || !entry.compute_pipeline.is_valid() || !entry.render_shader.is_valid()) {
		_destroy_bundle_entry(entry);
		entry.compile_failed = true;
		entry.last_error = "RenderingDevice rejected SPIR-V pipeline creation.";
		last_compile_error = entry.last_error;
		last_error_code = 2u;
		bundles[bid] = entry;
		return nullptr;
	}

	entry.compile_failed = false;
	last_compile_error = String();
	last_error_code = 0u;
	bundles[bid] = entry;
	return bundles.getptr(bid);
}

AstraVfxRdRunner::InstanceGpuEntry *AstraVfxRdRunner::_ensure_instance_gpu(const AstraVfxInstanceSnapshot &p_snap, BundleGpuEntry *p_bundle_gpu) {
	if (!rd || !p_bundle_gpu || p_snap.bundle.is_null()) {
		return nullptr;
	}
	const uint64_t bid = uint64_t(p_snap.bundle->get_instance_id());
	const uint64_t rev = p_snap.bundle->get_revision();
	const uint32_t cap = uint32_t(MAX(1, p_snap.bundle->get_max_particles()));
	const uint32_t scratch = uint32_t(MAX(0, p_snap.bundle->get_scratch_buffer_bytes()));

	InstanceGpuEntry *inst = instances.getptr(p_snap.instance_id);
	if (inst && inst->valid && inst->bound_bundle_id == bid && inst->bound_revision == rev && inst->capacity == cap && inst->scratch_bytes == scratch) {
		if (inst->last_reset_epoch != p_snap.reset_epoch) {
			Vector<uint8_t> zeros;
			zeros.resize(int64_t(cap) * sizeof(AstraVfxParticlePod));
			std::memset(zeros.ptrw(), 0, size_t(zeros.size()));
			rd->buffer_update(inst->particle_ssbo, 0, uint32_t(zeros.size()), zeros.ptr());
			if (inst->scratch_ssbo.is_valid() && scratch > 0) {
				Vector<uint8_t> szeros;
				szeros.resize(int64_t(scratch));
				std::memset(szeros.ptrw(), 0, size_t(szeros.size()));
				rd->buffer_update(inst->scratch_ssbo, 0, scratch, szeros.ptr());
			}
			inst->last_reset_epoch = p_snap.reset_epoch;
		}
		return inst;
	}

	if (inst) {
		_destroy_instance_entry(*inst);
	}

	InstanceGpuEntry ni;
	ni.bound_bundle_id = bid;
	ni.bound_revision = rev;
	ni.capacity = cap;
	ni.scratch_bytes = scratch;
	ni.last_reset_epoch = p_snap.reset_epoch;

	Vector<uint8_t> p_zeros;
	p_zeros.resize(int64_t(cap) * sizeof(AstraVfxParticlePod));
	std::memset(p_zeros.ptrw(), 0, size_t(p_zeros.size()));
	ni.particle_ssbo = rd->storage_buffer_create(uint32_t(p_zeros.size()), p_zeros);

	uint32_t ind_init[4] = { uint32_t(MAX(3, p_snap.bundle->get_vertices_per_instance())), 0u, 0u, 0u };
	Vector<uint8_t> ind_bytes;
	ind_bytes.resize(16);
	std::memcpy(ind_bytes.ptrw(), ind_init, 16);
	ni.indirect_ssbo = rd->storage_buffer_create(16, ind_bytes, RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);

	if (scratch > 0) {
		Vector<uint8_t> s_zeros;
		s_zeros.resize(int64_t(scratch));
		std::memset(s_zeros.ptrw(), 0, size_t(s_zeros.size()));
		ni.scratch_ssbo = rd->storage_buffer_create(scratch, s_zeros);
	}

	Vector<uint8_t> ubo_zeros;
	ubo_zeros.resize(sizeof(AstraVfxFrameUniformsPod));
	std::memset(ubo_zeros.ptrw(), 0, sizeof(AstraVfxFrameUniformsPod));
	ni.frame_ubo = rd->uniform_buffer_create(uint32_t(sizeof(AstraVfxFrameUniformsPod)), ubo_zeros);

	Vector<RD::Uniform> comp_s0;
	comp_s0.push_back(RD::Uniform(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 0, ni.frame_ubo));
	ni.compute_set0 = rd->uniform_set_create(comp_s0, p_bundle_gpu->compute_shader, 0);

	Vector<RD::Uniform> comp_s1;
	comp_s1.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, ni.particle_ssbo));
	comp_s1.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, ni.indirect_ssbo));
	if (ni.scratch_ssbo.is_valid()) {
		comp_s1.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, ni.scratch_ssbo));
	}
	ni.compute_set1 = rd->uniform_set_create(comp_s1, p_bundle_gpu->compute_shader, 1);

	Vector<RD::Uniform> gfx_s1;
	gfx_s1.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, ni.particle_ssbo));
	if (ni.scratch_ssbo.is_valid()) {
		gfx_s1.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, ni.scratch_ssbo));
	}
	ni.render_set1 = rd->uniform_set_create(gfx_s1, p_bundle_gpu->render_shader, 1);

	ni.valid = ni.particle_ssbo.is_valid() && ni.indirect_ssbo.is_valid() && ni.frame_ubo.is_valid() &&
			ni.compute_set0.is_valid() && ni.compute_set1.is_valid() && ni.render_set1.is_valid();

	if (!ni.valid) {
		_destroy_instance_entry(ni);
		last_compile_error = "Failed to allocate RenderingDevice buffers or uniform sets.";
		last_error_code = 3u;
		return nullptr;
	}

	instances[p_snap.instance_id] = ni;
	return instances.getptr(p_snap.instance_id);
}

RID AstraVfxRdRunner::_ensure_render_pipeline(BundleGpuEntry *p_bundle_gpu, const Ref<AstraVfxBundle> &p_bundle, RD::FramebufferFormatID p_fb_fmt) {
	if (!rd || !p_bundle_gpu || !p_bundle_gpu->render_shader.is_valid() || p_bundle.is_null()) {
		return RID();
	}
	const int blend_mode = p_bundle->get_blend_mode();
	const uint64_t key = uint64_t(p_fb_fmt) ^ (uint64_t(blend_mode) << 52);
	if (RID *existing = p_bundle_gpu->render_pipelines.getptr(key)) {
		if (existing->is_valid()) {
			return *existing;
		}
	}

	RD::PipelineRasterizationState rast;
	rast.cull_mode = RD::POLYGON_CULL_DISABLED;

	RD::PipelineMultisampleState ms;
	ms.sample_count = rd->framebuffer_format_get_texture_samples(p_fb_fmt);

	// Depth occlusion & soft-fade are performed in fragment shader against sampled scene depth,
	// avoiding Vulkan framebuffer depth attachment + sampled texture layout conflicts.
	RD::PipelineDepthStencilState ds;
	ds.enable_depth_test = false;
	ds.enable_depth_write = false;
	ds.depth_compare_operator = RD::COMPARE_OP_GREATER_OR_EQUAL;

	RD::PipelineColorBlendState blend;
	RD::PipelineColorBlendState::Attachment att;
	att.enable_blend = true;
	if (blend_mode == ASTRA_VFX_BLEND_ADDITIVE) {
		att.src_color_blend_factor = RD::BLEND_FACTOR_ONE;
		att.dst_color_blend_factor = RD::BLEND_FACTOR_ONE;
		att.color_blend_op = RD::BLEND_OP_ADD;
		att.src_alpha_blend_factor = RD::BLEND_FACTOR_ONE;
		att.dst_alpha_blend_factor = RD::BLEND_FACTOR_ONE;
		att.alpha_blend_op = RD::BLEND_OP_ADD;
	} else if (blend_mode == ASTRA_VFX_BLEND_ALPHA_PREMUL) {
		att.src_color_blend_factor = RD::BLEND_FACTOR_ONE;
		att.dst_color_blend_factor = RD::BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
		att.color_blend_op = RD::BLEND_OP_ADD;
		att.src_alpha_blend_factor = RD::BLEND_FACTOR_ONE;
		att.dst_alpha_blend_factor = RD::BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
		att.alpha_blend_op = RD::BLEND_OP_ADD;
	} else {
		att.src_color_blend_factor = RD::BLEND_FACTOR_SRC_ALPHA;
		att.dst_color_blend_factor = RD::BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
		att.color_blend_op = RD::BLEND_OP_ADD;
		att.src_alpha_blend_factor = RD::BLEND_FACTOR_SRC_ALPHA;
		att.dst_alpha_blend_factor = RD::BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
		att.alpha_blend_op = RD::BLEND_OP_ADD;
	}
	blend.attachments.push_back(att);

	RID pipe = rd->render_pipeline_create(
			p_bundle_gpu->render_shader,
			p_fb_fmt,
			RD::INVALID_FORMAT_ID,
			RD::RENDER_PRIMITIVE_TRIANGLES,
			rast,
			ms,
			ds,
			blend,
			0);
	if (pipe.is_valid()) {
		p_bundle_gpu->render_pipelines[key] = pipe;
	}
	return pipe;
}

RID AstraVfxRdRunner::_ensure_render_set0(InstanceGpuEntry *p_inst_gpu, BundleGpuEntry *p_bundle_gpu, RID p_depth_tex) {
	const RID effective_depth = p_depth_tex.is_valid() ? p_depth_tex : dummy_depth_tex;
	const uint64_t key = _rd_id(effective_depth) ^ (_rd_id(p_bundle_gpu->render_shader) * 11400714819323198485ULL);
	if (RID *existing = p_inst_gpu->render_set0_by_depth.getptr(key)) {
		if (existing->is_valid() && rd->uniform_set_is_valid(*existing)) {
			return *existing;
		}
		p_inst_gpu->render_set0_by_depth.erase(key);
	}

	Vector<RD::Uniform> uniforms;
	uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 0, p_inst_gpu->frame_ubo));

	RD::Uniform u_depth;
	u_depth.uniform_type = RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE;
	u_depth.binding = 1;
	u_depth.append_id(depth_sampler);
	u_depth.append_id(effective_depth);
	uniforms.push_back(u_depth);

	RID uset = rd->uniform_set_create(uniforms, p_bundle_gpu->render_shader, 0);
	if (uset.is_valid()) {
		p_inst_gpu->render_set0_by_depth[key] = uset;
	}
	return uset;
}

uint32_t AstraVfxRdRunner::step_and_render_view(const AstraVfxViewContext &p_view, const LocalVector<AstraVfxInstanceSnapshot> &p_snapshots, uint32_t *r_dispatches) {
	if (r_dispatches) {
		*r_dispatches = 0u;
	}
	if (!rd || !p_view.framebuffer.is_valid() || p_snapshots.is_empty() || !_ensure_common_resources()) {
		return 0u;
	}

	struct DrawItem {
		BundleGpuEntry *bundle_gpu = nullptr;
		InstanceGpuEntry *inst_gpu = nullptr;
		RID pipeline;
		RID render_set0;
	};
	LocalVector<DrawItem> draw_items;
	draw_items.reserve(p_snapshots.size());

	const RD::FramebufferFormatID fb_fmt = rd->framebuffer_get_format(p_view.framebuffer);
	uint32_t dispatches = 0u;

	for (uint32_t i = 0; i < p_snapshots.size(); ++i) {
		const AstraVfxInstanceSnapshot &snap = p_snapshots[i];
		if (!snap.visible || (snap.layers & p_view.visible_layers) == 0u || snap.bundle.is_null()) {
			continue;
		}
		BundleGpuEntry *bg = _ensure_bundle_compiled(snap.bundle);
		if (!bg) {
			continue;
		}
		InstanceGpuEntry *ig = _ensure_instance_gpu(snap, bg);
		if (!ig) {
			continue;
		}

		AstraVfxFrameUniformsPod ubo;
		_pack_frame_uniforms(ubo, p_view, snap, snap.bundle);
		rd->buffer_update(ig->frame_ubo, 0, sizeof(AstraVfxFrameUniformsPod), &ubo);

		if (p_view.run_compute) {
			uint32_t ind_reset[4] = { uint32_t(MAX(3, snap.bundle->get_vertices_per_instance())), 0u, 0u, 0u };
			rd->buffer_update(ig->indirect_ssbo, 0, 16, ind_reset);

			const uint32_t wg = uint32_t(MAX(1, snap.bundle->get_workgroup_size()));
			const uint32_t groups_x = (ig->capacity + wg - 1u) / wg;
			RD::ComputeListID cl = rd->compute_list_begin();
			rd->compute_list_bind_compute_pipeline(cl, bg->compute_pipeline);
			rd->compute_list_bind_uniform_set(cl, ig->compute_set0, 0);
			rd->compute_list_bind_uniform_set(cl, ig->compute_set1, 1);
			rd->compute_list_dispatch(cl, MAX(1u, groups_x), 1u, 1u);
			rd->compute_list_end();
			dispatches++;
		}

		RID pipe = _ensure_render_pipeline(bg, snap.bundle, fb_fmt);
		RID rset0 = _ensure_render_set0(ig, bg, p_view.depth_texture);
		if (pipe.is_valid() && rset0.is_valid() && ig->render_set1.is_valid()) {
			draw_items.push_back({ bg, ig, pipe, rset0 });
		}
	}

	if (r_dispatches) {
		*r_dispatches = dispatches;
	}
	if (draw_items.is_empty()) {
		return 0u;
	}

	RD::DrawListID dl = RD::INVALID_ID;
	if (p_view.clear_color) {
		Vector<Color> clear_colors;
		clear_colors.push_back(Color(0.0f, 0.0f, 0.0f, 0.0f));
		dl = rd->draw_list_begin(p_view.framebuffer, RD::DRAW_CLEAR_COLOR_0, clear_colors);
	} else {
		dl = rd->draw_list_begin(p_view.framebuffer, RD::DRAW_DEFAULT_ALL);
	}

	uint32_t drawn = 0u;
	for (uint32_t i = 0; i < draw_items.size(); ++i) {
		const DrawItem &item = draw_items[i];
		rd->draw_list_bind_render_pipeline(dl, item.pipeline);
		rd->draw_list_bind_uniform_set(dl, item.render_set0, 0);
		rd->draw_list_bind_uniform_set(dl, item.inst_gpu->render_set1, 1);
		rd->draw_list_draw_indirect(dl, false, item.inst_gpu->indirect_ssbo, 0, 1, 0);
		drawn++;
	}
	rd->draw_list_end();
	return drawn;
}

void AstraVfxRdRunner::prune_dead_instances(const LocalVector<AstraVfxInstanceSnapshot> &p_live) {
	LocalVector<uint32_t> to_remove;
	for (const KeyValue<uint32_t, InstanceGpuEntry> &kv : instances) {
		bool found = false;
		for (uint32_t i = 0; i < p_live.size(); ++i) {
			if (p_live[i].instance_id == kv.key) {
				found = true;
				break;
			}
		}
		if (!found) {
			to_remove.push_back(kv.key);
		}
	}
	for (uint32_t i = 0; i < to_remove.size(); ++i) {
		if (InstanceGpuEntry *e = instances.getptr(to_remove[i])) {
			_destroy_instance_entry(*e);
		}
		instances.erase(to_remove[i]);
	}
}

void AstraVfxRdRunner::shutdown() {
	if (is_main_rd && RenderingDevice::get_singleton() != rd) {
		instances.clear();
		bundles.clear();
		depth_sampler = RID();
		dummy_depth_tex = RID();
		rd = nullptr;
		return;
	}
	LocalVector<uint32_t> inst_ids;
	for (const KeyValue<uint32_t, InstanceGpuEntry> &kv : instances) {
		inst_ids.push_back(kv.key);
	}
	for (uint32_t i = 0; i < inst_ids.size(); ++i) {
		if (InstanceGpuEntry *e = instances.getptr(inst_ids[i])) {
			_destroy_instance_entry(*e);
		}
	}
	instances.clear();

	LocalVector<uint64_t> bundle_ids;
	for (const KeyValue<uint64_t, BundleGpuEntry> &kv : bundles) {
		bundle_ids.push_back(kv.key);
	}
	for (uint32_t i = 0; i < bundle_ids.size(); ++i) {
		if (BundleGpuEntry *b = bundles.getptr(bundle_ids[i])) {
			_destroy_bundle_entry(*b);
		}
	}
	bundles.clear();

	if (rd) {
		if (depth_sampler.is_valid()) {
			rd->free_rid(depth_sampler);
		}
		if (dummy_depth_tex.is_valid()) {
			rd->free_rid(dummy_depth_tex);
		}
	}
	depth_sampler = RID();
	dummy_depth_tex = RID();
}

uint32_t AstraVfxRdRunner::get_compiled_bundle_count() const {
	uint32_t count = 0;
	for (const KeyValue<uint64_t, BundleGpuEntry> &kv : bundles) {
		if (!kv.value.compile_failed && kv.value.compute_pipeline.is_valid() && kv.value.render_shader.is_valid()) {
			count++;
		}
	}
	return count;
}

uint64_t AstraVfxRdRunner::get_estimated_vram_bytes() const {
	uint64_t total = 0;
	for (const KeyValue<uint32_t, InstanceGpuEntry> &kv : instances) {
		if (kv.value.valid) {
			total += uint64_t(kv.value.capacity) * sizeof(AstraVfxParticlePod) + 16ULL + uint64_t(kv.value.scratch_bytes) + sizeof(AstraVfxFrameUniformsPod);
		}
	}
	return total;
}
