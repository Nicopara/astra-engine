#include "register_types.h"
#include "astra_voxel_abi.h"

void initialize_astra_voxel_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SERVERS) {
		return;
	}
}

void uninitialize_astra_voxel_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SERVERS) {
		return;
	}
	astra_voxel_clear_planets();
}
