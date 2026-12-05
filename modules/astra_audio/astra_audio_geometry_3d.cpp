#include "astra_audio_geometry_3d.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"

AstraAudioGeometry3D::AstraAudioGeometry3D() {
	set_notify_transform(true);
}

AstraAudioGeometry3D::~AstraAudioGeometry3D() {
	clear_geometry();
}

void AstraAudioGeometry3D::rebuild_geometry() {
	clear_geometry();
	if (Engine::get_singleton()->is_editor_hint() || !is_inside_tree()) {
		return;
	}
	if (AstraAudioServer *srv = AstraAudioServer::get_singleton()) {
		geometry_handle = srv->add_collider(this, material, recursive);
	}
}

void AstraAudioGeometry3D::clear_geometry() {
	if (geometry_handle != 0) {
		if (AstraAudioServer *srv = AstraAudioServer::get_singleton()) {
			srv->remove_geometry(geometry_handle);
		}
		geometry_handle = 0;
	}
}

void AstraAudioGeometry3D::_notification(int p_what) {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}

	switch (p_what) {
		case NOTIFICATION_READY: {
			if (auto_register) {
				rebuild_geometry();
			}
		} break;
		case NOTIFICATION_TRANSFORM_CHANGED: {
			if (geometry_handle != 0) {
				if (AstraAudioServer *srv = AstraAudioServer::get_singleton()) {
					srv->update_geometry_transform(geometry_handle, get_global_transform());
				}
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			clear_geometry();
		} break;
	}
}

void AstraAudioGeometry3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_material", "material"), &AstraAudioGeometry3D::set_material);
	ClassDB::bind_method(D_METHOD("get_material"), &AstraAudioGeometry3D::get_material);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "material", PROPERTY_HINT_ENUM, "Air,Stone,Concrete,ConcretePolished,Brick,WoodIndoor,WoodOutdoor,Dirt,Grass,Gravel,Sand,Mud,Snow,Ice,Metal,Glass,Water,Cloth,Gyprock,Tile,Marble,Foliage"), "set_material", "get_material");

	ClassDB::bind_method(D_METHOD("set_recursive", "recursive"), &AstraAudioGeometry3D::set_recursive);
	ClassDB::bind_method(D_METHOD("is_recursive"), &AstraAudioGeometry3D::is_recursive);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "recursive"), "set_recursive", "is_recursive");

	ClassDB::bind_method(D_METHOD("set_auto_register", "auto_register"), &AstraAudioGeometry3D::set_auto_register);
	ClassDB::bind_method(D_METHOD("is_auto_register"), &AstraAudioGeometry3D::is_auto_register);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "auto_register"), "set_auto_register", "is_auto_register");

	ClassDB::bind_method(D_METHOD("rebuild_geometry"), &AstraAudioGeometry3D::rebuild_geometry);
	ClassDB::bind_method(D_METHOD("clear_geometry"), &AstraAudioGeometry3D::clear_geometry);
}
