#include "astra_shader_prewarmer_3d.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/resources/3d/primitive_meshes.h"

AstraShaderPrewarmer3D::AstraShaderPrewarmer3D() {
	set_process_internal(true);
}

void AstraShaderPrewarmer3D::_notification(int p_what) {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}

	switch (p_what) {
		case NOTIFICATION_READY: {
			if (materials_to_prewarm.is_empty()) {
				set_process_internal(false);
				return;
			}
			holder = memnew(Node3D);
			holder->set_name("PrewarmQuads");
			add_child(holder);

			Ref<QuadMesh> quad;
			quad.instantiate();
			quad->set_size(Vector2(0.05f, 0.05f));

			for (int i = 0; i < materials_to_prewarm.size(); i++) {
				Ref<Material> mat = materials_to_prewarm[i];
				if (mat.is_null()) {
					continue;
				}
				MeshInstance3D *mi = memnew(MeshInstance3D);
				mi->set_mesh(quad);
				mi->set_material_override(mat);
				mi->set_position(Vector3((i % 8) * 0.08f, (i / 8) * 0.08f, 0.0f));
				mi->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
				holder->add_child(mi);
			}
			frames_remaining = MAX(1, warmup_frames);
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			if (!holder) {
				set_process_internal(false);
				return;
			}
			if (target_camera && target_camera->is_inside_tree()) {
				holder->set_global_transform(target_camera->get_global_transform().translated_local(Vector3(0, 0, -1.5f)));
			}
			frames_remaining--;
			if (frames_remaining <= 0) {
				holder->queue_free();
				holder = nullptr;
				set_process_internal(false);
				emit_signal("prewarm_completed");
			}
		} break;
	}
}

void AstraShaderPrewarmer3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_target_camera", "camera"), &AstraShaderPrewarmer3D::set_target_camera);
	ClassDB::bind_method(D_METHOD("get_target_camera"), &AstraShaderPrewarmer3D::get_target_camera);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "target_camera", PROPERTY_HINT_NODE_TYPE, "Camera3D"), "set_target_camera", "get_target_camera");

	ClassDB::bind_method(D_METHOD("set_materials_to_prewarm", "materials"), &AstraShaderPrewarmer3D::set_materials_to_prewarm);
	ClassDB::bind_method(D_METHOD("get_materials_to_prewarm"), &AstraShaderPrewarmer3D::get_materials_to_prewarm);
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "materials_to_prewarm", PROPERTY_HINT_ARRAY_TYPE, "Material"), "set_materials_to_prewarm", "get_materials_to_prewarm");

	ClassDB::bind_method(D_METHOD("set_warmup_frames", "frames"), &AstraShaderPrewarmer3D::set_warmup_frames);
	ClassDB::bind_method(D_METHOD("get_warmup_frames"), &AstraShaderPrewarmer3D::get_warmup_frames);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "warmup_frames"), "set_warmup_frames", "get_warmup_frames");

	ADD_SIGNAL(MethodInfo("prewarm_completed"));
}
