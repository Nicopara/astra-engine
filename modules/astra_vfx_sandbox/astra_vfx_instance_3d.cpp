#include "astra_vfx_instance_3d.h"

#include "astra_vfx_sandbox_server.h"

#include "core/object/class_db.h"
#include "servers/rendering/rendering_device.h"

AstraVfxInstance3D::AstraVfxInstance3D() {
	set_process_internal(true);
	set_notify_transform(true);
}

bool AstraVfxInstance3D::_should_use_fallback() const {
	if (bundle.is_null() || bundle->get_baked_material().is_null()) {
		return false;
	}
	if (fallback_mode == ASTRA_VFX_FALLBACK_BAKED_FLIPBOOK) {
		return true;
	}
	if (fallback_mode == ASTRA_VFX_FALLBACK_LIVE_RD) {
		return false;
	}
	if (RenderingDevice::get_singleton() == nullptr) {
		return true;
	}
	if (AstraVfxSandboxServer *srv = AstraVfxSandboxServer::get_singleton()) {
		if (srv->get_quality_tier() == 0) {
			return true;
		}
	}
	return false;
}

void AstraVfxInstance3D::_sync_fallback_visual(bool p_use_fallback) {
	if (!p_use_fallback || bundle.is_null() || bundle->get_baked_material().is_null()) {
		if (fallback_mesh) {
			fallback_mesh->set_visible(false);
		}
		return;
	}
	if (!fallback_mesh) {
		fallback_mesh = memnew(MeshInstance3D);
		fallback_quad.instantiate();
		fallback_quad->set_size(Vector2(2.0f, 2.0f));
		fallback_mesh->set_mesh(fallback_quad);
		add_child(fallback_mesh, false, INTERNAL_MODE_BACK);
	}
	fallback_mesh->set_material_override(bundle->get_baked_material());
	fallback_mesh->set_layer_mask(render_layers);
	fallback_mesh->set_visible(is_visible_in_tree());
}

void AstraVfxInstance3D::_sync_to_server(float p_delta) {
	const bool use_fallback = _should_use_fallback();
	_sync_fallback_visual(use_fallback);

	AstraVfxSandboxServer *srv = AstraVfxSandboxServer::get_singleton();
	if (!srv || instance_id == 0u) {
		return;
	}
	const Transform3D xform = is_inside_tree() ? get_global_transform() : get_transform();
	srv->update_instance(
			instance_id,
			bundle,
			xform,
			render_layers,
			sim_time,
			p_delta,
			frame_index,
			seed,
			is_inside_tree() && is_visible_in_tree(),
			use_fallback,
			user_params);
}

void AstraVfxInstance3D::_notification(int p_what) {
	AstraVfxSandboxServer *srv = AstraVfxSandboxServer::get_singleton();
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (srv && instance_id == 0u) {
				instance_id = srv->create_instance(bundle, get_global_transform(), render_layers);
			}
			_sync_to_server(0.0f);
		} break;
		case NOTIFICATION_EXIT_TREE: {
			if (srv && instance_id != 0u) {
				srv->destroy_instance(instance_id);
				instance_id = 0u;
			}
		} break;
		case NOTIFICATION_TRANSFORM_CHANGED:
		case NOTIFICATION_VISIBILITY_CHANGED: {
			_sync_to_server(0.0f);
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			const float raw_dt = float(get_process_delta_time());
			const float dt = playing ? (raw_dt * time_scale) : 0.0f;
			if (playing) {
				sim_time += dt;
				frame_index++;
			}
			_sync_to_server(dt);
		} break;
	}
}

void AstraVfxInstance3D::set_bundle(const Ref<AstraVfxBundle> &p_bundle) {
	bundle = p_bundle;
	if (bundle.is_valid() && !params_overridden) {
		for (int i = 0; i < 4; ++i) {
			user_params[i] = bundle->get_user_param(i);
		}
	}
	_sync_to_server(0.0f);
}

void AstraVfxInstance3D::set_playing(bool p_playing) {
	playing = p_playing;
	_sync_to_server(0.0f);
}

void AstraVfxInstance3D::set_render_layers(uint32_t p_layers) {
	render_layers = p_layers;
	_sync_to_server(0.0f);
}

void AstraVfxInstance3D::set_fallback_mode(int p_mode) {
	fallback_mode = CLAMP(p_mode, int(ASTRA_VFX_FALLBACK_LIVE_RD), int(ASTRA_VFX_FALLBACK_AUTO_TIER));
	_sync_to_server(0.0f);
}

void AstraVfxInstance3D::set_param_0(const Vector4 &p_v) {
	params_overridden = true;
	user_params[0] = p_v;
	_sync_to_server(0.0f);
}

void AstraVfxInstance3D::set_param_1(const Vector4 &p_v) {
	params_overridden = true;
	user_params[1] = p_v;
	_sync_to_server(0.0f);
}

void AstraVfxInstance3D::set_param_2(const Vector4 &p_v) {
	params_overridden = true;
	user_params[2] = p_v;
	_sync_to_server(0.0f);
}

void AstraVfxInstance3D::set_param_3(const Vector4 &p_v) {
	params_overridden = true;
	user_params[3] = p_v;
	_sync_to_server(0.0f);
}

void AstraVfxInstance3D::restart() {
	sim_time = 0.0f;
	frame_index = 0u;
	if (AstraVfxSandboxServer *srv = AstraVfxSandboxServer::get_singleton()) {
		if (instance_id != 0u) {
			srv->reset_instance(instance_id);
		}
	}
	_sync_to_server(0.0f);
}

void AstraVfxInstance3D::step_manual(float p_delta) {
	const float dt = p_delta * time_scale;
	sim_time += dt;
	frame_index++;
	_sync_to_server(dt);
}

Error AstraVfxInstance3D::reload_bundle() {
	if (bundle.is_null()) {
		return ERR_UNCONFIGURED;
	}
	const Error err = bundle->reload_from_disk();
	if (err == OK && !params_overridden) {
		for (int i = 0; i < 4; ++i) {
			user_params[i] = bundle->get_user_param(i);
		}
	}
	_sync_to_server(0.0f);
	return err;
}

void AstraVfxInstance3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_sandbox_instance_id"), &AstraVfxInstance3D::get_sandbox_instance_id);
	ClassDB::bind_method(D_METHOD("set_bundle", "bundle"), &AstraVfxInstance3D::set_bundle);
	ClassDB::bind_method(D_METHOD("get_bundle"), &AstraVfxInstance3D::get_bundle);
	ClassDB::bind_method(D_METHOD("set_playing", "playing"), &AstraVfxInstance3D::set_playing);
	ClassDB::bind_method(D_METHOD("is_playing"), &AstraVfxInstance3D::is_playing);
	ClassDB::bind_method(D_METHOD("set_loop", "loop"), &AstraVfxInstance3D::set_loop);
	ClassDB::bind_method(D_METHOD("is_looping"), &AstraVfxInstance3D::is_looping);
	ClassDB::bind_method(D_METHOD("set_time_scale", "scale"), &AstraVfxInstance3D::set_time_scale);
	ClassDB::bind_method(D_METHOD("get_time_scale"), &AstraVfxInstance3D::get_time_scale);
	ClassDB::bind_method(D_METHOD("set_seed", "seed"), &AstraVfxInstance3D::set_seed);
	ClassDB::bind_method(D_METHOD("get_seed"), &AstraVfxInstance3D::get_seed);
	ClassDB::bind_method(D_METHOD("set_render_layers", "layers"), &AstraVfxInstance3D::set_render_layers);
	ClassDB::bind_method(D_METHOD("get_render_layers"), &AstraVfxInstance3D::get_render_layers);
	ClassDB::bind_method(D_METHOD("set_fallback_mode", "mode"), &AstraVfxInstance3D::set_fallback_mode);
	ClassDB::bind_method(D_METHOD("get_fallback_mode"), &AstraVfxInstance3D::get_fallback_mode);
	ClassDB::bind_method(D_METHOD("set_param_0", "value"), &AstraVfxInstance3D::set_param_0);
	ClassDB::bind_method(D_METHOD("get_param_0"), &AstraVfxInstance3D::get_param_0);
	ClassDB::bind_method(D_METHOD("set_param_1", "value"), &AstraVfxInstance3D::set_param_1);
	ClassDB::bind_method(D_METHOD("get_param_1"), &AstraVfxInstance3D::get_param_1);
	ClassDB::bind_method(D_METHOD("set_param_2", "value"), &AstraVfxInstance3D::set_param_2);
	ClassDB::bind_method(D_METHOD("get_param_2"), &AstraVfxInstance3D::get_param_2);
	ClassDB::bind_method(D_METHOD("set_param_3", "value"), &AstraVfxInstance3D::set_param_3);
	ClassDB::bind_method(D_METHOD("get_param_3"), &AstraVfxInstance3D::get_param_3);
	ClassDB::bind_method(D_METHOD("restart"), &AstraVfxInstance3D::restart);
	ClassDB::bind_method(D_METHOD("step_manual", "delta"), &AstraVfxInstance3D::step_manual);
	ClassDB::bind_method(D_METHOD("reload_bundle"), &AstraVfxInstance3D::reload_bundle);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "bundle", PROPERTY_HINT_RESOURCE_TYPE, "AstraVfxBundle"), "set_bundle", "get_bundle");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "playing"), "set_playing", "is_playing");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "loop"), "set_loop", "is_looping");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "time_scale", PROPERTY_HINT_RANGE, "0,10,0.01"), "set_time_scale", "get_time_scale");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "seed", PROPERTY_HINT_RANGE, "0,4294967295,1"), "set_seed", "get_seed");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "render_layers", PROPERTY_HINT_LAYERS_3D_RENDER), "set_render_layers", "get_render_layers");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "fallback_mode", PROPERTY_HINT_ENUM, "Live RD,Baked Flipbook,Auto Tier"), "set_fallback_mode", "get_fallback_mode");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR4, "param_0"), "set_param_0", "get_param_0");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR4, "param_1"), "set_param_1", "get_param_1");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR4, "param_2"), "set_param_2", "get_param_2");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR4, "param_3"), "set_param_3", "get_param_3");
}
