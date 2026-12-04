/**************************************************************************/
/*  xess_context.h                                                        */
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

#ifdef XESS_ENABLED

// Runtime loader for Intel's XeSS SDK (libxess.dll), installed next to the
// editor by the XeSS installer. Nothing here links against the SDK: Vulkan
// handles are passed as void* so this header stays free of Vulkan types.
class XeSSContext {
public:
	struct ImageInfo {
		uint64_t image = 0;
		uint64_t view = 0;
		uint32_t format = 0;
		uint32_t width = 0;
		uint32_t height = 0;
		uint32_t mip = 0;
		uint32_t layer = 0;
	};

	struct ExecuteParams {
		ImageInfo color;
		ImageInfo velocity;
		ImageInfo depth;
		ImageInfo exposure;
		ImageInfo responsive;
		ImageInfo output;
		float jitter_x = 0.0f;
		float jitter_y = 0.0f;
		float exposure_scale = 1.0f;
		bool reset = false;
		uint32_t input_width = 0;
		uint32_t input_height = 0;
	};

	static XeSSContext &get();

	void load();
	bool is_loaded() const;

	// Vulkan device creation. Must be called before vkCreateDevice.
	bool get_instance_extensions(Vector<const char *> &r_extensions, uint32_t &r_min_api_version);
	bool get_device_extensions(void *p_instance, void *p_physical_device, Vector<const char *> &r_extensions);
	bool apply_device_features(void *p_instance, void *p_physical_device, void **p_feature_chain);
	// False when the device was created without XeSS's required features
	// (unsupported GPU or a driver that rejected them). The DLL can then still
	// be loaded, but XeSS must not be offered as a 3D scaling mode.
	bool is_device_supported() const;
	void set_device_supported(bool p_supported);

	// Context lifecycle (one per device, not per viewport).
	bool create_context(void *p_instance, void *p_physical_device, void *p_device);
	void destroy_context();
	bool has_context() const;

	// Per-viewport context.
	bool create_viewport_context(void *p_pipeline_cache, uint32_t p_output_width, uint32_t p_output_height, int p_quality, uint32_t p_init_flags);
	void destroy_viewport_context();
	bool has_viewport_context() const;
	bool get_optimal_input_resolution(uint32_t p_output_width, uint32_t p_output_height, int p_quality, uint32_t &r_width, uint32_t &r_height);
	void set_velocity_scale(float p_x, float p_y);
	void set_jitter_scale(float p_x, float p_y);
	void set_exposure_multiplier(float p_scale);
	bool execute(void *p_command_buffer, const ExecuteParams &p_params);
	String get_last_error() const;

private:
	XeSSContext() = default;
	~XeSSContext();

	void *_module = nullptr;
	void *_device_context = nullptr;
	void *_viewport_context = nullptr;
	bool device_supported = true;
	String last_error;
};

#endif // XESS_ENABLED
