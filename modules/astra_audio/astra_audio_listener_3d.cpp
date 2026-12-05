#include "astra_audio_listener_3d.h"

#include "astra_audio_server.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"

AstraAudioListener3D::AstraAudioListener3D() {
	set_process_internal(true);
}

void AstraAudioListener3D::_notification(int p_what) {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}

	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (auto_initialize_world) {
				if (AstraAudioServer *srv = AstraAudioServer::get_singleton()) {
					if (!srv->is_initialized()) {
						srv->initialize(world_size, get_global_position(), enable_hrtf, true, 1.0f);
					}
				}
			}
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			if (step_each_frame) {
				if (AstraAudioServer *srv = AstraAudioServer::get_singleton()) {
					if (srv->is_initialized()) {
						Transform3D xf = get_global_transform();
						Vector3 forward = -xf.basis.get_column(2).normalized();
						Vector3 up = xf.basis.get_column(1).normalized();
						srv->update_listener(xf.origin, forward, up);
						srv->step();
					}
				}
			}
		} break;
	}
}

void AstraAudioListener3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_auto_initialize_world", "enabled"), &AstraAudioListener3D::set_auto_initialize_world);
	ClassDB::bind_method(D_METHOD("is_auto_initialize_world"), &AstraAudioListener3D::is_auto_initialize_world);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "auto_initialize_world"), "set_auto_initialize_world", "is_auto_initialize_world");

	ClassDB::bind_method(D_METHOD("set_world_size", "world_size"), &AstraAudioListener3D::set_world_size);
	ClassDB::bind_method(D_METHOD("get_world_size"), &AstraAudioListener3D::get_world_size);
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "world_size"), "set_world_size", "get_world_size");

	ClassDB::bind_method(D_METHOD("set_enable_hrtf", "enabled"), &AstraAudioListener3D::set_enable_hrtf);
	ClassDB::bind_method(D_METHOD("is_enable_hrtf"), &AstraAudioListener3D::is_enable_hrtf);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enable_hrtf"), "set_enable_hrtf", "is_enable_hrtf");

	ClassDB::bind_method(D_METHOD("set_step_each_frame", "enabled"), &AstraAudioListener3D::set_step_each_frame);
	ClassDB::bind_method(D_METHOD("is_step_each_frame"), &AstraAudioListener3D::is_step_each_frame);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "step_each_frame"), "set_step_each_frame", "is_step_each_frame");
}
