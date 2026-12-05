#pragma once

#include "scene/3d/node_3d.h"

class AstraFlammable3D : public Node3D {
	GDCLASS(AstraFlammable3D, Node3D);

private:
	uint32_t cell_id = 0;
	float radius = 1.25f;
	float ignition_temp = 240.0f;
	float fuel = 100.0f;
	float moisture = 0.1f;
	float burn_rate = 12.0f;
	float conductivity = 0.65f;
	bool start_lit = false;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	uint32_t get_cell_id() const { return cell_id; }

	void set_radius(float p_r) { radius = MAX(0.1f, p_r); }
	float get_radius() const { return radius; }

	void set_fuel(float p_f) { fuel = MAX(0.0f, p_f); }
	float get_fuel() const { return fuel; }

	void set_moisture(float p_m) { moisture = CLAMP(p_m, 0.0f, 1.0f); }
	float get_moisture() const { return moisture; }

	void set_start_lit(bool p_lit) { start_lit = p_lit; }
	bool is_start_lit() const { return start_lit; }

	void ignite(float p_heat_boost = 350.0f);
};
