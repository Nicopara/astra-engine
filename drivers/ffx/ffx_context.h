/**************************************************************************/
/*  ffx_context.h                                                         */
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

#pragma once

#include "core/string/ustring.h"
#include "core/templates/vector.h"

#ifdef FSR3_ENABLED

#include "thirdparty/ffx/api/include/ffx_api.h"

// Runtime loader for AMD's FidelityFX SDK Vulkan runtime
// (amd_fidelityfx_loader_vk.dll, amd_fidelityfx_upscaler_vk.dll), installed
// next to the editor by the FSR installer. Nothing links against the SDK.
class FFXContext {
public:
	struct Resource {
		uint64_t image = 0;
		uint64_t format = 0;
		uint64_t usage = 0;
		uint32_t width = 0;
		uint32_t height = 0;
		uint32_t mip_count = 1;
		uint32_t layer_count = 1;
		bool depth = false;
	};

	struct UpscaleParams {
		Resource color;
		Resource depth;
		Resource velocity;
		Resource exposure;
		Resource reactive;
		Resource output;
		uint32_t render_width = 0;
		uint32_t render_height = 0;
		uint32_t upscale_width = 0;
		uint32_t upscale_height = 0;
		float jitter_x = 0.0f;
		float jitter_y = 0.0f;
		float sharpness = 0.0f;
		bool enable_sharpening = false;
		float frame_time_ms = 0.0f;
		float camera_near = 0.0f;
		float camera_far = 0.0f;
		float camera_fov_vertical = 0.0f;
		bool reset = false;
	};

	struct VersionInfo {
		uint64_t id = 0;
		String name;
	};

	static FFXContext &get();

	void load();
	bool is_loaded() const;

	// Enumerates the upscaler implementations the runtime can provide (FSR 4.1.2,
	// FSR 3.1, FSR 2.x, plus driver-provided versions). Empty on failure.
	Vector<VersionInfo> query_upscaler_versions(void *p_instance, void *p_physical_device, void *p_device, void *p_get_device_proc_addr);

	// p_version_id = 0 keeps automatic selection (newest supported implementation,
	// FSR 4 when the GPU supports it, otherwise FSR 3.1).
	bool create_upscaler_context(void *p_instance, void *p_physical_device, void *p_device, void *p_get_device_proc_addr, uint32_t p_max_render_width, uint32_t p_max_render_height, uint32_t p_max_upscale_width, uint32_t p_max_upscale_height, bool p_hdr, bool p_inverted_depth, bool p_infinite_depth, uint64_t p_version_id = 0);
	void destroy_context();
	bool has_context() const;

	bool dispatch_upscale(void *p_command_buffer, const UpscaleParams &p_params);
	String get_last_error() const;

	// Which implementation the runtime actually picked for the live context
	// (for example "FSR 4.1.2" or "FSR 3.1 *"). Empty before a context exists.
	uint64_t get_provider_version_id() const;
	String get_provider_version_name() const;

	PfnFfxCreateContext CreateContext = nullptr;
	PfnFfxDestroyContext DestroyContext = nullptr;
	PfnFfxConfigure Configure = nullptr;
	PfnFfxQuery Query = nullptr;
	PfnFfxDispatch Dispatch = nullptr;

private:
	FFXContext() = default;
	~FFXContext();

	void *_module = nullptr;
	ffxContext context = nullptr;
	String last_error;
	uint64_t provider_version_id = 0;
	String provider_version_name;
};

#endif // FSR3_ENABLED
