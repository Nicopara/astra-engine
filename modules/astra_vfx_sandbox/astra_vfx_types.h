#pragma once

#include "sdk/astra_vfx_sdk.h"

#include "core/math/transform_3d.h"
#include "core/math/vector4.h"

#include <cstdint>

enum AstraVfxBlendMode : int32_t {
	ASTRA_VFX_BLEND_ADDITIVE = 0,
	ASTRA_VFX_BLEND_ALPHA_PREMUL = 1,
	ASTRA_VFX_BLEND_ALPHA_STRAIGHT = 2,
};

enum AstraVfxFallbackMode : int32_t {
	ASTRA_VFX_FALLBACK_LIVE_RD = 0,
	ASTRA_VFX_FALLBACK_BAKED_FLIPBOOK = 1,
	ASTRA_VFX_FALLBACK_AUTO_TIER = 2,
};

struct AstraVfxTelemetryData {
	uint32_t active_instances = 0;
	uint32_t compiled_bundles = 0;
	uint32_t fallback_instances = 0;
	uint32_t reload_count = 0;
	uint32_t bake_count = 0;
	uint32_t last_error_code = 0;
	uint32_t gpu_dispatch_count = 0;
	double render_cpu_us = 0.0;
	double last_bake_ms = 0.0;
	double last_compile_ms = 0.0;
	uint64_t vram_bytes = 0;
};
