#include "astra_vfx_baker.h"

#include "astra_vfx_rd_runner.h"
#include "astra_vfx_sandbox_server.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/math/math_funcs.h"
#include "core/math/projection.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "servers/rendering/rendering_device.h"

#include <algorithm>
#include <cmath>
#include <cstring>

static String _globalize_safe(const String &p_path) {
	if (p_path.is_empty()) {
		return p_path;
	}
	if (ProjectSettings::get_singleton() && (p_path.begins_with("res://") || p_path.begins_with("user://"))) {
		return ProjectSettings::get_singleton()->globalize_path(p_path);
	}
	return p_path;
}

static uint8_t _aces_u8(float x) {
	if (x <= 0.0f) {
		return 0u;
	}
	const float mapped = CLAMP((x * (2.51f * x + 0.03f)) / (x * (2.43f * x + 0.59f) + 0.14f), 0.0f, 1.0f);
	const float srgb = Math::pow(mapped, 1.0f / 2.2f);
	return uint8_t(CLAMP(int(srgb * 255.0f + 0.5f), 0, 255));
}

static String _build_flipbook_gdshader(int p_cols, int p_rows, float p_fps, int p_blend_mode) {
	String blend = "blend_add";
	if (p_blend_mode == ASTRA_VFX_BLEND_ALPHA_PREMUL) {
		blend = "blend_premul_alpha";
	} else if (p_blend_mode == ASTRA_VFX_BLEND_ALPHA_STRAIGHT) {
		blend = "blend_mix";
	}
	return vformat(
			"shader_type spatial;\n"
			"render_mode unshaded, cull_disabled, depth_draw_never, %s;\n\n"
			"uniform sampler2D flipbook_tex : source_color, filter_linear_mipmap, repeat_disable;\n"
			"uniform int cols = %d;\n"
			"uniform int rows = %d;\n"
			"uniform float fps = %.2f;\n"
			"uniform vec4 tint : source_color = vec4(1.0);\n\n"
			"void vertex() {\n"
			"\tMODELVIEW_MATRIX = VIEW_MATRIX * mat4(INV_VIEW_MATRIX[0], INV_VIEW_MATRIX[1], INV_VIEW_MATRIX[2], MODEL_MATRIX[3]);\n"
			"}\n\n"
			"void fragment() {\n"
			"\tint total = max(1, cols * rows);\n"
			"\tint frame = int(floor(TIME * fps)) %% total;\n"
			"\tint cx = frame %% max(1, cols);\n"
			"\tint cy = frame / max(1, cols);\n"
			"\tvec2 cell_uv = (UV + vec2(float(cx), float(cy))) / vec2(float(max(1, cols)), float(max(1, rows)));\n"
			"\tvec4 texel = texture(flipbook_tex, cell_uv) * tint;\n"
			"\tALBEDO = texel.rgb;\n"
			"\tALPHA = texel.a;\n"
			"}\n",
			blend, p_cols, p_rows, p_fps);
}

Dictionary AstraVfxBaker::bake_bundle_flipbook(const Ref<AstraVfxBundle> &p_bundle, const String &p_output_path, const Dictionary &p_config) {
	Dictionary out;
	out["ok"] = false;

	if (p_bundle.is_null() || !p_bundle->has_valid_shaders()) {
		out["error"] = "Invalid AstraVfxBundle or missing shaders.";
		return out;
	}
	RenderingDevice *main_rd = RenderingDevice::get_singleton();
	if (!main_rd) {
		out["error"] = "RenderingDevice singleton is unavailable.";
		return out;
	}
	RenderingDevice *local_rd = main_rd->create_local_device();
	if (!local_rd) {
		out["error"] = "Failed to create local RenderingDevice for headless bake.";
		return out;
	}

	const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
	const int w = CLAMP(int(p_config.get("width", 256)), 16, 2048);
	const int h = CLAMP(int(p_config.get("height", 256)), 16, 2048);
	const int frame_count = CLAMP(int(p_config.get("frame_count", 16)), 1, 256);
	int cols = MAX(1, int(p_config.get("cols", 4)));
	int rows = MAX(1, int(p_config.get("rows", 4)));
	if (cols * rows < frame_count) {
		cols = int(Math::ceil(Math::sqrt(double(frame_count))));
		rows = (frame_count + cols - 1) / cols;
	}
	const float fps = MAX(1.0f, float(double(p_config.get("fps", 30.0))));
	const String fmt = String(p_config.get("format", "png")).to_lower();
	const float cam_dist = MAX(0.25f, float(double(p_config.get("cam_distance", 3.5))));
	const float cam_pitch_deg = float(double(p_config.get("cam_pitch_deg", 15.0)));
	const uint32_t seed = uint32_t(int64_t(p_config.get("seed", 1)));
	const bool gen_mat = bool(p_config.get("generate_material", true));

	RD::TextureFormat tf;
	tf.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
	tf.width = uint32_t(w);
	tf.height = uint32_t(h);
	tf.usage_bits = RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
	RID color_tex = local_rd->texture_create(tf, RD::TextureView());
	Vector<RID> attachments;
	attachments.push_back(color_tex);
	RID fb = local_rd->framebuffer_create(attachments);

	if (!color_tex.is_valid() || !fb.is_valid()) {
		if (fb.is_valid()) {
			local_rd->free_rid(fb);
		}
		if (color_tex.is_valid()) {
			local_rd->free_rid(color_tex);
		}
		memdelete(local_rd);
		out["error"] = "Failed to create offscreen bake framebuffer.";
		return out;
	}

	const float pitch_rad = Math::deg_to_rad(cam_pitch_deg);
	const Vector3 cam_pos(0.0f, Math::sin(pitch_rad) * cam_dist, Math::cos(pitch_rad) * cam_dist);
	Transform3D cam_xform;
	cam_xform.set_look_at(cam_pos, Vector3(0.0f, 0.0f, 0.0f), Vector3::UP);
	const Projection proj = Projection::create_depth_correction(true) * Projection::create_perspective(50.0, double(w) / double(h), 0.05, 100.0, false);
	const Projection view_proj = proj * Projection(cam_xform.affine_inverse());

	AstraVfxRdRunner runner(local_rd, false);
	LocalVector<AstraVfxInstanceSnapshot> snaps;
	AstraVfxInstanceSnapshot snap;
	snap.instance_id = 1u;
	snap.bundle = p_bundle;
	snap.layers = 1u;
	snap.seed = seed;
	snap.visible = true;
	for (int i = 0; i < 4; ++i) {
		snap.user_params[i] = p_bundle->get_user_param(i);
	}
	snaps.push_back(snap);

	Ref<Image> atlas_hdr = Image::create_empty(w * cols, h * rows, false, Image::FORMAT_RGBAH);
	Ref<Image> atlas_ldr = Image::create_empty(w * cols, h * rows, false, Image::FORMAT_RGBA8);

	const float dt = 1.0f / fps;
	bool bake_ok = true;
	String bake_error;

	for (int f = 0; f < frame_count; ++f) {
		snaps[0].sim_time = (float(f) + 0.5f) * dt;
		snaps[0].delta_time = dt;
		snaps[0].frame_index = uint32_t(f);

		AstraVfxViewContext view;
		view.framebuffer = fb;
		view.viewport_size = Size2i(w, h);
		view.camera_transform = cam_xform;
		view.view_projection = view_proj;
		view.z_near = 0.05f;
		view.z_far = 100.0f;
		view.sim_time_global = snaps[0].sim_time;
		view.time_step = dt;
		view.visible_layers = 0xffffffffu;
		view.run_compute = true;
		view.clear_color = true;

		const uint32_t drawn = runner.step_and_render_view(view, snaps);
		if (drawn == 0u && !runner.get_last_compile_error().is_empty()) {
			bake_ok = false;
			bake_error = runner.get_last_compile_error();
			break;
		}
		local_rd->submit();
		local_rd->sync();

		const Vector<uint8_t> raw_half = local_rd->texture_get_data(color_tex, 0);
		const int64_t expected_bytes = int64_t(w) * int64_t(h) * 8;
		if (raw_half.size() < expected_bytes) {
			bake_ok = false;
			bake_error = "Texture readback size mismatch.";
			break;
		}

		const int cx = (f % cols) * w;
		const int cy = (f / cols) * h;

		if (fmt == "exr") {
			Ref<Image> frame_hdr = Image::create_from_data(w, h, false, Image::FORMAT_RGBAH, raw_half);
			atlas_hdr->blit_rect(frame_hdr, Rect2i(0, 0, w, h), Point2i(cx, cy));
		} else {
			Vector<uint8_t> ldr_bytes;
			ldr_bytes.resize(int64_t(w) * int64_t(h) * 4);
			const uint16_t *src_h = reinterpret_cast<const uint16_t *>(raw_half.ptr());
			uint8_t *dst_u8 = ldr_bytes.ptrw();
			const int64_t px_count = int64_t(w) * int64_t(h);
			for (int64_t i = 0; i < px_count; ++i) {
				const float r = Math::half_to_float(src_h[i * 4 + 0]);
				const float g = Math::half_to_float(src_h[i * 4 + 1]);
				const float b = Math::half_to_float(src_h[i * 4 + 2]);
				const float a = Math::half_to_float(src_h[i * 4 + 3]);
				dst_u8[i * 4 + 0] = _aces_u8(r);
				dst_u8[i * 4 + 1] = _aces_u8(g);
				dst_u8[i * 4 + 2] = _aces_u8(b);
				dst_u8[i * 4 + 3] = uint8_t(CLAMP(int(a * 255.0f + 0.5f), 0, 255));
			}
			Ref<Image> frame_ldr = Image::create_from_data(w, h, false, Image::FORMAT_RGBA8, ldr_bytes);
			atlas_ldr->blit_rect(frame_ldr, Rect2i(0, 0, w, h), Point2i(cx, cy));
		}
	}

	runner.shutdown();
	local_rd->free_rid(fb);
	local_rd->free_rid(color_tex);
	memdelete(local_rd);

	if (!bake_ok) {
		out["error"] = bake_error;
		return out;
	}

	const String abs_out = _globalize_safe(p_output_path);
	DirAccess::make_dir_recursive_absolute(abs_out.get_base_dir());

	Error save_err = OK;
	if (fmt == "exr") {
		save_err = atlas_hdr->save_exr(abs_out, false, true);
	} else if (fmt == "webp") {
		save_err = atlas_ldr->save_webp(abs_out, false, 0.9f);
	} else {
		save_err = atlas_ldr->save_png(abs_out);
	}

	if (save_err != OK) {
		out["error"] = vformat("Failed to save baked atlas '%s' (err %d).", abs_out, int(save_err));
		return out;
	}

	String shader_path;
	if (gen_mat) {
		shader_path = abs_out.get_basename() + "_flipbook.gdshader";
		Ref<FileAccess> sf = FileAccess::open(shader_path, FileAccess::WRITE);
		if (sf.is_valid()) {
			sf->store_string(_build_flipbook_gdshader(cols, rows, fps, p_bundle->get_blend_mode()));
		}
	}

	const double bake_ms = double(Time::get_singleton()->get_ticks_usec() - t0) / 1000.0;
	if (AstraVfxSandboxServer *srv = AstraVfxSandboxServer::get_singleton()) {
		srv->record_bake_stats(bake_ms);
	}

	out["ok"] = true;
	out["atlas_path"] = abs_out;
	out["shader_path"] = shader_path;
	out["bake_ms"] = bake_ms;
	out["frames"] = frame_count;
	out["width"] = w * cols;
	out["height"] = h * rows;
	return out;
}

Dictionary AstraVfxBaker::bake_bundle_spirv_cache(const Ref<AstraVfxBundle> &p_bundle, const String &p_save_path) {
	Dictionary out;
	out["ok"] = false;
	if (p_bundle.is_null()) {
		out["error"] = "Null AstraVfxBundle.";
		return out;
	}
	RenderingDevice *rd = RenderingDevice::get_singleton();
	if (!rd) {
		out["error"] = "RenderingDevice singleton is unavailable.";
		return out;
	}

	PackedByteArray comp;
	PackedByteArray vert;
	PackedByteArray frag;
	String err;
	if (!AstraVfxRdRunner::compile_bundle_spirv(rd, p_bundle, comp, vert, frag, err)) {
		out["error"] = err;
		return out;
	}

	p_bundle->set_compute_spirv(comp);
	p_bundle->set_vertex_spirv(vert);
	p_bundle->set_fragment_spirv(frag);

	if (!p_save_path.is_empty()) {
		const Error serr = p_bundle->save_to_json_file(p_save_path);
		if (serr != OK) {
			out["error"] = vformat("Compiled SPIR-V but failed to save bundle '%s' (err %d).", p_save_path, int(serr));
			return out;
		}
	}

	out["ok"] = true;
	out["compute_bytes"] = comp.size();
	out["vertex_bytes"] = vert.size();
	out["fragment_bytes"] = frag.size();
	return out;
}

Dictionary AstraVfxBaker::compile_and_run_cpp_sandbox(const String &p_source_dir, const String &p_output_dir, const Dictionary &p_config) {
	Dictionary out;
	out["ok"] = false;

#ifndef TOOLS_ENABLED
	out["error"] = "Out-of-process C++ sandbox execution requires TOOLS_ENABLED (editor build).";
	return out;
#else
	OS *os = OS::get_singleton();
	if (!os) {
		out["error"] = "OS singleton is unavailable.";
		return out;
	}

	const String src_dir = _globalize_safe(p_source_dir);
	const String out_dir = _globalize_safe(p_output_dir);
	const String main_cpp = src_dir.path_join("main.cpp");
	if (!FileAccess::exists(main_cpp)) {
		out["error"] = vformat("Missing main.cpp in '%s'.", src_dir);
		return out;
	}

	// Locate SDK header directory.
	String sdk_dir = _globalize_safe(String(p_config.get("sdk_include_dir", "")));
	if (sdk_dir.is_empty() || !FileAccess::exists(sdk_dir.path_join("astra_vfx_sdk.h"))) {
		Vector<String> candidates;
		if (ProjectSettings::get_singleton()) {
			candidates.push_back(ProjectSettings::get_singleton()->globalize_path("res://modules/astra_vfx_sandbox/sdk"));
		}
		const String exe_dir = os->get_executable_path().get_base_dir();
		candidates.push_back(exe_dir.path_join("../modules/astra_vfx_sandbox/sdk"));
		candidates.push_back(exe_dir.path_join("modules/astra_vfx_sandbox/sdk"));
		candidates.push_back(src_dir.path_join("../.."));
		candidates.push_back(src_dir.path_join("../../.."));
		for (int i = 0; i < candidates.size(); ++i) {
			if (FileAccess::exists(candidates[i].path_join("astra_vfx_sdk.h"))) {
				sdk_dir = candidates[i];
				break;
			}
		}
	}
	if (sdk_dir.is_empty() || !FileAccess::exists(sdk_dir.path_join("astra_vfx_sdk.h"))) {
		out["error"] = "Could not locate astra_vfx_sdk.h.";
		return out;
	}

	DirAccess::make_dir_recursive_absolute(out_dir);

	String compiler;
	bool is_msvc = false;
#ifdef _WIN32
	const char *compilers[] = { "clang-cl", "cl", "g++", "clang++" };
#else
	const char *compilers[] = { "clang++", "g++", "c++" };
#endif
	for (const char *c : compilers) {
		List<String> probe_args;
#ifdef _WIN32
		probe_args.push_back(std::strcmp(c, "cl") == 0 ? String("/?") : String("--version"));
#else
		probe_args.push_back("--version");
#endif
		int probe_exit = -1;
		String probe_pipe;
		if (os->execute(c, probe_args, &probe_pipe, &probe_exit, true) == OK && probe_exit == 0) {
			compiler = c;
			is_msvc = (std::strcmp(c, "cl") == 0 || std::strcmp(c, "clang-cl") == 0);
			break;
		}
	}

	if (compiler.is_empty()) {
		out["error"] = "No host C++20 compiler found (probed clang++, g++, c++).";
		return out;
	}

#ifdef _WIN32
	const String bin_path = out_dir.path_join("sandbox_bin.exe");
#else
	const String bin_path = out_dir.path_join("sandbox_bin");
#endif

	const uint64_t tc0 = Time::get_singleton()->get_ticks_usec();
	List<String> compile_args;
	if (is_msvc) {
		compile_args.push_back("/std:c++20");
		compile_args.push_back("/O2");
		compile_args.push_back("/EHsc-");
		compile_args.push_back("/I" + sdk_dir);
		compile_args.push_back("/Fe:" + bin_path);
		compile_args.push_back(main_cpp);
	} else {
		compile_args.push_back("-std=c++20");
		compile_args.push_back("-O2");
		compile_args.push_back("-fno-exceptions");
		compile_args.push_back("-Wall");
		compile_args.push_back("-Wextra");
		compile_args.push_back("-I" + sdk_dir);
		compile_args.push_back(main_cpp);
		compile_args.push_back("-o");
		compile_args.push_back(bin_path);
	}

	String compile_log;
	int compile_exit = -1;
	const Error comp_exec = os->execute(compiler, compile_args, &compile_log, &compile_exit, true);
	const double compile_ms = double(Time::get_singleton()->get_ticks_usec() - tc0) / 1000.0;

	if (comp_exec != OK || compile_exit != 0) {
		if (AstraVfxSandboxServer *srv = AstraVfxSandboxServer::get_singleton()) {
			srv->record_compile_stats(compile_ms, 10u, compile_log);
		}
		out["compile_ms"] = compile_ms;
		out["exit_code"] = compile_exit;
		out["diagnostics"] = compile_log;
		out["error"] = vformat("C++ sandbox compile failed (exit %d).", compile_exit);
		return out;
	}

	const int frames = CLAMP(int(p_config.get("frame_count", 16)), 1, 256);
	const int width = CLAMP(int(p_config.get("width", 256)), 16, 2048);
	const int height = CLAMP(int(p_config.get("height", 256)), 16, 2048);
	const int cols = MAX(1, int(p_config.get("cols", 4)));
	const int rows = MAX(1, int(p_config.get("rows", 4)));
	const float fps = MAX(1.0f, float(double(p_config.get("fps", 30.0))));
	const uint32_t seed = uint32_t(int64_t(p_config.get("seed", 1)));

	const uint64_t tr0 = Time::get_singleton()->get_ticks_usec();
	List<String> run_args;
	run_args.push_back("--frames");
	run_args.push_back(itos(frames));
	run_args.push_back("--width");
	run_args.push_back(itos(width));
	run_args.push_back("--height");
	run_args.push_back(itos(height));
	run_args.push_back("--cols");
	run_args.push_back(itos(cols));
	run_args.push_back("--rows");
	run_args.push_back(itos(rows));
	run_args.push_back("--fps");
	run_args.push_back(rtos(fps));
	run_args.push_back("--seed");
	run_args.push_back(itos(int64_t(seed)));
	run_args.push_back("--out");
	run_args.push_back(out_dir);

	String run_log;
	int run_exit = -1;
	const Error run_exec = os->execute(bin_path, run_args, &run_log, &run_exit, true);
	const double run_ms = double(Time::get_singleton()->get_ticks_usec() - tr0) / 1000.0;

	if (AstraVfxSandboxServer *srv = AstraVfxSandboxServer::get_singleton()) {
		srv->record_compile_stats(compile_ms, run_exec == OK && run_exit == 0 ? 0u : 11u, run_exec == OK && run_exit == 0 ? String() : run_log);
	}

	PackedStringArray frame_paths;
	const PackedStringArray files = DirAccess::get_files_at(out_dir);
	for (int i = 0; i < files.size(); ++i) {
		if (files[i].begins_with("frame_") && files[i].ends_with(".ppm")) {
			frame_paths.push_back(out_dir.path_join(files[i]));
		}
	}

	out["ok"] = (run_exec == OK && run_exit == 0);
	out["compiler"] = compiler;
	out["binary_path"] = bin_path;
	out["compile_ms"] = compile_ms;
	out["run_ms"] = run_ms;
	out["exit_code"] = run_exit;
	out["diagnostics"] = compile_log + run_log;
	out["atlas_path"] = out_dir.path_join("atlas.ppm");
	out["manifest_path"] = out_dir.path_join("manifest.json");
	out["frame_paths"] = frame_paths;
	if (!bool(out["ok"])) {
		out["error"] = vformat("C++ sandbox execution failed (exit %d).", run_exit);
	}
	return out;
#endif
}

void AstraVfxBaker::_bind_methods() {
	ClassDB::bind_static_method("AstraVfxBaker", D_METHOD("bake_bundle_flipbook", "bundle", "output_path", "config"), &AstraVfxBaker::bake_bundle_flipbook, DEFVAL(Dictionary()));
	ClassDB::bind_static_method("AstraVfxBaker", D_METHOD("bake_bundle_spirv_cache", "bundle", "save_path"), &AstraVfxBaker::bake_bundle_spirv_cache, DEFVAL(String()));
	ClassDB::bind_static_method("AstraVfxBaker", D_METHOD("compile_and_run_cpp_sandbox", "source_dir", "output_dir", "config"), &AstraVfxBaker::compile_and_run_cpp_sandbox, DEFVAL(Dictionary()));
}
