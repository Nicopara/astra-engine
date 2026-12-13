#include "register_types.h"

#include "astra_ballistics_server.h"
#include "astra_ballistics_step_result.h"
#include "astra_camera_stack.h"
#include "astra_clock.h"
#include "astra_galaxy_server.h"
#include "astra_gpu_uniform_bus.h"
#include "astra_gravity_server.h"
#include "astra_locomotion_solver.h"
#include "astra_region_store.h"
#include "astra_spatial_hash_3d.h"
#include "astra_system_monitor.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"

static AstraBallisticsServer *astra_ballistics_server = nullptr;
static AstraGpuUniformBus *astra_gpu_uniform_bus = nullptr;
static AstraGravityServer *astra_gravity_server = nullptr;
static AstraGalaxyServer *astra_galaxy_server = nullptr;
static AstraSystemMonitor *astra_system_monitor = nullptr;

void initialize_astra_core_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		GDREGISTER_CLASS(AstraClock);
		GDREGISTER_CLASS(AstraSpatialHash3D);
		GDREGISTER_CLASS(AstraBallisticsServer);
		GDREGISTER_CLASS(AstraBallisticsStepResult);
		GDREGISTER_CLASS(AstraGpuUniformBus);
		GDREGISTER_CLASS(AstraGravityServer);
		GDREGISTER_CLASS(AstraGalaxyServer);
		GDREGISTER_CLASS(AstraLocomotionSolver);
		GDREGISTER_CLASS(AstraCameraStack);
		GDREGISTER_CLASS(AstraRegionStore);
		GDREGISTER_CLASS(AstraSystemMonitor);

		astra_ballistics_server = memnew(AstraBallisticsServer);
		Engine::get_singleton()->add_singleton(Engine::Singleton("AstraBallisticsServer", AstraBallisticsServer::get_singleton()));

		astra_gpu_uniform_bus = memnew(AstraGpuUniformBus);
		Engine::get_singleton()->add_singleton(Engine::Singleton("AstraGpuUniformBus", AstraGpuUniformBus::get_singleton()));

		astra_gravity_server = memnew(AstraGravityServer);
		Engine::get_singleton()->add_singleton(Engine::Singleton("AstraGravityServer", AstraGravityServer::get_singleton()));

		astra_galaxy_server = memnew(AstraGalaxyServer);
		Engine::get_singleton()->add_singleton(Engine::Singleton("AstraGalaxyServer", AstraGalaxyServer::get_singleton()));

		astra_system_monitor = memnew(AstraSystemMonitor);
		Engine::get_singleton()->add_singleton(Engine::Singleton("AstraSystemMonitor", AstraSystemMonitor::get_singleton()));
	}
}

void uninitialize_astra_core_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		if (astra_system_monitor) {
			memdelete(astra_system_monitor);
			astra_system_monitor = nullptr;
		}
		if (astra_galaxy_server) {
			memdelete(astra_galaxy_server);
			astra_galaxy_server = nullptr;
		}
		if (astra_gravity_server) {
			memdelete(astra_gravity_server);
			astra_gravity_server = nullptr;
		}
		if (astra_gpu_uniform_bus) {
			memdelete(astra_gpu_uniform_bus);
			astra_gpu_uniform_bus = nullptr;
		}
		if (astra_ballistics_server) {
			memdelete(astra_ballistics_server);
			astra_ballistics_server = nullptr;
		}
	}
}
