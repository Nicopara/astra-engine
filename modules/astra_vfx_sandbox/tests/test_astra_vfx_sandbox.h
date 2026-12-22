#pragma once

#include "tests/test_macros.h"
#include "tests/test_utils.h"

#include "../astra_vfx_baker.h"
#include "../astra_vfx_bundle.h"
#include "../astra_vfx_sandbox_abi.h"
#include "../astra_vfx_sandbox_server.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"

#include <cstring>

namespace TestAstraVfxSandbox {

TEST_CASE("[AstraVfxSandbox] ABI Layout, Bundle Round-Trip, Server Snapshots & Headless SDK") {
	CHECK(astra_vfx_sandbox_abi_version() == 1u);
	CHECK(sizeof(AstraVfxParticlePod) == 64u);
	CHECK(sizeof(AstraVfxFrameUniformsPod) == 320u);
	CHECK(sizeof(AstraVfxSandboxTelemetryPod) == 64u);
	CHECK(sizeof(AstraVfxSandboxBakeConfigPod) == 48u);

	// 1. Bundle JSON save/load round-trip & hash/revision bump.
	Ref<AstraVfxBundle> bundle;
	bundle.instantiate();
	bundle->set_effect_name("test_plasma_arc");
	bundle->set_max_particles(256);
	bundle->set_workgroup_size(64);
	bundle->set_vertices_per_instance(6);
	bundle->set_blend_mode(ASTRA_VFX_BLEND_ALPHA_PREMUL);
	bundle->set_soft_depth_fade(0.45f);
	bundle->set_compute_glsl("#version 450\nvoid main() {}\n");
	bundle->set_vertex_glsl("#version 450\nvoid main() { gl_Position = vec4(0.0); }\n");
	bundle->set_fragment_glsl("#version 450\nlayout(location=0) out vec4 c;\nvoid main() { c = vec4(1.0); }\n");
	bundle->set_param_0(Vector4(2.0f, 3.0f, 4.0f, 5.0f));

	const uint64_t rev_before = bundle->get_revision();
	const uint64_t hash_before = bundle->get_content_hash();
	CHECK(bundle->has_valid_shaders());
	CHECK_FALSE(bundle->has_precompiled_spirv());

	const String tmp_json = TestUtils::get_temp_path("astra_vfx_test_bundle.astravfx.json");
	CHECK(bundle->save_to_json_file(tmp_json) == OK);

	Ref<AstraVfxBundle> reloaded;
	reloaded.instantiate();
	CHECK(reloaded->load_from_json_file(tmp_json) == OK);
	CHECK(reloaded->get_effect_name() == "test_plasma_arc");
	CHECK(reloaded->get_max_particles() == 256);
	CHECK(reloaded->get_blend_mode() == ASTRA_VFX_BLEND_ALPHA_PREMUL);
	CHECK(reloaded->get_soft_depth_fade() == doctest::Approx(0.45f));
	CHECK(reloaded->get_param_0() == Vector4(2.0f, 3.0f, 4.0f, 5.0f));
	CHECK(reloaded->get_content_hash() == hash_before);

	// The revision is a per-object change counter (the RD runner keys its cache by instance id),
	// so compare each bundle with itself, never one bundle's revision with another's.
	const uint64_t reloaded_rev_before = reloaded->get_revision();
	reloaded->set_fragment_glsl(reloaded->get_fragment_glsl());
	CHECK(reloaded->get_revision() == reloaded_rev_before);
	reloaded->set_fragment_glsl("#version 450\nlayout(location=0) out vec4 c;\nvoid main() { c = vec4(0.5); }\n");
	CHECK(reloaded->get_revision() > reloaded_rev_before);
	CHECK(reloaded->get_content_hash() != hash_before);

	bundle->set_max_particles(512);
	CHECK(bundle->get_revision() > rev_before);
	CHECK(bundle->get_content_hash() != hash_before);

	DirAccess::remove_absolute(tmp_json);

	// 2. Server lifecycle, thread-safe snapshot copy, and telemetry.
	AstraVfxSandboxServer srv;
	srv.set_global_wind(Vector3(1.5f, 0.0f, -0.5f));
	srv.set_quality_tier(2);

	const uint32_t id_live = srv.create_instance(bundle, Transform3D(), 1u);
	const uint32_t id_fb = srv.create_instance(bundle, Transform3D(), 2u);
	CHECK(id_live > 0u);
	CHECK(id_fb > 0u);

	Vector4 params[4] = {
		Vector4(1.0f, 2.0f, 3.0f, 4.0f),
		Vector4(0.1f, 0.2f, 0.3f, 0.4f),
		Vector4(0.5f, 0.5f, 0.5f, 1.0f),
		Vector4(0.1f, 0.1f, 0.0f, 0.0f),
	};
	CHECK(srv.update_instance(id_live, bundle, Transform3D(Basis(), Vector3(1, 2, 3)), 1u, 0.25f, 0.016f, 15u, 7u, true, false, params));
	CHECK(srv.update_instance(id_fb, bundle, Transform3D(), 2u, 0.25f, 0.016f, 15u, 8u, true, true, params));

	LocalVector<AstraVfxInstanceSnapshot> snaps;
	Vector3 out_wind;
	int out_tier = 0;
	srv.copy_render_snapshots(snaps, out_wind, out_tier);
	CHECK(snaps.size() == 1u);
	CHECK(snaps[0].instance_id == id_live);
	CHECK(out_wind == Vector3(1.5f, 0.0f, -0.5f));
	CHECK(out_tier == 2);

	const AstraVfxTelemetryData tpod = srv.get_telemetry_pod();
	CHECK(tpod.active_instances == 2u);
	CHECK(tpod.fallback_instances == 1u);

	CHECK(srv.reset_instance(id_live));
	srv.copy_render_snapshots(snaps, out_wind, out_tier);
	CHECK(snaps.size() == 1u);
	CHECK(snaps[0].reset_epoch == 1u);

	CHECK(srv.destroy_instance(id_live));
	CHECK(srv.destroy_instance(id_fb));

	// 3. Zero-dependency SDK software canvas splat & PPM output.
	AstraVfxSoftCanvas canvas(32, 32);
	canvas.clear(0.0f, 0.0f, 0.0f, 0.0f);
	AstraVfxParticlePod p = {};
	p.pos[0] = 0.0f;
	p.pos[1] = 0.0f;
	p.pos[2] = 0.0f;
	p.color[0] = 2.0f;
	p.color[1] = 1.0f;
	p.color[2] = 0.5f;
	p.color[3] = 1.0f;
	p.size = 1.2f;
	p.alive = 1u;
	canvas.project_and_splat_particle(p, 3.0f, 0.8726646f, true);
	const std::vector<uint8_t> rgb = canvas.to_tonemapped_rgb();
	CHECK(rgb.size() == 32u * 32u * 3u);
	const size_t center_idx = (16u * 32u + 16u) * 3u;
	CHECK(rgb[center_idx + 0] > 0u);

	const String tmp_ppm = TestUtils::get_temp_path("astra_vfx_test_frame.ppm");
	CHECK(canvas.write_ppm(tmp_ppm.utf8().get_data()));
	CHECK(FileAccess::exists(tmp_ppm));
	DirAccess::remove_absolute(tmp_ppm);
}

} // namespace TestAstraVfxSandbox
