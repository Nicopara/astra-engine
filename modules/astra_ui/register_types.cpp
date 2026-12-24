#include "register_types.h"

#include "astra_ui_abi.h"
#include "nodes/astra_ui_root.h"
#include "nodes/astra_ui_root_3d.h"

#include "core/error/error_macros.h"
#include "core/object/class_db.h"

void initialize_astra_ui_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		ERR_FAIL_COND(astra_ui_abi_version() != ASTRA_UI_ABI_VERSION);
		GDREGISTER_CLASS(AstraUIRoot);
		GDREGISTER_CLASS(AstraUIRoot3D);
	}
}

void uninitialize_astra_ui_module(ModuleInitializationLevel p_level) {
}
