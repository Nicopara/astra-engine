/**************************************************************************/
/*  ffx_context.cpp                                                       */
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

#include "ffx_context.h"

#ifdef FSR3_ENABLED

#if defined(WINDOWS_ENABLED)

#include "thirdparty/ffx/api/include/vk/ffx_api_vk.h"
#include "thirdparty/ffx/upscalers/include/ffx_upscale.h"

#include <windows.h>

namespace {

const char *return_code_to_string(ffxReturnCode_t p_code) {
	switch (p_code) {
		case FFX_API_RETURN_OK:
			return "FFX_API_RETURN_OK";
		case FFX_API_RETURN_ERROR:
			return "FFX_API_RETURN_ERROR";
		case FFX_API_RETURN_ERROR_UNKNOWN_DESCTYPE:
			return "FFX_API_RETURN_ERROR_UNKNOWN_DESCTYPE";
		case FFX_API_RETURN_ERROR_RUNTIME_ERROR:
			return "FFX_API_RETURN_ERROR_RUNTIME_ERROR";
		case FFX_API_RETURN_ERROR_MEMORY:
			return "FFX_API_RETURN_ERROR_MEMORY";
		case FFX_API_RETURN_ERROR_PARAMETER:
			return "FFX_API_RETURN_ERROR_PARAMETER";
		case FFX_API_RETURN_PROVIDER_NO_SUPPORT_NEW_DESCTYPE:
			return "FFX_API_RETURN_PROVIDER_NO_SUPPORT_NEW_DESCTYPE";
		default:
			return "FFX_API_RETURN_ERROR (unknown)";
	}
}

FfxApiResource make_resource(const FFXContext::Resource &p_resource, uint32_t p_state) {
	if (p_resource.image == 0) {
		return ffxApiGetResourceVK(nullptr, FfxApiResourceDescription(), p_state);
	}
	FfxApiResourceDescription desc = {};
	desc.type = FFX_API_RESOURCE_TYPE_TEXTURE2D;
	desc.format = ffxApiGetSurfaceFormatVK((VkFormat)p_resource.format);
	desc.width = p_resource.width;
	desc.height = p_resource.height;
	desc.depth = p_resource.layer_count;
	desc.mipCount = p_resource.mip_count;
	desc.flags = FFX_API_RESOURCE_FLAGS_NONE;
	desc.usage = FFX_API_RESOURCE_USAGE_READ_ONLY;
	if (p_resource.depth) {
		desc.usage |= FFX_API_RESOURCE_USAGE_DEPTHTARGET;
	}
	if ((p_resource.usage & VK_IMAGE_USAGE_STORAGE_BIT) != 0) {
		desc.usage |= FFX_API_RESOURCE_USAGE_UAV;
	}
	return ffxApiGetResourceVK((void *)p_resource.image, desc, p_state);
}

void *get_device_proc_addr(void *p_instance) {
	HMODULE vulkan = LoadLibraryA("vulkan-1.dll");
	if (!vulkan) {
		return nullptr;
	}
	typedef PFN_vkVoidFunction (*PFN_vkGetInstanceProcAddrLocal)(VkInstance, const char *);
	PFN_vkGetInstanceProcAddrLocal gipa = (PFN_vkGetInstanceProcAddrLocal)(void *)GetProcAddress(vulkan, "vkGetInstanceProcAddr");
	if (!gipa) {
		return nullptr;
	}
	return (void *)gipa((VkInstance)p_instance, "vkGetDeviceProcAddr");
}

} // namespace

FFXContext &FFXContext::get() {
	static FFXContext context;
	return context;
}

FFXContext::~FFXContext() {
	destroy_context();
	if (_module) {
		FreeLibrary((HMODULE)_module);
		_module = nullptr;
	}
}

void FFXContext::load() {
	if (_module) {
		return;
	}
	_module = LoadLibraryA("amd_fidelityfx_loader_vk.dll");
	if (!_module) {
		last_error = "amd_fidelityfx_loader_vk.dll was not found next to the editor (use the FSR installer).";
		return;
	}
	CreateContext = (PfnFfxCreateContext)(void *)GetProcAddress((HMODULE)_module, "ffxCreateContext");
	DestroyContext = (PfnFfxDestroyContext)(void *)GetProcAddress((HMODULE)_module, "ffxDestroyContext");
	Configure = (PfnFfxConfigure)(void *)GetProcAddress((HMODULE)_module, "ffxConfigure");
	Query = (PfnFfxQuery)(void *)GetProcAddress((HMODULE)_module, "ffxQuery");
	Dispatch = (PfnFfxDispatch)(void *)GetProcAddress((HMODULE)_module, "ffxDispatch");
}

bool FFXContext::is_loaded() const {
	return _module != nullptr && CreateContext != nullptr && Dispatch != nullptr;
}

Vector<FFXContext::VersionInfo> FFXContext::query_upscaler_versions(void *p_instance, void *p_physical_device, void *p_device, void *p_get_device_proc_addr) {
	Vector<VersionInfo> versions;
	if (!is_loaded() || !Query) {
		return versions;
	}
	ffxCreateBackendVKDesc backend = {};
	backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
	backend.header.pNext = nullptr;
	backend.deviceContext.vkDevice = (VkDevice)p_device;
	backend.deviceContext.vkPhysicalDevice = (VkPhysicalDevice)p_physical_device;
	backend.deviceContext.vkDeviceProcAddr = (PFN_vkGetDeviceProcAddr)(p_get_device_proc_addr ? p_get_device_proc_addr : get_device_proc_addr(p_instance));

	uint64_t count = 0;
	ffxQueryDescGetVersions query = {};
	query.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;
	query.header.pNext = nullptr;
	query.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
	query.device = &backend.deviceContext;
	query.outputCount = &count;
	query.versionIds = nullptr;
	query.versionNames = nullptr;

	ffxReturnCode_t result = Query(nullptr, &query.header);
	if (result != FFX_API_RETURN_OK || count == 0) {
		if (result != FFX_API_RETURN_OK) {
			last_error = return_code_to_string(result);
		}
		return versions;
	}

	Vector<uint64_t> ids;
	ids.resize(count);
	Vector<const char *> names;
	names.resize(count);
	for (uint32_t i = 0; i < count; i++) {
		names.write[i] = nullptr;
	}
	query.versionIds = ids.ptrw();
	query.versionNames = names.ptrw();
	result = Query(nullptr, &query.header);
	if (result != FFX_API_RETURN_OK) {
		last_error = return_code_to_string(result);
		return versions;
	}
	for (uint64_t i = 0; i < count; i++) {
		VersionInfo info;
		info.id = ids[i];
		info.name = names[i] ? String::utf8(names[i]) : String();
		versions.push_back(info);
	}
	return versions;
}

bool FFXContext::create_upscaler_context(void *p_instance, void *p_physical_device, void *p_device, void *p_get_device_proc_addr, uint32_t p_max_render_width, uint32_t p_max_render_height, uint32_t p_max_upscale_width, uint32_t p_max_upscale_height, bool p_hdr, bool p_inverted_depth, bool p_infinite_depth, uint64_t p_version_id) {
	if (!is_loaded()) {
		return false;
	}
	if (context) {
		return true;
	}
	ffxCreateBackendVKDesc backend = {};
	backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
	backend.header.pNext = nullptr;
	backend.deviceContext.vkDevice = (VkDevice)p_device;
	backend.deviceContext.vkPhysicalDevice = (VkPhysicalDevice)p_physical_device;
	backend.deviceContext.vkDeviceProcAddr = (PFN_vkGetDeviceProcAddr)(p_get_device_proc_addr ? p_get_device_proc_addr : get_device_proc_addr(p_instance));

	// Pins one implementation (FSR 4.1.2, FSR 3.1, a driver-provided one...).
	// The id comes from query_upscaler_versions(); 0 keeps automatic selection.
	ffxOverrideVersion override_version = {};
	override_version.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION;
	override_version.header.pNext = &backend.header;
	override_version.versionId = p_version_id;

	ffxCreateContextDescUpscale desc = {};
	desc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
	desc.header.pNext = p_version_id != 0 ? &override_version.header : &backend.header;
	desc.flags = 0;
	if (p_inverted_depth) {
		desc.flags |= FFX_UPSCALE_ENABLE_DEPTH_INVERTED;
	}
	if (p_infinite_depth) {
		desc.flags |= FFX_UPSCALE_ENABLE_DEPTH_INFINITE;
	}
	if (p_hdr) {
		desc.flags |= FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE;
	}
	desc.maxRenderSize.width = p_max_render_width;
	desc.maxRenderSize.height = p_max_render_height;
	desc.maxUpscaleSize.width = p_max_upscale_width;
	desc.maxUpscaleSize.height = p_max_upscale_height;
	desc.fpMessage = nullptr;

	ffxReturnCode_t result = CreateContext(&context, &desc.header, nullptr);
	if (result != FFX_API_RETURN_OK) {
		context = nullptr;
		last_error = return_code_to_string(result);
		return false;
	}
	return true;
}

void FFXContext::destroy_context() {
	if (context && DestroyContext) {
		DestroyContext(&context, nullptr);
	}
	context = nullptr;
}

bool FFXContext::has_context() const {
	return context != nullptr;
}

bool FFXContext::dispatch_upscale(void *p_command_buffer, const UpscaleParams &p_params) {
	if (!context || !Dispatch) {
		return false;
	}
	ffxDispatchDescUpscale desc = {};
	desc.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
	desc.header.pNext = nullptr;
	desc.commandList = p_command_buffer;
	desc.color = make_resource(p_params.color, FFX_API_RESOURCE_STATE_COMPUTE_READ);
	desc.depth = make_resource(p_params.depth, FFX_API_RESOURCE_STATE_COMPUTE_READ);
	desc.motionVectors = make_resource(p_params.velocity, FFX_API_RESOURCE_STATE_COMPUTE_READ);
	desc.exposure = make_resource(p_params.exposure, FFX_API_RESOURCE_STATE_COMPUTE_READ);
	desc.reactive = make_resource(p_params.reactive, FFX_API_RESOURCE_STATE_COMPUTE_READ);
	desc.transparencyAndComposition = ffxApiGetResourceVK(nullptr, FfxApiResourceDescription(), FFX_API_RESOURCE_STATE_COMPUTE_READ);
	desc.output = make_resource(p_params.output, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
	desc.jitterOffset.x = p_params.jitter_x;
	desc.jitterOffset.y = p_params.jitter_y;
	desc.motionVectorScale.x = (float)p_params.render_width;
	desc.motionVectorScale.y = (float)p_params.render_height;
	desc.renderSize.width = p_params.render_width;
	desc.renderSize.height = p_params.render_height;
	desc.upscaleSize.width = p_params.upscale_width;
	desc.upscaleSize.height = p_params.upscale_height;
	desc.enableSharpening = p_params.enable_sharpening;
	desc.sharpness = p_params.sharpness;
	desc.frameTimeDelta = p_params.frame_time_ms;
	desc.preExposure = 1.0f;
	desc.reset = p_params.reset;
	desc.cameraNear = p_params.camera_near;
	desc.cameraFar = p_params.camera_far;
	desc.cameraFovAngleVertical = p_params.camera_fov_vertical;
	desc.viewSpaceToMetersFactor = 1.0f;
	desc.flags = 0;

	ffxReturnCode_t result = Dispatch(&context, &desc.header);
	if (result != FFX_API_RETURN_OK) {
		last_error = return_code_to_string(result);
		return false;
	}
	return true;
}

String FFXContext::get_last_error() const {
	return last_error;
}

#endif // WINDOWS_ENABLED

#endif // FSR3_ENABLED
