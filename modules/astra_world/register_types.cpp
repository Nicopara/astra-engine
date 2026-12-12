#include "register_types.h"

#include "astra_shader_prewarmer_3d.h"
#include "astra_vfx_pool_3d.h"
#include "astra_virtual_sim_server.h"
#include "astra_world_abi.h"
#include "astra_world_server.h"

#include "core/config/engine.h"
#include "core/error/error_macros.h"
#include "core/object/class_db.h"

static AstraWorldServer *astra_world_server = nullptr;
static AstraVirtualSimServer *astra_virtual_sim_server = nullptr;

void initialize_astra_world_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		// Link anchor: reference the ABI version so the linker pulls
		// astra_world_abi.obj out of libmodule_astra_world and its
		// dllexport symbols survive into the final executable.
		ERR_FAIL_COND(astra_world_abi_version() != 2);

		GDREGISTER_CLASS(AstraWorldServer);
		GDREGISTER_CLASS(AstraVirtualSimServer);
		GDREGISTER_CLASS(AstraVfxPool3D);
		GDREGISTER_CLASS(AstraShaderPrewarmer3D);

		astra_world_server = memnew(AstraWorldServer);
		Engine::get_singleton()->add_singleton(Engine::Singleton("AstraWorldServer", AstraWorldServer::get_singleton()));

		astra_virtual_sim_server = memnew(AstraVirtualSimServer);
		Engine::get_singleton()->add_singleton(Engine::Singleton("AstraVirtualSimServer", AstraVirtualSimServer::get_singleton()));
	}
}

void uninitialize_astra_world_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		if (astra_virtual_sim_server) {
			memdelete(astra_virtual_sim_server);
			astra_virtual_sim_server = nullptr;
		}
		if (astra_world_server) {
			memdelete(astra_world_server);
			astra_world_server = nullptr;
		}
	}
}
