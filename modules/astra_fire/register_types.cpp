#include "register_types.h"

#include "astra_fire_abi.h"
#include "astra_fire_server.h"
#include "astra_flammable_3d.h"

#include "core/config/engine.h"
#include "core/error/error_macros.h"
#include "core/object/class_db.h"

static AstraFireServer *astra_fire_server = nullptr;

void initialize_astra_fire_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		ERR_FAIL_COND(astra_fire_abi_version() != 1u);

		GDREGISTER_CLASS(AstraFireServer);
		GDREGISTER_CLASS(AstraFlammable3D);

		astra_fire_server = memnew(AstraFireServer);
		Engine::get_singleton()->add_singleton(Engine::Singleton("AstraFireServer", AstraFireServer::get_singleton()));
	}
}

void uninitialize_astra_fire_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		if (astra_fire_server) {
			memdelete(astra_fire_server);
			astra_fire_server = nullptr;
		}
	}
}
