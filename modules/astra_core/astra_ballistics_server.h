#pragma once

#include "core/object/object.h"
#include "core/templates/local_vector.h"
#include "core/templates/vector.h"

#include "modules/modules_enabled.gen.h"

#include <cstdint>

#ifdef MODULE_ASTRA_PHYSX_ABI_ENABLED
#include "../astra_physx_abi/astra_physx_abi.h"
#endif

class AstraBallisticsStepResult;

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

	// One swept segment per live projectile for the current step.
	struct Segment {
		uint32_t pool_index = 0;
		Vector3 start;
		Vector3 end;
		float length = 0.0f;
		bool hit = false;
		Vector3 hit_position;
		Vector3 hit_normal;
	};

	LocalVector<Projectile> pool;
	int capacity = 1024;
	double sector_size_meters = 128.0;

	// Reusable per-step buffers, reserved once in configure(): no per-step or
	// per-impact allocation once warmed.
	LocalVector<Segment> segments;
	Vector<float> mm_buf;
	Vector<float> mm_upload_buf; // Sized to the target MultiMesh, not the projectile pool.
#ifdef MODULE_ASTRA_PHYSX_ABI_ENABLED
	LocalVector<AstraRayQuery> ray_queries;
	LocalVector<AstraRayHitResult> ray_results;
#endif

	// Bounded pool of reusable step results, handed out as Refs. Once a caller
	// releases its result (reference count back to 1, the pool is the only
	// owner) the next step refills the same object in place instead of
	// allocating a new one; beyond the bound a fresh, unretained result is
	// handed out, so the pool never grows and a caller-held result is never
	// mutated. See _acquire_step_result.
	LocalVector<Ref<AstraBallisticsStepResult>> result_pool;
	static constexpr int RESULT_POOL_MAX = 4;

	bool force_generic_raycasts = false;
	String last_step_backend = "none";

	static void _normalize_axis(int64_t &r_sector, double &r_local, double p_sector_size);
	bool _physx_batch_available() const;
	Ref<AstraBallisticsStepResult> _acquire_step_result();

protected:
	static void _bind_methods();

public:
	static AstraBallisticsServer *get_singleton() { return singleton; }

	AstraBallisticsServer();
	~AstraBallisticsServer();

	void configure(int p_capacity = 1024, double p_sector_size_meters = 128.0);
	void clear();
	int get_alive_count() const;

	int add_projectile(
			const Vector3i &p_sector,
			const Vector3 &p_local_pos,
			const Vector3 &p_velocity,
			float p_caliber_meters = 0.00762f,
			float p_drag_coefficient = 0.25f,
			float p_gravity = 9.81f,
			uint32_t p_user_data = 0);

	Ref<AstraBallisticsStepResult> step_with_raycasts(
			const RID &p_space_rid,
			double p_delta,
			const Vector3i &p_origin_sector,
			uint32_t p_collision_mask = UINT32_MAX,
			const RID &p_multimesh_rid = RID(),
			float p_visual_scale = 1.0f,
			bool p_use_gravity_server = true);

	void set_force_generic_raycasts(bool p_force) { force_generic_raycasts = p_force; }
	bool get_force_generic_raycasts() const { return force_generic_raycasts; }
	String get_last_step_backend() const { return last_step_backend; }
};
