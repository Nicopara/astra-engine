#pragma once

#include <cstdint>

#ifdef _WIN32
#define ASTRA_VFX_SANDBOX_API __declspec(dllexport)
#else
#define ASTRA_VFX_SANDBOX_API __attribute__((visibility("default")))
#endif

extern "C" {

struct AstraVfxSandboxTelemetryPod {
	uint32_t active_instances;
	uint32_t compiled_bundles;
	uint32_t fallback_instances;
	uint32_t reload_count;
	uint32_t bake_count;
	uint32_t last_error_code;
	uint32_t gpu_dispatch_count;
	uint32_t reserved;
	double render_cpu_us;
	double last_bake_ms;
	double last_compile_ms;
	uint64_t vram_bytes;
};

struct AstraVfxSandboxBakeConfigPod {
	uint32_t width;
	uint32_t height;
	uint32_t frame_count;
	uint32_t cols;
	uint32_t rows;
	uint32_t format_enum; // 0 = PNG, 1 = EXR, 2 = WEBP
	float fps;
	float duration_sec;
	float cam_distance;
	float cam_pitch_deg;
	uint32_t seed;
	uint32_t flags;
};

ASTRA_VFX_SANDBOX_API uint32_t astra_vfx_sandbox_abi_version();
ASTRA_VFX_SANDBOX_API int32_t astra_vfx_sandbox_get_telemetry(AstraVfxSandboxTelemetryPod *p_out);
ASTRA_VFX_SANDBOX_API int32_t astra_vfx_sandbox_reload_bundle(const char *p_res_path);
ASTRA_VFX_SANDBOX_API int32_t astra_vfx_sandbox_bake_flipbook(const char *p_bundle_path, const char *p_out_path, const AstraVfxSandboxBakeConfigPod *p_cfg);
ASTRA_VFX_SANDBOX_API int32_t astra_vfx_sandbox_run_cpp_sandbox(const char *p_source_dir, const char *p_out_dir, const AstraVfxSandboxBakeConfigPod *p_cfg, char *p_log_buf, uint32_t p_log_cap);
}
