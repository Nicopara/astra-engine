#include "astra_vfx_pool_3d.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"

void AstraVfxPool3D::RingPool::init(Node3D *p_parent, const Ref<PackedScene> &p_prefab, int p_capacity) {
	nodes.clear();
	cursor = 0;
	if (!p_parent || p_prefab.is_null() || p_capacity <= 0) {
		return;
	}
	nodes.reserve(p_capacity);
	for (int i = 0; i < p_capacity; i++) {
		Node *inst = p_prefab->instantiate();
		Node3D *n3 = Object::cast_to<Node3D>(inst);
		if (!n3) {
			if (inst) {
				memdelete(inst);
			}
			continue;
		}
		n3->set_visible(false);
		n3->set_process_mode(Node::PROCESS_MODE_DISABLED);
		p_parent->add_child(n3);
		nodes.push_back(n3);
	}
}

Node3D *AstraVfxPool3D::RingPool::acquire(const Vector3 &p_pos, const Basis &p_basis) {
	if (nodes.is_empty()) {
		return nullptr;
	}
	Node3D *n = nodes[cursor];
	cursor = (cursor + 1) % (int)nodes.size();
	if (!n || !n->is_inside_tree()) {
		return nullptr;
	}
	n->set_global_transform(Transform3D(p_basis, p_pos));
	n->set_process_mode(Node::PROCESS_MODE_INHERIT);
	n->set_visible(true);
	return n;
}

Basis AstraVfxPool3D::_basis_from_normal(const Vector3 &p_normal) {
	Vector3 n = p_normal.length_squared() > 0.0001f ? p_normal.normalized() : Vector3(0, 1, 0);
	Vector3 up = Math::abs(n.dot(Vector3(0, 1, 0))) > 0.98f ? Vector3(0, 0, -1) : Vector3(0, 1, 0);
	Vector3 right = up.cross(n).normalized();
	Vector3 fwd = n.cross(right).normalized();
	return Basis(right, n, fwd);
}

void AstraVfxPool3D::_notification(int p_what) {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	if (p_what == NOTIFICATION_READY) {
		bullet_pool.init(this, bullet_decal_prefab, bullet_decal_capacity);
		blood_pool.init(this, blood_decal_prefab, blood_decal_capacity);
		impact_pool.init(this, impact_vfx_prefab, impact_vfx_capacity);
	}
}

Node3D *AstraVfxPool3D::spawn_bullet_decal(const Vector3 &p_pos, const Vector3 &p_normal) {
	return bullet_pool.acquire(p_pos + p_normal * 0.01f, _basis_from_normal(p_normal));
}

Node3D *AstraVfxPool3D::spawn_blood_decal(const Vector3 &p_pos, const Vector3 &p_normal) {
	return blood_pool.acquire(p_pos + p_normal * 0.01f, _basis_from_normal(p_normal));
}

Node3D *AstraVfxPool3D::spawn_impact_vfx(const Vector3 &p_pos, const Vector3 &p_normal) {
	return impact_pool.acquire(p_pos, _basis_from_normal(p_normal));
}

void AstraVfxPool3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_bullet_decal_prefab", "prefab"), &AstraVfxPool3D::set_bullet_decal_prefab);
	ClassDB::bind_method(D_METHOD("get_bullet_decal_prefab"), &AstraVfxPool3D::get_bullet_decal_prefab);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "bullet_decal_prefab", PROPERTY_HINT_RESOURCE_TYPE, "PackedScene"), "set_bullet_decal_prefab", "get_bullet_decal_prefab");

	ClassDB::bind_method(D_METHOD("set_bullet_decal_capacity", "capacity"), &AstraVfxPool3D::set_bullet_decal_capacity);
	ClassDB::bind_method(D_METHOD("get_bullet_decal_capacity"), &AstraVfxPool3D::get_bullet_decal_capacity);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "bullet_decal_capacity"), "set_bullet_decal_capacity", "get_bullet_decal_capacity");

	ClassDB::bind_method(D_METHOD("set_blood_decal_prefab", "prefab"), &AstraVfxPool3D::set_blood_decal_prefab);
	ClassDB::bind_method(D_METHOD("get_blood_decal_prefab"), &AstraVfxPool3D::get_blood_decal_prefab);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "blood_decal_prefab", PROPERTY_HINT_RESOURCE_TYPE, "PackedScene"), "set_blood_decal_prefab", "get_blood_decal_prefab");

	ClassDB::bind_method(D_METHOD("set_blood_decal_capacity", "capacity"), &AstraVfxPool3D::set_blood_decal_capacity);
	ClassDB::bind_method(D_METHOD("get_blood_decal_capacity"), &AstraVfxPool3D::get_blood_decal_capacity);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "blood_decal_capacity"), "set_blood_decal_capacity", "get_blood_decal_capacity");

	ClassDB::bind_method(D_METHOD("set_impact_vfx_prefab", "prefab"), &AstraVfxPool3D::set_impact_vfx_prefab);
	ClassDB::bind_method(D_METHOD("get_impact_vfx_prefab"), &AstraVfxPool3D::get_impact_vfx_prefab);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "impact_vfx_prefab", PROPERTY_HINT_RESOURCE_TYPE, "PackedScene"), "set_impact_vfx_prefab", "get_impact_vfx_prefab");

	ClassDB::bind_method(D_METHOD("set_impact_vfx_capacity", "capacity"), &AstraVfxPool3D::set_impact_vfx_capacity);
	ClassDB::bind_method(D_METHOD("get_impact_vfx_capacity"), &AstraVfxPool3D::get_impact_vfx_capacity);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "impact_vfx_capacity"), "set_impact_vfx_capacity", "get_impact_vfx_capacity");

	ClassDB::bind_method(D_METHOD("spawn_bullet_decal", "pos", "normal"), &AstraVfxPool3D::spawn_bullet_decal);
	ClassDB::bind_method(D_METHOD("spawn_blood_decal", "pos", "normal"), &AstraVfxPool3D::spawn_blood_decal);
	ClassDB::bind_method(D_METHOD("spawn_impact_vfx", "pos", "normal"), &AstraVfxPool3D::spawn_impact_vfx);
}
