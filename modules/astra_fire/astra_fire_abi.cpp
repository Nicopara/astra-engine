#include "astra_fire_abi.h"

#include "astra_fire_server.h"

extern "C" {

ASTRA_FIRE_API uint32_t astra_fire_abi_version() {
	return 1u;
}

ASTRA_FIRE_API uint32_t astra_fire_register_cell(const char *p_name, float p_x, float p_y, float p_z, float p_radius, float p_fuel, uint8_t p_start_lit) {
	AstraFireServer *srv = AstraFireServer::get_singleton();
	if (!srv) {
		return 0u;
	}
	AstraFireCellDesc d;
	d.name = p_name ? StringName(p_name) : StringName("abi_cell");
	d.position = Vector3(p_x, p_y, p_z);
	d.radius = p_radius > 0.0f ? p_radius : 1.25f;
	d.fuel = p_fuel >= 0.0f ? p_fuel : 100.0f;
	d.start_lit = p_start_lit != 0;
	return srv->register_cell(d);
}

ASTRA_FIRE_API int32_t astra_fire_unregister_cell(uint32_t p_id) {
	AstraFireServer *srv = AstraFireServer::get_singleton();
	return (srv && srv->unregister_cell(p_id)) ? 1 : 0;
}

ASTRA_FIRE_API uint32_t astra_fire_ignite_radius(float p_x, float p_y, float p_z, float p_radius, float p_heat_boost) {
	AstraFireServer *srv = AstraFireServer::get_singleton();
	return srv ? srv->ignite_radius(Vector3(p_x, p_y, p_z), p_radius, p_heat_boost) : 0u;
}

ASTRA_FIRE_API uint32_t astra_fire_extinguish_radius(float p_x, float p_y, float p_z, float p_radius, float p_cooling, float p_moisture) {
	AstraFireServer *srv = AstraFireServer::get_singleton();
	return srv ? srv->extinguish_radius(Vector3(p_x, p_y, p_z), p_radius, p_cooling, p_moisture) : 0u;
}

ASTRA_FIRE_API void astra_fire_step(double p_delta) {
	AstraFireServer *srv = AstraFireServer::get_singleton();
	if (srv) {
		srv->step_immediate(p_delta);
	}
}

ASTRA_FIRE_API int32_t astra_fire_get_telemetry(AstraFireTelemetryPod *p_out) {
	AstraFireServer *srv = AstraFireServer::get_singleton();
	if (!srv || !p_out) {
		return 0;
	}
	const AstraFireTelemetry t = srv->get_telemetry_pod();
	p_out->total_cells = t.total_cells;
	p_out->heating_cells = t.heating_cells;
	p_out->burning_cells = t.burning_cells;
	p_out->smoldering_cells = t.smoldering_cells;
	p_out->extinguished_cells = t.extinguished_cells;
	p_out->fluid_extinguish_hits = t.fluid_extinguish_hits;
	p_out->fluid_fuel_ignitions = t.fluid_fuel_ignitions;
	p_out->ember_ignitions = t.ember_ignitions;
	p_out->step_us = t.step_us;
	return 1;
}
}
