/**************************************************************************/
/*  xess.cpp                                                              */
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

#include "xess.h"

#ifdef XESS_ENABLED

#include "drivers/xess/xess_context.h"
#include "thirdparty/xess/include/xess.h"

namespace RendererRD {

namespace {

XeSSContext::ImageInfo make_image_info(RID p_texture) {
	XeSSContext::ImageInfo info;
	if (!p_texture.is_valid()) {
		return info;
	}
	RD::TextureFormat format = RD::get_singleton()->texture_get_format(p_texture);
	info.image = RD::get_singleton()->get_driver_resource(RD::DriverResource::DRIVER_RESOURCE_TEXTURE, p_texture);
	info.view = RD::get_singleton()->get_driver_resource(RD::DriverResource::DRIVER_RESOURCE_TEXTURE_VIEW, p_texture);
	info.format = (uint32_t)RD::get_singleton()->get_driver_resource(RD::DriverResource::DRIVER_RESOURCE_TEXTURE_DATA_FORMAT, p_texture);
	info.width = format.width;
	info.height = format.height;
	return info;
}

int quality_from_ratio(Size2i p_internal, Size2i p_target) {
	const float ratio = MIN((float)p_target.width / MAX(1.0f, (float)p_internal.width), (float)p_target.height / MAX(1.0f, (float)p_internal.height));
	if (ratio >= 2.6f) {
		return XESS_QUALITY_SETTING_ULTRA_PERFORMANCE;
	} else if (ratio >= 1.9f) {
		return XESS_QUALITY_SETTING_PERFORMANCE;
	} else if (ratio >= 1.55f) {
		return XESS_QUALITY_SETTING_BALANCED;
	} else if (ratio >= 1.3f) {
		return XESS_QUALITY_SETTING_QUALITY;
	} else if (ratio >= 1.15f) {
		return XESS_QUALITY_SETTING_ULTRA_QUALITY;
	}
	return XESS_QUALITY_SETTING_AA;
}

} // namespace

XeSSEffect::XeSSEffect() {
}

XeSSEffect::~XeSSEffect() {
}

XeSSEffectContext *XeSSEffect::create_context(Size2i p_internal_size, Size2i p_target_size) {
	XeSSEffectContext *context = memnew(XeSSEffectContext);
	context->internal_size = p_internal_size;
	context->target_size = p_target_size;
	context->quality = quality_from_ratio(p_internal_size, p_target_size);
	context->init_flags = 0;
	context->last_effect = this;
	return context;
}

bool XeSSEffect::is_ready(XeSSEffectContext *p_context) {
	if (!p_context || p_context->failed) {
		return false;
	}
	if (!p_context->initialized) {
		return false;
	}
	if (p_context->delay > 0) {
		p_context->delay--;
		return false;
	}
	return true;
}

void XeSSEffect::upscale(const XeSSEffectContext::Parameters &p_params) {
	ERR_FAIL_NULL(p_params.context);

	XeSSEffectContext *context = p_params.context;
	if (context->failed) {
		return;
	}
	context->last_parameters = p_params;

	XeSSContext &xess = XeSSContext::get();
	if (!xess.is_loaded()) {
		context->failed = true;
		WARN_PRINT("XeSS: " + xess.get_last_error());
		return;
	}

	if (!xess.has_context()) {
		void *instance = (void *)(uintptr_t)RD::get_singleton()->get_driver_resource(RD::DriverResource::DRIVER_RESOURCE_TOPMOST_OBJECT, RID());
		void *physical_device = (void *)(uintptr_t)RD::get_singleton()->get_driver_resource(RD::DriverResource::DRIVER_RESOURCE_PHYSICAL_DEVICE, RID());
		void *device = (void *)(uintptr_t)RD::get_singleton()->get_driver_resource(RD::DriverResource::DRIVER_RESOURCE_LOGICAL_DEVICE, RID());
		if (!xess.create_context(instance, physical_device, device)) {
			context->failed = true;
			WARN_PRINT("XeSS: " + xess.get_last_error());
			return;
		}
	}

	if (!context->initialized) {
		// Godot renders with reverse depth, and feeds exposure/reactive only
		// when they exist. XeSS needs to know all of this at init time.
		uint32_t init_flags = 0;
		if (p_params.reverse_depth) {
			init_flags |= XESS_INIT_FLAG_INVERTED_DEPTH;
		}
		if (p_params.exposure.is_valid()) {
			init_flags |= XESS_INIT_FLAG_EXPOSURE_SCALE_TEXTURE;
		}
		if (p_params.reactive.is_valid()) {
			init_flags |= XESS_INIT_FLAG_RESPONSIVE_PIXEL_MASK;
		}
		context->init_flags = init_flags;
		if (!xess.create_viewport_context(nullptr, context->target_size.width, context->target_size.height, context->quality, context->init_flags)) {
			context->failed = true;
			WARN_PRINT("XeSS: " + xess.get_last_error());
			return;
		}
		xess.set_jitter_scale(1.0f, 1.0f);
		xess.set_velocity_scale((float)context->internal_size.width, (float)context->internal_size.height);
		context->initialized = true;
		print_verbose(vformat("XeSS: initialized %dx%d -> %dx%d, quality %d, init flags 0x%x.", context->internal_size.width, context->internal_size.height, context->target_size.width, context->target_size.height, context->quality, context->init_flags));
	}

	RD::CallbackResource resources[6];
	int num_resources = 0;
	resources[num_resources].rid = p_params.color;
	resources[num_resources++].usage = RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE;
	resources[num_resources].rid = p_params.depth;
	resources[num_resources++].usage = RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE;
	resources[num_resources].rid = p_params.velocity;
	resources[num_resources++].usage = RD::CALLBACK_RESOURCE_USAGE_TEXTURE_SAMPLE;
	resources[num_resources].rid = p_params.output;
	resources[num_resources++].usage = RD::CALLBACK_RESOURCE_USAGE_STORAGE_IMAGE_READ_WRITE;

	RD::get_singleton()->draw_command_begin_label("XeSS Upscaling", Color(0.2, 0.6, 1.0));
	RD::get_singleton()->driver_callback_add((RDD::DriverCallback)XeSSEffect::_upscale_internal_graph_callback, context, VectorView<RD::CallbackResource>(resources, num_resources));
	RD::get_singleton()->draw_command_end_label();
}

void XeSSEffect::_upscale_internal_graph_callback(RenderingDeviceDriver *p_driver, RDD::CommandBufferID p_command_buffer, void *p_userdata) {
	XeSSEffectContext *context = (XeSSEffectContext *)p_userdata;
	if (!context || !context->last_effect || context->failed) {
		return;
	}
	context->last_effect->_upscale_internal(p_command_buffer, context->last_parameters);
}

void XeSSEffect::_upscale_internal(RDD::CommandBufferID p_cmdid, const XeSSEffectContext::Parameters &p_params) {
	void *command_buffer = RD::get_singleton()->get_device_driver()->command_buffer_get_native_handle(p_cmdid);

	XeSSContext::ExecuteParams params;
	params.color = make_image_info(p_params.color);
	params.velocity = make_image_info(p_params.velocity);
	params.depth = make_image_info(p_params.depth);
	params.exposure = make_image_info(p_params.exposure);
	params.responsive = make_image_info(p_params.reactive);
	params.output = make_image_info(p_params.output);
	params.jitter_x = p_params.jitter.x * (float)p_params.internal_size.width * 0.5f;
	params.jitter_y = -p_params.jitter.y * (float)p_params.internal_size.height * 0.5f;
	params.exposure_scale = 1.0f;
	params.reset = p_params.reset_accumulation;
	params.input_width = p_params.internal_size.width;
	params.input_height = p_params.internal_size.height;

	XeSSContext::get().execute(command_buffer, params);
}

} // namespace RendererRD

#else // XESS_ENABLED

// Stubs so the renderer can reference the effect unconditionally when XeSS is
// compiled out. Nothing is ever ready, so the viewport falls back to bilinear.
namespace RendererRD {

XeSSEffect::XeSSEffect() {
}

XeSSEffect::~XeSSEffect() {
}

XeSSEffectContext *XeSSEffect::create_context(Size2i p_internal_size, Size2i p_target_size) {
	return nullptr;
}

bool XeSSEffect::is_ready(XeSSEffectContext *p_context) {
	return false;
}

void XeSSEffect::upscale(const XeSSEffectContext::Parameters &p_params) {
}

void XeSSEffect::_upscale_internal(RDD::CommandBufferID p_cmdid, const XeSSEffectContext::Parameters &p_params) {
}

void XeSSEffect::_upscale_internal_graph_callback(RenderingDeviceDriver *p_driver, RDD::CommandBufferID p_command_buffer, void *p_userdata) {
}

} // namespace RendererRD

#endif // XESS_ENABLED
