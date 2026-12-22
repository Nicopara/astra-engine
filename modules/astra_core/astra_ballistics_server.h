#pragma once

#include "core/object/object.h"
#include "core/templates/local_vector.h"
#include "core/variant/typed_array.h"

#include <cstdint>

class AstraBallisticsServer : public Object {
	GDCLASS(AstraBallisticsServer, Object);

public:
	struct Projectile {
		int64_t sx = 0;
		int64_t sy = 0;
		int64_t sz = 0;
		double lx = 0.0;
		double ly = 0.0;
		double lz = 0.0;
		Vector3 velocity;
		float caliber_meters = 0.00762f;
		float drag_coefficient = 0.25f;
		float gravity = 9.81f;
		bool alive = false;
		uint32_t user_data = 0;
	};

private:
	static AstraBallisticsServer *singleton;

	LocalVector<Projectile> pool;
	int capacity = 1024;
	double sector_size_meters = 128.0;
	// MultiMesh transforms of the last step, kept between steps: resized only when the pool size
	// changes, so a step allocates nothing in the steady state.
	Vector<float> mm_buffer;
	// Instances the last step wrote to mm_buffer; those past the new visible count are zeroed.
	int mm_written = 0;
	uint64_t mm_buffer_resizes = 0;

	static void _normalize_axis(int64_t &r_sector, double &r_local, double p_sector_size);

protected:
	static void _bind_methods();

public:
	static AstraBallisticsServer *get_singleton() { return singleton; }

	AstraBallisticsServer();
	~AstraBallisticsServer();

	void configure(int p_capacity = 1024, double p_sector_size_meters = 128.0);
	void clear();
	int get_alive_count() const;
	// Times the transform buffer was resized (C++ only; tests check that steady steps don't).
	uint64_t get_render_buffer_resize_count() const { return mm_buffer_resizes; }

	int add_projectile(
			const Vector3i &p_sector,
			const Vector3 &p_local_pos,
			const Vector3 &p_velocity,
			float p_caliber_meters = 0.00762f,
			float p_drag_coefficient = 0.25f,
			float p_gravity = 9.81f,
			uint32_t p_user_data = 0);

	TypedArray<Dictionary> step_with_raycasts(
			const RID &p_space_rid,
			double p_delta,
			const Vector3i &p_origin_sector,
			uint32_t p_collision_mask = UINT32_MAX,
			const RID &p_multimesh_rid = RID(),
			float p_visual_scale = 1.0f,
			bool p_use_gravity_server = true);
};
