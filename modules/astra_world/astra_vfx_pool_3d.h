#pragma once

#include "core/templates/local_vector.h"
#include "scene/3d/node_3d.h"
#include "scene/resources/packed_scene.h"

class AstraVfxPool3D : public Node3D {
	GDCLASS(AstraVfxPool3D, Node3D);

private:
	struct RingPool {
		LocalVector<Node3D *> nodes;
		int cursor = 0;

		void init(Node3D *p_parent, const Ref<PackedScene> &p_prefab, int p_capacity);
		Node3D *acquire(const Vector3 &p_pos, const Basis &p_basis);
	};

	Ref<PackedScene> bullet_decal_prefab;
	int bullet_decal_capacity = 128;
	Ref<PackedScene> blood_decal_prefab;
	int blood_decal_capacity = 96;
	Ref<PackedScene> impact_vfx_prefab;
	int impact_vfx_capacity = 48;

	RingPool bullet_pool;
	RingPool blood_pool;
	RingPool impact_pool;

	static Basis _basis_from_normal(const Vector3 &p_normal);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_bullet_decal_prefab(const Ref<PackedScene> &p_scene) { bullet_decal_prefab = p_scene; }
	Ref<PackedScene> get_bullet_decal_prefab() const { return bullet_decal_prefab; }
	void set_bullet_decal_capacity(int p_cap) { bullet_decal_capacity = MAX(0, p_cap); }
	int get_bullet_decal_capacity() const { return bullet_decal_capacity; }

	void set_blood_decal_prefab(const Ref<PackedScene> &p_scene) { blood_decal_prefab = p_scene; }
	Ref<PackedScene> get_blood_decal_prefab() const { return blood_decal_prefab; }
	void set_blood_decal_capacity(int p_cap) { blood_decal_capacity = MAX(0, p_cap); }
	int get_blood_decal_capacity() const { return blood_decal_capacity; }

	void set_impact_vfx_prefab(const Ref<PackedScene> &p_scene) { impact_vfx_prefab = p_scene; }
	Ref<PackedScene> get_impact_vfx_prefab() const { return impact_vfx_prefab; }
	void set_impact_vfx_capacity(int p_cap) { impact_vfx_capacity = MAX(0, p_cap); }
	int get_impact_vfx_capacity() const { return impact_vfx_capacity; }

	Node3D *spawn_bullet_decal(const Vector3 &p_pos, const Vector3 &p_normal);
	Node3D *spawn_blood_decal(const Vector3 &p_pos, const Vector3 &p_normal);
	Node3D *spawn_impact_vfx(const Vector3 &p_pos, const Vector3 &p_normal);
};
