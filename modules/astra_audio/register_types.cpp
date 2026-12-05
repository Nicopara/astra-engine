#include "register_types.h"

#include "astra_audio_geometry_3d.h"
#include "astra_audio_listener_3d.h"
#include "astra_audio_server.h"
#include "astra_audio_source_3d.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "editor/astra_audio_export_plugin.h"
#include "editor/editor_node.h"
#include "editor/export/editor_export.h"

static void _astra_audio_editor_init() {
	Ref<AstraAudioExportPlugin> export_plugin;
	export_plugin.instantiate();
	EditorExport::get_singleton()->add_export_plugin(export_plugin);
}
#endif

static AstraAudioServer *astra_audio_server = nullptr;

void initialize_astra_audio_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		GDREGISTER_CLASS(AstraAudioServer);
		GDREGISTER_CLASS(AstraAudioSource3D);
		GDREGISTER_CLASS(AstraAudioListener3D);
		GDREGISTER_CLASS(AstraAudioGeometry3D);

		astra_audio_server = memnew(AstraAudioServer);
		Engine::get_singleton()->add_singleton(Engine::Singleton("AstraAudioServer", AstraAudioServer::get_singleton()));
	}

#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		EditorNode::add_init_callback(_astra_audio_editor_init);
	}
#endif
}

void uninitialize_astra_audio_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE && astra_audio_server) {
		astra_audio_server->shutdown();
		memdelete(astra_audio_server);
		astra_audio_server = nullptr;
	}
}
