#pragma once

#include <cstdint>

#ifdef _WIN32
#define ASTRA_FIRE_API __declspec(dllexport)
#else
#define ASTRA_FIRE_API __attribute__((visibility("default")))
#endif

extern "C" {

struct AstraFireTelemetryPod {
	uint32_t total_cells;
	uint32_t heating_cells;
	uint32_t burning_cells;
	uint32_t smoldering_cells;
	uint32_t extinguished_cells;
	uint32_t fluid_extinguish_hits;
	uint32_t fluid_fuel_ignitions;
	uint32_t ember_ignitions;
	double step_us;
};

ASTRA_FIRE_API uint32_t astra_fire_abi_version();
ASTRA_FIRE_API uint32_t astra_fire_register_cell(const char *p_name, float p_x, float p_y, float p_z, float p_radius, float p_fuel, uint8_t p_start_lit);
ASTRA_FIRE_API int32_t astra_fire_unregister_cell(uint32_t p_id);
ASTRA_FIRE_API uint32_t astra_fire_ignite_radius(float p_x, float p_y, float p_z, float p_radius, float p_heat_boost);
ASTRA_FIRE_API uint32_t astra_fire_extinguish_radius(float p_x, float p_y, float p_z, float p_radius, float p_cooling, float p_moisture);
ASTRA_FIRE_API void astra_fire_step(double p_delta);
ASTRA_FIRE_API int32_t astra_fire_get_telemetry(AstraFireTelemetryPod *p_out);
}
