#include "register_types.h"
#include "astra_voxel_abi.h"

// Link anchor: nothing in the engine calls astra_voxel_terrain.cpp, so without this reference the linker
// leaves its object in libmodule_astra_voxel and astra_voxel_generate_terrain_columns is not exported.
// Test builds hide the problem: the tests reference it.
void *volatile voxel_terrain_columns_link_anchor = (void *)&astra_voxel_generate_terrain_columns;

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
