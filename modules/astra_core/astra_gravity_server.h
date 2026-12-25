#pragma once

#include "core/math/basis.h"
#include "core/math/transform_3d.h"
#include "core/object/object.h"
#include "core/templates/local_vector.h"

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

	static AstraGravityServer *singleton;

	Vector3 default_gravity = Vector3(0.0f, -9.81f, 0.0f);
	LocalVector<PlanetSource> planets;
	LocalVector<BoxSource> boxes;
	uint64_t next_handle = 1;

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

	bool unregister_gravity_source(uint64_t p_handle);
	void clear_all();
	int get_source_count() const { return (int)(planets.size() + boxes.size()); }

	Vector3 get_gravity(const Vector3 &p_position) const;
	Vector3 get_up(const Vector3 &p_position) const;
	Basis get_surface_basis(const Vector3 &p_position, const Vector3 &p_forward_hint = Vector3(0.0f, 0.0f, -1.0f)) const;
	PackedVector3Array get_gravity_batch(const PackedVector3Array &p_positions) const;
};

VARIANT_ENUM_CAST(AstraGravityServer::FalloffMode);
