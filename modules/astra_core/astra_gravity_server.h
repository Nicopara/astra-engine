#pragma once

#include "core/math/basis.h"
#include "core/math/transform_3d.h"
#include "core/object/object.h"
#include "core/templates/local_vector.h"
#include "core/variant/binder_common.h"

#include <cstdint>

class AstraGravityServer : public Object {
	GDCLASS(AstraGravityServer, Object);

private:
	struct PlanetSource {
		uint64_t id = 0;
		Vector3 center;
		float surface_radius = 100.0f;
		float surface_gravity = 9.81f;
		float soi_radius = 250.0f;
		int priority = 0;
		int falloff_mode = 0;
	};

	struct BoxSource {
		uint64_t id = 0;
		Transform3D inv_transform;
		Basis world_basis;
		Vector3 half_extents;
		Vector3 local_gravity;
		int priority = 10;
	};

	struct CapsuleSource {
		uint64_t id = 0;
		Vector3 center;
		Vector3 axis_y;
		float half_length = 10.0f;
		float radius = 10.0f;
		float surface_gravity = 9.81f;
		float soi_radius = 25.0f;
		int priority = 0;
		int falloff_mode = 0;
	};

	struct DiskSource {
		uint64_t id = 0;
		Vector3 center;
		Basis world_basis;
		float disk_radius = 50.0f;
		float half_thickness = 5.0f;
		float surface_gravity = 9.81f;
		float soi_radius = 12.5f;
		int priority = 0;
		int falloff_mode = 0;
	};

	struct TorusSource {
		uint64_t id = 0;
		Vector3 center;
		Basis world_basis;
		float major_radius = 50.0f;
		float minor_radius = 10.0f;
		float surface_gravity = 9.81f;
		float soi_radius = 25.0f;
		int priority = 0;
		int falloff_mode = 0;
	};

	struct HollowShellSource {
		uint64_t id = 0;
		Vector3 center;
		float inner_radius = 100.0f;
		float surface_gravity = 9.81f;
		int priority = 0;
		int falloff_mode = 0;
	};

	static AstraGravityServer *singleton;

	Vector3 default_gravity = Vector3(0.0f, -9.81f, 0.0f);
	LocalVector<PlanetSource> planets;
	LocalVector<BoxSource> boxes;
	LocalVector<CapsuleSource> capsules;
	LocalVector<DiskSource> disks;
	LocalVector<TorusSource> tori;
	LocalVector<HollowShellSource> hollow_shells;
	uint64_t next_handle = 1;

	static float compute_falloff(float p_dist, float p_surface_r, float p_soi_r, float p_surface_g, int p_falloff_mode);

protected:
	static void _bind_methods();

public:
	enum FalloffMode {
		FALLOFF_INVERSE_SQUARE = 0,
		FALLOFF_CONSTANT_INSIDE_SOI = 1,
		FALLOFF_LINEAR = 2,
	};

	static AstraGravityServer *get_singleton() { return singleton; }

	AstraGravityServer();
	~AstraGravityServer();

	void set_default_gravity(const Vector3 &p_gravity) { default_gravity = p_gravity; }
	Vector3 get_default_gravity() const { return default_gravity; }

	uint64_t register_planet(
			const Vector3 &p_center,
			float p_surface_radius,
			float p_surface_gravity = 9.81f,
			float p_soi_radius = 0.0f,
			int p_priority = 0,
			int p_falloff_mode = 0);
	void update_planet_center(uint64_t p_handle, const Vector3 &p_center);
	void set_planet_falloff_mode(uint64_t p_handle, int p_falloff_mode);
	int get_planet_falloff_mode(uint64_t p_handle) const;

	uint64_t register_gravity_box(
			const Transform3D &p_transform,
			const Vector3 &p_half_extents,
			const Vector3 &p_local_gravity = Vector3(0.0f, -9.81f, 0.0f),
			int p_priority = 10);
	void update_gravity_box_transform(uint64_t p_handle, const Transform3D &p_transform);

	uint64_t register_gravity_capsule(
			const Transform3D &p_transform,
			float p_half_length,
			float p_radius,
			float p_surface_gravity = 9.81f,
			float p_soi_radius = 0.0f,
			int p_priority = 0,
			int p_falloff_mode = 0);

	uint64_t register_gravity_disk(
			const Transform3D &p_transform,
			float p_disk_radius,
			float p_half_thickness,
			float p_surface_gravity = 9.81f,
			float p_soi_radius = 0.0f,
			int p_priority = 0,
			int p_falloff_mode = 0);

	uint64_t register_gravity_torus(
			const Transform3D &p_transform,
			float p_major_radius,
			float p_minor_radius,
			float p_surface_gravity = 9.81f,
			float p_soi_radius = 0.0f,
			int p_priority = 0,
			int p_falloff_mode = 0);

	uint64_t register_gravity_hollow_shell(
			const Vector3 &p_center,
			float p_inner_radius,
			float p_surface_gravity = 9.81f,
			int p_priority = 0,
			int p_falloff_mode = 0);

	void update_gravity_source_transform(uint64_t p_handle, const Transform3D &p_transform);
	void update_gravity_source_center(uint64_t p_handle, const Vector3 &p_center);

	bool unregister_gravity_source(uint64_t p_handle);
	void clear_all();
	int get_source_count() const {
		return (int)(planets.size() + boxes.size() + capsules.size() + disks.size() + tori.size() + hollow_shells.size());
	}

	Vector3 get_gravity(const Vector3 &p_position) const;
	Vector3 get_up(const Vector3 &p_position) const;
	Basis get_surface_basis(const Vector3 &p_position, const Vector3 &p_forward_hint = Vector3(0.0f, 0.0f, -1.0f)) const;
	PackedVector3Array get_gravity_batch(const PackedVector3Array &p_positions) const;
};

VARIANT_ENUM_CAST(AstraGravityServer::FalloffMode);
