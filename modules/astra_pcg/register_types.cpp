#include "register_types.h"
#include "astra_pcg_abi.h"

#include "core/error/error_macros.h"

void initialize_astra_pcg_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SERVERS) {
		return;
	}
	// Link anchor: reference the ABI version so the linker pulls
	// astra_pcg_abi.obj out of libmodule_astra_pcg and its dllexport
	// symbols survive into the final executable.
	ERR_FAIL_COND(astra_pcg_abi_version() != 1);
}

void uninitialize_astra_pcg_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SERVERS) {
		return;
	}
}
