#include "astra_vfx_sandbox_abi.h"

#include "astra_vfx_baker.h"
#include "astra_vfx_bundle.h"
#include "astra_vfx_sandbox_server.h"

#include "core/io/resource_loader.h"

#include <cstdio>
#include <cstring>

static Dictionary _cfg_pod_to_dict(const AstraVfxSandboxBakeConfigPod *p_cfg) {
	Dictionary d;
	if (!p_cfg) {
		return d;
	}
	if (p_cfg->width > 0u) {
		d["width"] = p_cfg->width;
	}
	if (p_cfg->height > 0u) {
		d["height"] = p_cfg->height;
	}
	if (p_cfg->frame_count > 0u) {
		d["frame_count"] = p_cfg->frame_count;
	}
	if (p_cfg->cols > 0u) {
		d["cols"] = p_cfg->cols;
	}
	if (p_cfg->rows > 0u) {
		d["rows"] = p_cfg->rows;
	}
	if (p_cfg->format_enum == 1u) {
		d["format"] = "exr";
	} else if (p_cfg->format_enum == 2u) {
		d["format"] = "webp";
	} else {
		d["format"] = "png";
	}
	if (p_cfg->fps > 0.0f) {
		d["fps"] = p_cfg->fps;
	}
	if (p_cfg->cam_distance > 0.0f) {
		d["cam_distance"] = p_cfg->cam_distance;
	}
	d["cam_pitch_deg"] = p_cfg->cam_pitch_deg;
	if (p_cfg->seed > 0u) {
		d["seed"] = p_cfg->seed;
	}
	return d;
}

extern "C" {

ASTRA_VFX_SANDBOX_API uint32_t astra_vfx_sandbox_abi_version() {
	return 1u;
}

ASTRA_VFX_SANDBOX_API int32_t astra_vfx_sandbox_get_telemetry(AstraVfxSandboxTelemetryPod *p_out) {
	AstraVfxSandboxServer *srv = AstraVfxSandboxServer::get_singleton();
	if (!srv || !p_out) {
		return 0;
	}
	const AstraVfxTelemetryData t = srv->get_telemetry_pod();
	std::memset(p_out, 0, sizeof(*p_out));
	p_out->active_instances = t.active_instances;
	p_out->compiled_bundles = t.compiled_bundles;
	p_out->fallback_instances = t.fallback_instances;
	p_out->reload_count = t.reload_count;
	p_out->bake_count = t.bake_count;
	p_out->last_error_code = t.last_error_code;
	p_out->gpu_dispatch_count = t.gpu_dispatch_count;
	p_out->render_cpu_us = t.render_cpu_us;
	p_out->last_bake_ms = t.last_bake_ms;
	p_out->last_compile_ms = t.last_compile_ms;
	p_out->vram_bytes = t.vram_bytes;
	return 1;
}

ASTRA_VFX_SANDBOX_API int32_t astra_vfx_sandbox_reload_bundle(const char *p_res_path) {
	AstraVfxSandboxServer *srv = AstraVfxSandboxServer::get_singleton();
	if (!srv || !p_res_path || p_res_path[0] == '\0') {
		return 0;
	}
	return srv->reload_bundle(String::utf8(p_res_path)) == OK ? 1 : 0;
}

ASTRA_VFX_SANDBOX_API int32_t astra_vfx_sandbox_bake_flipbook(const char *p_bundle_path, const char *p_out_path, const AstraVfxSandboxBakeConfigPod *p_cfg) {
	if (!p_bundle_path || !p_out_path || p_bundle_path[0] == '\0' || p_out_path[0] == '\0') {
		return 0;
	}
	const String bundle_path = String::utf8(p_bundle_path);
	Ref<AstraVfxBundle> bundle = ResourceLoader::load(bundle_path, "AstraVfxBundle");
	if (bundle.is_null()) {
		bundle.instantiate();
		if (bundle->load_from_json_file(bundle_path) != OK) {
			return 0;
		}
	}
	if (p_cfg && (p_cfg->flags & 1u) != 0u) {
		const Dictionary sres = AstraVfxBaker::bake_bundle_spirv_cache(bundle, String::utf8(p_out_path));
		return bool(sres.get("ok", false)) ? 1 : 0;
	}
	const Dictionary res = AstraVfxBaker::bake_bundle_flipbook(bundle, String::utf8(p_out_path), _cfg_pod_to_dict(p_cfg));
	return bool(res.get("ok", false)) ? 1 : 0;
}

ASTRA_VFX_SANDBOX_API int32_t astra_vfx_sandbox_run_cpp_sandbox(const char *p_source_dir, const char *p_out_dir, const AstraVfxSandboxBakeConfigPod *p_cfg, char *p_log_buf, uint32_t p_log_cap) {
	if (!p_source_dir || !p_out_dir || p_source_dir[0] == '\0' || p_out_dir[0] == '\0') {
		return 0;
	}
	const Dictionary res = AstraVfxBaker::compile_and_run_cpp_sandbox(String::utf8(p_source_dir), String::utf8(p_out_dir), _cfg_pod_to_dict(p_cfg));
	if (p_log_buf && p_log_cap > 0u) {
		String msg = String(res.get("diagnostics", ""));
		if (msg.is_empty() && res.has("error")) {
			msg = String(res["error"]);
		}
		const CharString utf8 = msg.utf8();
		std::snprintf(p_log_buf, size_t(p_log_cap), "%s", utf8.get_data() ? utf8.get_data() : "");
	}
	return bool(res.get("ok", false)) ? 1 : 0;
}
}
