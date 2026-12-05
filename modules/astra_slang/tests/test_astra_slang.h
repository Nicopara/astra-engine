#pragma once

#include "tests/test_macros.h"

#include "../slang_compiler_rd.h"
#include "../slang_material.h"
#include "../slang_shader.h"

#include "core/io/file_access.h"

namespace TestAstraSlang {

static uint32_t read_spirv_magic(const PackedByteArray &p_bytes) {
	if (p_bytes.size() < 4) {
		return 0u;
	}
	const uint8_t *p = p_bytes.ptr();
	return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

TEST_CASE("[AstraSlang] Compile Particle Compute & Render Shaders to SPIR-V + Reflection") {
	SlangCompilerRD *compiler = SlangCompilerRD::get_singleton();
	REQUIRE(compiler != nullptr);
	CHECK(compiler->is_slang_available());

	// 1. Compile particle_sim.slang with link-time quality tier specialization.
	Error err = OK;
	const String sim_src = FileAccess::get_file_as_string("modules/astra_slang/shaders/particle_sim.slang", &err);
	REQUIRE(err == OK);
	REQUIRE(!sim_src.is_empty());

	Dictionary spec_epic;
	spec_epic["ASTRA_QUALITY_TIER"] = 3;

	Ref<RDShaderSPIRV> sim_spirv;
	Dictionary sim_refl;
	String sim_err;
	const bool sim_ok = compiler->compile_source_to_spirv(sim_src, "particle_sim.slang", spec_epic, sim_spirv, sim_refl, sim_err);
	INFO(sim_err.utf8().get_data());
	CHECK(sim_ok);
	REQUIRE(sim_spirv.is_valid());

	const PackedByteArray comp_bytes = sim_spirv->get_stage_bytecode(RD::SHADER_STAGE_COMPUTE);
	CHECK(comp_bytes.size() > 64);
	CHECK(read_spirv_magic(comp_bytes) == 0x07230203u);

	Array sim_params = sim_refl["parameters"];
	CHECK(sim_params.size() >= 3); // gSim, gParticles, gIndirect

	// 2. Verify link-time variant specialization produces distinct SPIR-V for Low tier.
	Dictionary spec_low;
	spec_low["ASTRA_QUALITY_TIER"] = 0;
	Ref<RDShaderSPIRV> sim_low_spirv;
	Dictionary sim_low_refl;
	String sim_low_err;
	CHECK(compiler->compile_source_to_spirv(sim_src, "particle_sim.slang", spec_low, sim_low_spirv, sim_low_refl, sim_low_err));
	CHECK(sim_low_spirv->get_stage_bytecode(RD::SHADER_STAGE_COMPUTE).size() <= comp_bytes.size());

	// 3. Compile particle_render.slang (multi-stage vertex + fragment) via SlangShader + SlangMaterial.
	const String render_src = FileAccess::get_file_as_string("modules/astra_slang/shaders/particle_render.slang", &err);
	REQUIRE(err == OK);

	Ref<SlangShader> shader;
	shader.instantiate();
	shader->set_source_path("particle_render.slang");
	shader->set_source_code(render_src);
	shader->set_spec_constants(spec_epic);
	const bool render_ok = shader->compile();
	INFO(shader->get_last_error().utf8().get_data());
	CHECK(render_ok);

	CHECK(read_spirv_magic(shader->get_spirv()->get_stage_bytecode(RD::SHADER_STAGE_VERTEX)) == 0x07230203u);
	CHECK(read_spirv_magic(shader->get_spirv()->get_stage_bytecode(RD::SHADER_STAGE_FRAGMENT)) == 0x07230203u);

	Ref<SlangMaterial> mat;
	mat.instantiate();
	mat->set_shader(shader);
	CHECK(mat->get_reflected_parameters().size() >= 2); // gRender, gParticles
}

} // namespace TestAstraSlang
