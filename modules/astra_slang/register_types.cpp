#include "register_types.h"

#include "slang_compiler_rd.h"
#include "slang_material.h"
#include "slang_shader.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "editor/resource_importer_slang.h"
#include "core/io/resource_importer.h"
#endif

static SlangCompilerRD *slang_compiler_rd = nullptr;

void initialize_astra_slang_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		GDREGISTER_CLASS(SlangCompilerRD);
		GDREGISTER_CLASS(SlangShader);
		GDREGISTER_CLASS(SlangMaterial);

		slang_compiler_rd = memnew(SlangCompilerRD);
		Engine::get_singleton()->add_singleton(Engine::Singleton("SlangCompilerRD", SlangCompilerRD::get_singleton()));
	}

#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		Ref<ResourceImporterSlang> importer;
		importer.instantiate();
		ResourceFormatImporter::get_singleton()->add_importer(importer);
	}
#endif
}

void uninitialize_astra_slang_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		if (slang_compiler_rd) {
			memdelete(slang_compiler_rd);
			slang_compiler_rd = nullptr;
		}
	}
}
