#pragma once

#include "core/math/vector3.h"
#include "core/string/string_name.h"

#include <cstdint>

enum AstraFireCellState : uint8_t {
	ASTRA_FIRE_UNLIT = 0,
	ASTRA_FIRE_HEATING = 1,
	ASTRA_FIRE_BURNING = 2,
	ASTRA_FIRE_SMOLDERING = 3,
	ASTRA_FIRE_EXTINGUISHED = 4,
};

enum AstraFireFluidKind : uint32_t {
	ASTRA_FLUID_NONE = 0,
	ASTRA_FLUID_WATER = 1,
	ASTRA_FLUID_FUEL = 2,
};

struct AstraFireCellDesc {
	StringName name = StringName("flammable_cell");
	Vector3 position;
	float radius = 1.25f;
	float ignition_temp = 240.0f;
	float ambient_temp = 22.0f;
	float fuel = 100.0f;
	float moisture = 0.1f;
	float burn_rate = 12.0f;
	float conductivity = 0.65f;
	float heat_output = 480.0f;
	bool start_lit = false;
};

struct AstraFireTelemetry {
	uint32_t total_cells = 0;
	uint32_t heating_cells = 0;
	uint32_t burning_cells = 0;
	uint32_t smoldering_cells = 0;
	uint32_t extinguished_cells = 0;
	uint32_t fluid_extinguish_hits = 0;
	uint32_t fluid_fuel_ignitions = 0;
	uint32_t ember_ignitions = 0;
	double step_us = 0.0;
};
