/**************************************************************************/
/*  fsr3.cpp                                                              */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "fsr3.h"

#ifdef FSR3_ENABLED

#include "core/config/project_settings.h"
#include "drivers/ffx/ffx_context.h"

namespace RendererRD {

static FFXContext::Resource make_resource(RID p_texture) {
	FFXContext::Resource resource;
	if (!p_texture.is_valid()) {
		return resource;
	}
	RD::TextureFormat format = RD::get_singleton()->texture_get_format(p_texture);
	resource.image = RD::get_singleton()->get_driver_resource(RD::DriverResource::DRIVER_RESOURCE_TEXTURE, p_texture);
	resource.format = (uint32_t)RD::get_singleton()->get_driver_resource(RD::DriverResource::DRIVER_RESOURCE_TEXTURE_DATA_FORMAT, p_texture);
	resource.usage = (uint32_t)RD::get_singleton()->get_driver_resource(RD::DriverResource::DRIVER_RESOURCE_TEXTURE_USAGE_FLAGS, p_texture);
	resource.width = format.width;
	resource.height = format.height;
	resource.mip_count = format.mipmaps;
	resource.layer_count = format.array_layers;
	resource.depth = format.usage_bits & RD::TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
	return resource;
}

FSR3Effect::FSR3Effect() {
}

FSR3Effect::~FSR3Effect() {
}

FSR3EffectContext *FSR3Effect::create_context(Size2i p_internal_size, Size2i p_target_size) {
	FSR3EffectContext *context = memnew(FSR3EffectContext);
	context->internal_size = p_internal_size;
	context->target_size = p_target_size;
	context->last_effect = this;
	return context;
}

bool FSR3Effect::is_ready(FSR3EffectContext *p_context) {
	if (!p_context || p_context->failed || !p_context->initialized) {
		return false;
	}
	if (p_context->delay > 0) {
		p_context->delay--;
		return false;
	}
	return true;
}

void FSR3Effect::upscale(const FSR3EffectContext::Parameters &p_params) {
	ERR_FAIL_NULL(p_params.context);

	FSR3EffectContext *context = p_params.context;
	if (context->failed) {
		return;
	}
	context->last_parameters = p_params;

	FFXContext &ffx = FFXContext::get();
	if (!ffx.is_loaded()) {
		context->failed = true;
		WARN_PRINT("FSR3: " + ffx.get_last_error());
		return;
	}

	if (!ffx.has_context()) {
		void *instance = (void *)(uintptr_t)RD::get_singleton()->get_driver_resource(RD::DriverResource::DRIVER_RESOURCE_TOPMOST_OBJECT, RID());
		void *physical_device = (void *)(uintptr_t)RD::get_singleton()->get_driver_resource(RD::DriverResource::DRIVER_RESOURCE_PHYSICAL_DEVICE, RID());
		void *device = (void *)(uintptr_t)RD::get_singleton()->get_driver_resource(RD::DriverResource::DRIVER_RESOURCE_LOGICAL_DEVICE, RID());

		// List what the runtime can provide, and pin the requested
		// implementation. "auto" (the default) keeps the runtime's choice:
		// newest supported, FSR 4 when the GPU supports it, else FSR 3.1.
		Vector<FFXContext::VersionInfo> versions = ffx.query_upscaler_versions(instance, physical_device, device, nullptr);
		static bool versions_logged = false;
		if (!versions_logged) {
			versions_logged = true;
			for (const FFXContext::VersionInfo &version : versions) {
				print_verbose(vformat("FSR: available implementation %s (id %s).", version.name, String::num_uint64(version.id)));
			}
		}

		const String requested_version = GLOBAL_GET("rendering/scaling_3d/fsr_version");
		uint64_t version_id = 0;
		if (!requested_version.is_empty() && requested_version != "auto") {
			bool found = false;
			for (const FFXContext::VersionInfo &version : versions) {
				if (version.name == requested_version) {
					version_id = version.id;
					found = true;
					break;
				}
			}
			if (!found) {
				WARN_PRINT(vformat("FSR: requested implementation \"%s\" is not available; using automatic selection.", requested_version));
			}
		}

		if (!ffx.create_upscaler_context(instance, physical_device, device, nullptr, context->internal_size.width, context->internal_size.height, context->target_size.width, context->target_size.height, true, p_params.reverse_depth, true, version_id)) {
			context->failed = true;
			WARN_PRINT("FSR3: " + ffx.get_last_error());
			return;
		}
		print_verbose(vformat("FSR: upscaler context created %dx%d -> %dx%d (version id %s).", context->internal_size.width, context->internal_size.height, context->target_size.width, context->target_size.height, String::num_uint64(version_id)));
	}
	context->initialized = true;

	RD::CallbackResource resources[5];
	int num_resources = 0;
	resources[num_resources].rid = p_params.color;
	resources[num_resources++].usage = RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE;
	resources[num_resources].rid = p_params.depth;
	resources[num_resources++].usage = RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE;
	resources[num_resources].rid = p_params.velocity;
	resources[num_resources++].usage = RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE;
	resources[num_resources].rid = p_params.output;
	resources[num_resources++].usage = RD::CALLBACK_RESOURCE_USAGE_STORAGE_IMAGE_READ_WRITE;

	RD::get_singleton()->draw_command_begin_label("FSR3 Upscaling", Color(1.0, 0.3, 0.2));
	RD::get_singleton()->driver_callback_add((RDD::DriverCallback)FSR3Effect::_upscale_internal_graph_callback, context, VectorView<RD::CallbackResource>(resources, num_resources));
	RD::get_singleton()->draw_command_end_label();
}

void FSR3Effect::_upscale_internal_graph_callback(RenderingDeviceDriver *p_driver, RDD::CommandBufferID p_command_buffer, void *p_userdata) {
	FSR3EffectContext *context = (FSR3EffectContext *)p_userdata;
	if (!context || !context->last_effect || context->failed) {
		return;
	}
	context->last_effect->_upscale_internal(p_command_buffer, context->last_parameters);
}

void FSR3Effect::_upscale_internal(RDD::CommandBufferID p_cmdid, const FSR3EffectContext::Parameters &p_params) {
	void *command_buffer = RD::get_singleton()->get_device_driver()->command_buffer_get_native_handle(p_cmdid);

	FFXContext::UpscaleParams params;
	params.color = make_resource(p_params.color);
	params.depth = make_resource(p_params.depth);
	params.velocity = make_resource(p_params.velocity);
	params.exposure = make_resource(p_params.exposure);
	params.reactive = make_resource(p_params.reactive);
	params.output = make_resource(p_params.output);
	params.jitter_x = p_params.jitter.x * (float)p_params.internal_size.width * 0.5f;
	params.jitter_y = p_params.jitter.y * (float)p_params.internal_size.height * 0.5f;
	params.render_width = p_params.internal_size.width;
	params.render_height = p_params.internal_size.height;
	params.upscale_width = p_params.context->target_size.width;
	params.upscale_height = p_params.context->target_size.height;
	params.enable_sharpening = p_params.sharpness > 0.0f;
	params.sharpness = p_params.sharpness;
	params.frame_time_ms = p_params.delta_time * 1000.0f;
	params.reset = p_params.reset_accumulation;
	params.camera_near = p_params.z_near;
	params.camera_far = p_params.z_far;
	params.camera_fov_vertical = p_params.fovy;

	FFXContext::get().dispatch_upscale(command_buffer, params);
}

} // namespace RendererRD

#else // FSR3_ENABLED

// Stubs so the renderer can reference the effect unconditionally when FSR 3
// is compiled out. Nothing is ever ready, so the viewport falls back to
// bilinear.
namespace RendererRD {

FSR3Effect::FSR3Effect() {
}

FSR3Effect::~FSR3Effect() {
}

FSR3EffectContext *FSR3Effect::create_context(Size2i p_internal_size, Size2i p_target_size) {
	return nullptr;
}

bool FSR3Effect::is_ready(FSR3EffectContext *p_context) {
	return false;
}

void FSR3Effect::upscale(const FSR3EffectContext::Parameters &p_params) {
}

void FSR3Effect::_upscale_internal(RDD::CommandBufferID p_cmdid, const FSR3EffectContext::Parameters &p_params) {
}

void FSR3Effect::_upscale_internal_graph_callback(RenderingDeviceDriver *p_driver, RDD::CommandBufferID p_command_buffer, void *p_userdata) {
}

} // namespace RendererRD

#endif // FSR3_ENABLED
