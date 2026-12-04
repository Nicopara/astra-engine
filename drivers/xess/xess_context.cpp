/**************************************************************************/
/*  xess_context.cpp                                                      */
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

#include "xess_context.h"

#ifdef XESS_ENABLED

#if defined(WINDOWS_ENABLED)
#include "thirdparty/xess/include/xess_vk.h"

#include <windows.h>

namespace {

using PFN_xessVKGetRequiredInstanceExtensions = decltype(&xessVKGetRequiredInstanceExtensions);
using PFN_xessVKGetRequiredDeviceExtensions = decltype(&xessVKGetRequiredDeviceExtensions);
using PFN_xessVKGetRequiredDeviceFeatures = decltype(&xessVKGetRequiredDeviceFeatures);
using PFN_xessVKCreateContext = decltype(&xessVKCreateContext);
using PFN_xessVKInit = decltype(&xessVKInit);
using PFN_xessVKExecute = decltype(&xessVKExecute);
using PFN_xessVKBuildPipelines = decltype(&xessVKBuildPipelines);
using PFN_xessDestroyContext = decltype(&xessDestroyContext);
using PFN_xessGetProperties = decltype(&xessGetProperties);
using PFN_xessGetOptimalInputResolution = decltype(&xessGetOptimalInputResolution);
using PFN_xessSetVelocityScale = decltype(&xessSetVelocityScale);
using PFN_xessSetJitterScale = decltype(&xessSetJitterScale);
using PFN_xessSetExposureMultiplier = decltype(&xessSetExposureMultiplier);
using PFN_xessSetLoggingCallback = decltype(&xessSetLoggingCallback);

struct XeSSFunctions {
	PFN_xessVKGetRequiredInstanceExtensions GetRequiredInstanceExtensions = nullptr;
	PFN_xessVKGetRequiredDeviceExtensions GetRequiredDeviceExtensions = nullptr;
	PFN_xessVKGetRequiredDeviceFeatures GetRequiredDeviceFeatures = nullptr;
	PFN_xessVKCreateContext CreateContext = nullptr;
	PFN_xessVKInit Init = nullptr;
	PFN_xessVKExecute Execute = nullptr;
	PFN_xessVKBuildPipelines BuildPipelines = nullptr;
	PFN_xessDestroyContext DestroyContext = nullptr;
	PFN_xessGetProperties GetProperties = nullptr;
	PFN_xessGetOptimalInputResolution GetOptimalInputResolution = nullptr;
	PFN_xessSetVelocityScale SetVelocityScale = nullptr;
	PFN_xessSetJitterScale SetJitterScale = nullptr;
	PFN_xessSetExposureMultiplier SetExposureMultiplier = nullptr;
	PFN_xessSetLoggingCallback SetLoggingCallback = nullptr;
};

XeSSFunctions fx;

const char *result_to_string(xess_result_t p_result) {
	switch (p_result) {
		case XESS_RESULT_SUCCESS:
			return "XESS_RESULT_SUCCESS";
		case XESS_RESULT_WARNING_NONEXISTING_FOLDER:
			return "XESS_RESULT_WARNING_NONEXISTING_FOLDER";
		case XESS_RESULT_WARNING_OLD_DRIVER:
			return "XESS_RESULT_WARNING_OLD_DRIVER";
		case XESS_RESULT_ERROR_UNSUPPORTED_DEVICE:
			return "XESS_RESULT_ERROR_UNSUPPORTED_DEVICE";
		case XESS_RESULT_ERROR_UNSUPPORTED_DRIVER:
			return "XESS_RESULT_ERROR_UNSUPPORTED_DRIVER";
		case XESS_RESULT_ERROR_UNINITIALIZED:
			return "XESS_RESULT_ERROR_UNINITIALIZED";
		case XESS_RESULT_ERROR_INVALID_ARGUMENT:
			return "XESS_RESULT_ERROR_INVALID_ARGUMENT";
		case XESS_RESULT_ERROR_DEVICE_OUT_OF_MEMORY:
			return "XESS_RESULT_ERROR_DEVICE_OUT_OF_MEMORY";
		case XESS_RESULT_ERROR_DEVICE:
			return "XESS_RESULT_ERROR_DEVICE";
		case XESS_RESULT_ERROR_NOT_IMPLEMENTED:
			return "XESS_RESULT_ERROR_NOT_IMPLEMENTED";
		case XESS_RESULT_ERROR_INVALID_CONTEXT:
			return "XESS_RESULT_ERROR_INVALID_CONTEXT";
		case XESS_RESULT_ERROR_OPERATION_IN_PROGRESS:
			return "XESS_RESULT_ERROR_OPERATION_IN_PROGRESS";
		case XESS_RESULT_ERROR_UNSUPPORTED:
			return "XESS_RESULT_ERROR_UNSUPPORTED";
		case XESS_RESULT_ERROR_CANT_LOAD_LIBRARY:
			return "XESS_RESULT_ERROR_CANT_LOAD_LIBRARY";
		case XESS_RESULT_ERROR_WRONG_CALL_ORDER:
			return "XESS_RESULT_ERROR_WRONG_CALL_ORDER";
		default:
			return "XESS_RESULT_ERROR_UNKNOWN";
	}
}

xess_quality_settings_t quality_from_scale(uint32_t p_input_width, uint32_t p_input_height, uint32_t p_output_width, uint32_t p_output_height) {
	const float ratio = MIN((float)p_output_width / MAX(1.0f, (float)p_input_width), (float)p_output_height / MAX(1.0f, (float)p_input_height));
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

void fill_image(xess_vk_image_view_info &r_target, const XeSSContext::ImageInfo &p_source, bool p_depth) {
	r_target.imageView = (VkImageView)p_source.view;
	r_target.image = (VkImage)p_source.image;
	r_target.subresourceRange.aspectMask = p_depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
	r_target.subresourceRange.baseMipLevel = p_source.mip;
	r_target.subresourceRange.levelCount = 1;
	r_target.subresourceRange.baseArrayLayer = p_source.layer;
	r_target.subresourceRange.layerCount = 1;
	r_target.format = (VkFormat)p_source.format;
	r_target.width = p_source.width;
	r_target.height = p_source.height;
}

} // namespace
#endif // WINDOWS_ENABLED

XeSSContext &XeSSContext::get() {
	static XeSSContext context;
	return context;
}

XeSSContext::~XeSSContext() {
	destroy_viewport_context();
	destroy_context();
#if defined(WINDOWS_ENABLED)
	if (_module) {
		FreeLibrary((HMODULE)_module);
		_module = nullptr;
	}
#endif
}

void XeSSContext::load() {
#if defined(WINDOWS_ENABLED)
	if (_module) {
		return;
	}
	_module = LoadLibraryA("libxess.dll");
	if (!_module) {
		last_error = "libxess.dll was not found next to the editor (use the XeSS installer).";
		return;
	}
#define XESS_GETPROC(member, name) fx.member = (decltype(fx.member))(void *)GetProcAddress((HMODULE)_module, name)
	XESS_GETPROC(GetRequiredInstanceExtensions, "xessVKGetRequiredInstanceExtensions");
	XESS_GETPROC(GetRequiredDeviceExtensions, "xessVKGetRequiredDeviceExtensions");
	XESS_GETPROC(GetRequiredDeviceFeatures, "xessVKGetRequiredDeviceFeatures");
	XESS_GETPROC(CreateContext, "xessVKCreateContext");
	XESS_GETPROC(Init, "xessVKInit");
	XESS_GETPROC(Execute, "xessVKExecute");
	XESS_GETPROC(BuildPipelines, "xessVKBuildPipelines");
	XESS_GETPROC(DestroyContext, "xessDestroyContext");
	XESS_GETPROC(GetProperties, "xessGetProperties");
	XESS_GETPROC(GetOptimalInputResolution, "xessGetOptimalInputResolution");
	XESS_GETPROC(SetVelocityScale, "xessSetVelocityScale");
	XESS_GETPROC(SetJitterScale, "xessSetJitterScale");
	XESS_GETPROC(SetExposureMultiplier, "xessSetExposureMultiplier");
	XESS_GETPROC(SetLoggingCallback, "xessSetLoggingCallback");
#undef XESS_GETPROC
#endif
}

bool XeSSContext::is_loaded() const {
#if defined(WINDOWS_ENABLED)
	return _module != nullptr && fx.CreateContext != nullptr && fx.Init != nullptr && fx.Execute != nullptr;
#else
	return false;
#endif
}

bool XeSSContext::get_instance_extensions(Vector<const char *> &r_extensions, uint32_t &r_min_api_version) {
#if defined(WINDOWS_ENABLED)
	if (!is_loaded() || fx.GetRequiredInstanceExtensions == nullptr) {
		return false;
	}
	uint32_t count = 0;
	const char *const *extensions = nullptr;
	uint32_t min_api = 0;
	xess_result_t result = fx.GetRequiredInstanceExtensions(&count, &extensions, &min_api);
	if (result != XESS_RESULT_SUCCESS) {
		last_error = result_to_string(result);
		return false;
	}
	for (uint32_t i = 0; i < count; i++) {
		r_extensions.push_back(extensions[i]);
	}
	r_min_api_version = min_api;
	return true;
#else
	return false;
#endif
}

bool XeSSContext::get_device_extensions(void *p_instance, void *p_physical_device, Vector<const char *> &r_extensions) {
#if defined(WINDOWS_ENABLED)
	if (!is_loaded() || fx.GetRequiredDeviceExtensions == nullptr) {
		return false;
	}
	uint32_t count = 0;
	const char *const *extensions = nullptr;
	xess_result_t result = fx.GetRequiredDeviceExtensions((VkInstance)p_instance, (VkPhysicalDevice)p_physical_device, &count, &extensions);
	if (result != XESS_RESULT_SUCCESS) {
		last_error = result_to_string(result);
		return false;
	}
	for (uint32_t i = 0; i < count; i++) {
		r_extensions.push_back(extensions[i]);
	}
	return true;
#else
	return false;
#endif
}

bool XeSSContext::apply_device_features(void *p_instance, void *p_physical_device, void **p_feature_chain) {
#if defined(WINDOWS_ENABLED)
	if (!is_loaded() || fx.GetRequiredDeviceFeatures == nullptr) {
		return false;
	}
	void *chain = *p_feature_chain;
	xess_result_t result = fx.GetRequiredDeviceFeatures((VkInstance)p_instance, (VkPhysicalDevice)p_physical_device, &chain);
	if (result != XESS_RESULT_SUCCESS) {
		last_error = result_to_string(result);
		return false;
	}
	*p_feature_chain = chain;
	return true;
#else
	return false;
#endif
}

bool XeSSContext::is_device_supported() const {
	return device_supported;
}

void XeSSContext::set_device_supported(bool p_supported) {
	device_supported = p_supported;
	if (!p_supported) {
		last_error = "XeSS is not supported by this Vulkan device (its required extensions or features are missing).";
	}
}

bool XeSSContext::create_context(void *p_instance, void *p_physical_device, void *p_device) {
#if defined(WINDOWS_ENABLED)
	if (!is_loaded()) {
		return false;
	}
	if (!device_supported) {
		return false;
	}
	if (_device_context) {
		return true;
	}
	xess_context_handle_t handle = nullptr;
	xess_result_t result = fx.CreateContext((VkInstance)p_instance, (VkPhysicalDevice)p_physical_device, (VkDevice)p_device, &handle);
	if (result != XESS_RESULT_SUCCESS) {
		last_error = result_to_string(result);
		return false;
	}
	_device_context = handle;
	return true;
#else
	return false;
#endif
}

void XeSSContext::destroy_context() {
#if defined(WINDOWS_ENABLED)
	if (_device_context && fx.DestroyContext) {
		fx.DestroyContext((xess_context_handle_t)_device_context);
	}
	_device_context = nullptr;
#endif
}

bool XeSSContext::has_context() const {
	return _device_context != nullptr;
}

bool XeSSContext::create_viewport_context(void *p_pipeline_cache, uint32_t p_output_width, uint32_t p_output_height, int p_quality, uint32_t p_init_flags) {
#if defined(WINDOWS_ENABLED)
	if (!_device_context || !fx.Init) {
		return false;
	}
	destroy_viewport_context();
	// XeSS uses one context per device; re-initializing retargets it.
	xess_vk_init_params_t params = {};
	params.outputResolution.x = p_output_width;
	params.outputResolution.y = p_output_height;
	params.qualitySetting = p_quality > 0 ? (xess_quality_settings_t)p_quality : quality_from_scale(p_output_width, p_output_height, p_output_width, p_output_height);
	params.initFlags = p_init_flags;
	params.creationNodeMask = 0;
	params.visibleNodeMask = 0;
	params.tempBufferHeap = VK_NULL_HANDLE;
	params.bufferHeapOffset = 0;
	params.tempTextureHeap = VK_NULL_HANDLE;
	params.textureHeapOffset = 0;
	params.pipelineCache = (VkPipelineCache)p_pipeline_cache;
	if (fx.BuildPipelines) {
		xess_result_t build_result = fx.BuildPipelines((xess_context_handle_t)_device_context, (VkPipelineCache)p_pipeline_cache, true, p_init_flags);
		if (build_result != XESS_RESULT_SUCCESS) {
			last_error = result_to_string(build_result);
			return false;
		}
	}
	xess_result_t result = fx.Init((xess_context_handle_t)_device_context, &params);
	if (result != XESS_RESULT_SUCCESS) {
		last_error = result_to_string(result);
		return false;
	}
	_viewport_context = _device_context;
	return true;
#else
	return false;
#endif
}

void XeSSContext::destroy_viewport_context() {
	_viewport_context = nullptr;
}

bool XeSSContext::has_viewport_context() const {
	return _viewport_context != nullptr;
}

bool XeSSContext::get_optimal_input_resolution(uint32_t p_output_width, uint32_t p_output_height, int p_quality, uint32_t &r_width, uint32_t &r_height) {
#if defined(WINDOWS_ENABLED)
	if (!_device_context || !fx.GetOptimalInputResolution) {
		return false;
	}
	xess_2d_t output = { p_output_width, p_output_height };
	xess_2d_t optimal = {};
	xess_2d_t min = {};
	xess_2d_t max = {};
	xess_result_t result = fx.GetOptimalInputResolution((xess_context_handle_t)_device_context, &output, (xess_quality_settings_t)p_quality, &optimal, &min, &max);
	if (result != XESS_RESULT_SUCCESS) {
		last_error = result_to_string(result);
		return false;
	}
	r_width = optimal.x;
	r_height = optimal.y;
	return true;
#else
	return false;
#endif
}

void XeSSContext::set_velocity_scale(float p_x, float p_y) {
#if defined(WINDOWS_ENABLED)
	if (_device_context && fx.SetVelocityScale) {
		fx.SetVelocityScale((xess_context_handle_t)_device_context, p_x, p_y);
	}
#endif
}

void XeSSContext::set_jitter_scale(float p_x, float p_y) {
#if defined(WINDOWS_ENABLED)
	if (_device_context && fx.SetJitterScale) {
		fx.SetJitterScale((xess_context_handle_t)_device_context, p_x, p_y);
	}
#endif
}

void XeSSContext::set_exposure_multiplier(float p_scale) {
#if defined(WINDOWS_ENABLED)
	if (_device_context && fx.SetExposureMultiplier) {
		fx.SetExposureMultiplier((xess_context_handle_t)_device_context, p_scale);
	}
#endif
}

bool XeSSContext::execute(void *p_command_buffer, const ExecuteParams &p_params) {
#if defined(WINDOWS_ENABLED)
	if (!_device_context || !fx.Execute) {
		return false;
	}
	xess_vk_execute_params_t params = {};
	fill_image(params.colorTexture, p_params.color, false);
	fill_image(params.velocityTexture, p_params.velocity, false);
	fill_image(params.depthTexture, p_params.depth, true);
	fill_image(params.exposureScaleTexture, p_params.exposure, false);
	fill_image(params.responsivePixelMaskTexture, p_params.responsive, false);
	fill_image(params.outputTexture, p_params.output, false);
	params.jitterOffsetX = p_params.jitter_x;
	params.jitterOffsetY = p_params.jitter_y;
	params.exposureScale = p_params.exposure_scale;
	params.resetHistory = p_params.reset ? 1 : 0;
	params.inputWidth = p_params.input_width;
	params.inputHeight = p_params.input_height;
	xess_result_t result = fx.Execute((xess_context_handle_t)_device_context, (VkCommandBuffer)p_command_buffer, &params);
	if (result != XESS_RESULT_SUCCESS) {
		last_error = result_to_string(result);
		return false;
	}
	return true;
#else
	return false;
#endif
}

String XeSSContext::get_last_error() const {
	return last_error;
}

#endif // XESS_ENABLED
