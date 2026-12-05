#include "astra_flammable_3d.h"

#include "astra_fire_server.h"

#include "core/object/class_db.h"

void AstraFlammable3D::_notification(int p_what) {
	AstraFireServer *srv = AstraFireServer::get_singleton();
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (srv && cell_id == 0) {
				AstraFireCellDesc d;
				d.name = get_name().is_empty() ? StringName("AstraFlammable3D") : get_name();
				d.position = get_global_position();
				d.radius = radius;
				d.ignition_temp = ignition_temp;
				d.fuel = fuel;
				d.moisture = moisture;
				d.burn_rate = burn_rate;
				d.conductivity = conductivity;
				d.start_lit = start_lit;
				cell_id = srv->register_cell(d);
			}
		} break;
		case NOTIFICATION_TRANSFORM_CHANGED: {
			if (srv && cell_id != 0 && is_inside_tree()) {
				srv->set_cell_position(cell_id, get_global_position());
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			if (srv && cell_id != 0) {
				srv->unregister_cell(cell_id);
				cell_id = 0;
			}
		} break;
	}
}

void AstraFlammable3D::ignite(float p_heat_boost) {
	if (cell_id != 0 && AstraFireServer::get_singleton()) {
		AstraFireServer::get_singleton()->ignite_cell(cell_id, p_heat_boost);
	}
}

void AstraFlammable3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_cell_id"), &AstraFlammable3D::get_cell_id);
	ClassDB::bind_method(D_METHOD("set_radius", "radius"), &AstraFlammable3D::set_radius);
	ClassDB::bind_method(D_METHOD("get_radius"), &AstraFlammable3D::get_radius);
	ClassDB::bind_method(D_METHOD("set_fuel", "fuel"), &AstraFlammable3D::set_fuel);
	ClassDB::bind_method(D_METHOD("get_fuel"), &AstraFlammable3D::get_fuel);
	ClassDB::bind_method(D_METHOD("set_moisture", "moisture"), &AstraFlammable3D::set_moisture);
	ClassDB::bind_method(D_METHOD("get_moisture"), &AstraFlammable3D::get_moisture);
	ClassDB::bind_method(D_METHOD("set_start_lit", "start_lit"), &AstraFlammable3D::set_start_lit);
	ClassDB::bind_method(D_METHOD("is_start_lit"), &AstraFlammable3D::is_start_lit);
	ClassDB::bind_method(D_METHOD("ignite", "heat_boost"), &AstraFlammable3D::ignite, DEFVAL(350.0f));

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "radius", PROPERTY_HINT_RANGE, "0.1,50,0.05"), "set_radius", "get_radius");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fuel", PROPERTY_HINT_RANGE, "0,10000,1"), "set_fuel", "get_fuel");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "moisture", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_moisture", "get_moisture");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "start_lit"), "set_start_lit", "is_start_lit");
}
