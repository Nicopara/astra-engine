#include "register_types.h"

#include "astra_particle_system.h"
#include "astra_particles_abi.h"
#include "astra_particles_server.h"

#include "core/config/engine.h"
#include "core/error/error_macros.h"
#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "editor/astra_particle_audit_editor_plugin.h"
#include "editor/plugins/editor_plugin.h"
#endif

static AstraParticlesServer *astra_particles_server = nullptr;

void initialize_astra_particles_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		ERR_FAIL_COND(astra_particles_abi_version() != 1u);

		GDREGISTER_CLASS(AstraParticlesServer);
		GDREGISTER_CLASS(AstraParticleSystem);

		astra_particles_server = memnew(AstraParticlesServer);
		Engine::get_singleton()->add_singleton(Engine::Singleton("AstraParticlesServer", AstraParticlesServer::get_singleton()));
	}

#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		EditorPlugins::add_by_type<AstraParticleAuditEditorPlugin>();
	}
#endif
}

void uninitialize_astra_particles_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		if (astra_particles_server) {
			memdelete(astra_particles_server);
			astra_particles_server = nullptr;
		}
	}
}
