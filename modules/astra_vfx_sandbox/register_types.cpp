#include "register_types.h"

#include "astra_vfx_baker.h"
#include "astra_vfx_bundle.h"
#include "astra_vfx_compositor_effect.h"
#include "astra_vfx_instance_3d.h"
#include "astra_vfx_sandbox_abi.h"
#include "astra_vfx_sandbox_server.h"

#include "core/config/engine.h"
#include "core/error/error_macros.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "editor/astra_vfx_sandbox_editor_plugin.h"
#include "editor/plugins/editor_plugin.h"
#endif

static AstraVfxSandboxServer *astra_vfx_sandbox_server = nullptr;
static Ref<ResourceFormatLoaderAstraVfxBundle> vfx_bundle_loader;
static Ref<ResourceFormatSaverAstraVfxBundle> vfx_bundle_saver;

void initialize_astra_vfx_sandbox_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		ERR_FAIL_COND(astra_vfx_sandbox_abi_version() != 1u);

		GDREGISTER_CLASS(AstraVfxBundle);
		GDREGISTER_CLASS(AstraVfxCompositorEffect);
		GDREGISTER_CLASS(AstraVfxSandboxServer);
		GDREGISTER_CLASS(AstraVfxInstance3D);
		GDREGISTER_CLASS(AstraVfxBaker);

		vfx_bundle_loader.instantiate();
		ResourceLoader::add_resource_format_loader(vfx_bundle_loader, true);

		vfx_bundle_saver.instantiate();
		ResourceSaver::add_resource_format_saver(vfx_bundle_saver, true);

		astra_vfx_sandbox_server = memnew(AstraVfxSandboxServer);
		Engine::get_singleton()->add_singleton(Engine::Singleton("AstraVfxSandboxServer", AstraVfxSandboxServer::get_singleton()));
	}

#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		EditorPlugins::add_by_type<AstraVfxSandboxEditorPlugin>();
	}
#endif
}

void uninitialize_astra_vfx_sandbox_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		if (vfx_bundle_loader.is_valid()) {
			ResourceLoader::remove_resource_format_loader(vfx_bundle_loader);
			vfx_bundle_loader.unref();
		}
		if (vfx_bundle_saver.is_valid()) {
			ResourceSaver::remove_resource_format_saver(vfx_bundle_saver);
			vfx_bundle_saver.unref();
		}
		if (astra_vfx_sandbox_server) {
			memdelete(astra_vfx_sandbox_server);
			astra_vfx_sandbox_server = nullptr;
		}
	}
}
