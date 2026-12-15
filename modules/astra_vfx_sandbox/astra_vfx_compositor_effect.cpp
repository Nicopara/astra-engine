#include "astra_vfx_compositor_effect.h"

#include "astra_vfx_rd_runner.h"
#include "astra_vfx_sandbox_server.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/time.h"
#include "servers/rendering/renderer_rd/framebuffer_cache_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/render_data_rd.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_server.h"

void AstraVfxCompositorEffect::_free_runner_ptr(uint64_t p_ptr) {
	AstraVfxRdRunner *r = reinterpret_cast<AstraVfxRdRunner *>(uintptr_t(p_ptr));
	if (r) {
		memdelete(r);
	}
}

void AstraVfxCompositorEffect::_rebind_render_callback() {
	if (RenderingServer::get_singleton() && get_rid().is_valid()) {
		RenderingServer::get_singleton()->compositor_effect_set_callback(
				get_rid(),
				RSE::CompositorEffectCallbackType(get_effect_callback_type()),
				callable_mp(this, &AstraVfxCompositorEffect::_on_render_callback));
	}
}

AstraVfxCompositorEffect::AstraVfxCompositorEffect() {
	set_effect_callback_type(EFFECT_CALLBACK_TYPE_POST_TRANSPARENT);
	set_access_resolved_color(true);
	set_access_resolved_depth(true);
	_rebind_render_callback();
}

AstraVfxCompositorEffect::~AstraVfxCompositorEffect() {
	if (runner) {
		AstraVfxRdRunner *r = runner;
		runner = nullptr;
		if (RenderingServer::get_singleton() && RenderingDevice::get_singleton()) {
			RenderingServer::get_singleton()->call_on_render_thread(
					callable_mp_static(&AstraVfxCompositorEffect::_free_runner_ptr).bind(uint64_t(uintptr_t(r))));
		} else {
			memdelete(r);
		}
	}
}

void AstraVfxCompositorEffect::set_vfx_callback_type(EffectCallbackType p_callback_type) {
	set_effect_callback_type(p_callback_type);
	_rebind_render_callback();
}

void AstraVfxCompositorEffect::_on_render_callback(int p_effect_callback_type, const RenderData *p_render_data) {
	AstraVfxSandboxServer *srv = AstraVfxSandboxServer::get_singleton();
	RenderingDevice *rd = RenderingDevice::get_singleton();
	FramebufferCacheRD *fb_cache = FramebufferCacheRD::get_singleton();
	if (!srv || !rd || !fb_cache || !p_render_data) {
		return;
	}

	const RenderDataRD *rd_data = Object::cast_to<RenderDataRD>(p_render_data);
	if (!rd_data || rd_data->render_buffers.is_null() || !rd_data->scene_data) {
		return;
	}

	Ref<RenderSceneBuffersRD> rb = rd_data->render_buffers;
	RenderSceneDataRD *scene_data = rd_data->scene_data;
	if (!rb->has_internal_texture()) {
		return;
	}

	LocalVector<AstraVfxInstanceSnapshot> snapshots;
	Vector3 wind;
	int quality_tier = 2;
	srv->copy_render_snapshots(snapshots, wind, quality_tier);

	if (!runner) {
		runner = memnew(AstraVfxRdRunner(rd, true));
	}

	if (snapshots.is_empty()) {
		runner->prune_dead_instances(snapshots);
		return;
	}

	const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
	const Size2i internal_size = rb->get_internal_size();
	const uint32_t view_count = rb->get_view_count();
	const bool has_depth = rb->has_depth_texture();

	uint32_t total_dispatches = 0u;
	for (uint32_t v = 0; v < view_count; ++v) {
		RID color_tex = rb->get_internal_texture(v);
		if (!color_tex.is_valid()) {
			continue;
		}
		RID depth_tex = has_depth ? rb->get_depth_texture(v) : RID();
		RID fb = fb_cache->get_cache(color_tex);
		if (!fb.is_valid()) {
			continue;
		}

		AstraVfxViewContext view;
		view.framebuffer = fb;
		view.viewport_size = internal_size;
		view.depth_texture = depth_tex;
		if (view_count > 1) {
			const Transform3D eye_xform = scene_data->cam_transform.translated_local(scene_data->get_view_eye_offset(v));
			view.camera_transform = eye_xform;
			view.view_projection = scene_data->get_view_projection(v) * Projection(eye_xform.affine_inverse());
		} else {
			view.camera_transform = scene_data->cam_transform;
			view.view_projection = scene_data->get_cam_projection() * Projection(scene_data->cam_transform.affine_inverse());
		}
		view.z_near = scene_data->z_near;
		view.z_far = scene_data->z_far;
		view.sim_time_global = scene_data->time;
		view.time_step = scene_data->time_step;
		view.global_wind = wind;
		view.visible_layers = scene_data->camera_visible_layers;
		view.run_compute = (v == 0u);
		view.clear_color = false;

		uint32_t view_dispatches = 0u;
		runner->step_and_render_view(view, snapshots, &view_dispatches);
		total_dispatches += view_dispatches;
	}

	runner->prune_dead_instances(snapshots);
	const double render_us = double(Time::get_singleton()->get_ticks_usec() - t0);
	srv->record_render_stats(
			runner->get_compiled_bundle_count(),
			total_dispatches,
			render_us,
			runner->get_estimated_vram_bytes(),
			runner->get_last_compile_error(),
			runner->get_last_error_code());
}

void AstraVfxCompositorEffect::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_vfx_callback_type", "callback_type"), &AstraVfxCompositorEffect::set_vfx_callback_type);
}
