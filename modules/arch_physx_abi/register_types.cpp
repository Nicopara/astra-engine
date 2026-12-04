#include "register_types.h"
#include "arch_physx_abi.h"

void initialize_arch_physx_abi_module(ModuleInitializationLevel p_level) {
	(void)p_level;
}

void uninitialize_arch_physx_abi_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SERVERS) {
		arch_physx_abi_shutdown();
	}
}
