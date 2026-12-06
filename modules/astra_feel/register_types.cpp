#include "register_types.h"
#include "astra_feel_abi.h"

void initialize_astra_feel_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SERVERS) {
		return;
	}
}

void uninitialize_astra_feel_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SERVERS) {
		return;
	}
	astra_feel_reset_state();
}
