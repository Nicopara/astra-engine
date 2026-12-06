#include "register_types.h"
#include "astra_physx_abi.h"

void initialize_astra_physx_abi_module(ModuleInitializationLevel p_level) {
	(void)p_level;
}

void uninitialize_astra_physx_abi_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SERVERS) {
		astra_physx_abi_shutdown();
	}
}
