#pragma once

#include <cstdint>

#if defined(_WIN32)
#define ARCH_ABI_EXPORT extern "C" __declspec(dllexport)
#else
#define ARCH_ABI_EXPORT extern "C" __attribute__((visibility("default")))
#endif

#pragma pack(push, 4)

struct ArchVec3 {
	float x;
	float y;
	float z;
};

struct ArchQuat {
	float x;
	float y;
	float z;
	float w;
};

struct AstraRayQuery {
	ArchVec3 origin;
	ArchVec3 direction;
	float max_distance;
	uint32_t collision_mask;
	int32_t exclude_body;
	uint32_t flags;
};

struct AstraRayHitResult {
	uint32_t flags;
	int32_t body;
	float distance;
	ArchVec3 position;
	ArchVec3 normal;
};

struct AstraGodotRayHit {
	uint32_t flags;
	int32_t body;
	float distance;
	ArchVec3 position;
	ArchVec3 normal;
	uint64_t hit_rid;
	uint64_t collider_id;
	int32_t shape_idx;
	int32_t face_index;
};

struct AstraJointDriveCmd {
	int32_t joint;
	uint32_t enabled;
	ArchQuat target_relative_rotation;
	float stiffness;
	float damping;
	float torque_limit;
};

struct AstraBodyStateSnapshot {
	int32_t body;
	uint32_t flags;
	ArchVec3 position;
	ArchQuat rotation;
	ArchVec3 linear_velocity;
	ArchVec3 angular_velocity;
};

struct AstraArticulationLinkDesc {
	uint32_t mode;
	uint32_t collision_layer;
	uint32_t collision_mask;
	float mass;
	float friction;
	float restitution;
	float linear_damping;
	float angular_damping;
	float capsule_radius;
	float capsule_height;
	ArchVec3 position;
	ArchQuat rotation;
	ArchVec3 shape_offset;
	ArchQuat shape_rotation;
	ArchVec3 parent_anchor;
	ArchQuat parent_frame_rotation;
	ArchVec3 child_anchor;
	ArchQuat child_frame_rotation;
	ArchVec3 angular_lower_limit_radians;
	ArchVec3 angular_upper_limit_radians;
	float stiffness;
	float damping;
	float torque_limit;
	uint32_t flags;
};

#pragma pack(pop)

static_assert(sizeof(ArchVec3) == 12, "ArchVec3 size mismatch");
static_assert(sizeof(ArchQuat) == 16, "ArchQuat size mismatch");
static_assert(sizeof(AstraRayQuery) == 40, "AstraRayQuery size mismatch");
static_assert(sizeof(AstraRayHitResult) == 36, "AstraRayHitResult size mismatch");
static_assert(sizeof(AstraGodotRayHit) == 60, "AstraGodotRayHit size mismatch");
static_assert(sizeof(AstraJointDriveCmd) == 36, "AstraJointDriveCmd size mismatch");
static_assert(sizeof(AstraBodyStateSnapshot) == 60, "AstraBodyStateSnapshot size mismatch");
static_assert(sizeof(AstraArticulationLinkDesc) == 192, "AstraArticulationLinkDesc size mismatch");

// AstraRayQuery::flags. A ray tests static bodies only with INCLUDE_HEIGHTFIELDS or INCLUDE_SDF_VOLUMES set, and
// moving bodies only with INCLUDE_DYNAMIC_BODIES, so a query with flags = 0 hits nothing.
constexpr uint32_t ASTRA_RAY_INCLUDE_HEIGHTFIELDS = 1u << 0;
constexpr uint32_t ASTRA_RAY_INCLUDE_SDF_VOLUMES = 1u << 1;
constexpr uint32_t ASTRA_RAY_INCLUDE_DYNAMIC_BODIES = 1u << 2;
constexpr uint32_t ASTRA_RAY_COLLIDE_WITH_AREAS = 1u << 3;
constexpr uint32_t ASTRA_RAY_HIT_FROM_INSIDE = 1u << 4;
constexpr uint32_t ASTRA_RAY_HIT_BACK_FACES = 1u << 5;

// Exported C ABI functions consumed by C# HAL via NativeLibrary.GetMainProgramHandle().
//
// Threads: every call below that touches PhysX runs on the physics server thread and returns once it has run
// (GodotPhysXServer3D::run_on_physics_thread with p_wait = true), so results are complete on return, whatever the
// calling thread. The cost depends on the caller:
// - the physics thread, or the main thread during physics process (or always, when physics doesn't run on its own
//   thread): the call runs at once;
// - any other thread: the call is queued and the caller blocks until the physics server thread reaches it. With
//   physics on its own thread that waits for the step in progress. Without it, the queue runs only when the main
//   thread next calls the physics server, so a worker thread that the main thread is waiting on must not call these:
//   it would never return. Batch the rays and make one call from the main thread instead.
ARCH_ABI_EXPORT uint32_t astra_physx_abi_version();

// Cooks a triangle mesh for a concave shape, on the calling thread, which may be any thread: it does not go through
// the physics server thread (unlike the calls described above). faces_xyz is vertex_count * 3 floats, three vertices per
// triangle, Godot winding, as ConcavePolygonShape3D faces. It writes the cooked bytes into out and returns their size.
// When the size is more than out_capacity it writes nothing and returns the size (call again with a bigger buffer).
// Returns -1 when cooking fails. Pass the bytes to shape_set_data as {"faces", "backface_collision", "cooked"}: the
// shape then loads them instead of cooking on the thread that sets the data. The collision is the same as when the
// faces are cooked there.
ARCH_ABI_EXPORT int32_t astra_physx_cook_triangle_mesh(const float *faces_xyz, int32_t vertex_count, int32_t backface_collision, uint8_t *out, int32_t out_capacity);

ARCH_ABI_EXPORT int32_t astra_physx_raycast_batch(
		uint64_t space_rid_u64,
		const AstraRayQuery *queries,
		AstraRayHitResult *results,
		int32_t count);

ARCH_ABI_EXPORT int32_t astra_physx_raycast_batch_ex(
		uint64_t space_rid_u64,
		const AstraRayQuery *queries,
		const uint64_t *exclude_rids,
		AstraRayHitResult *results,
		uint64_t *out_hit_rids,
		int32_t count);

ARCH_ABI_EXPORT int32_t astra_physx_raycast_batch_godot(
		uint64_t space_rid_u64,
		const AstraRayQuery *queries,
		const uint64_t *per_ray_exclude_rids,
		const uint64_t *shared_exclude_rids,
		int32_t shared_exclude_count,
		AstraGodotRayHit *results,
		int32_t count);

ARCH_ABI_EXPORT int32_t astra_physx_sync_and_drive_bodies(
		const uint64_t *body_rids,
		const int32_t *body_handles,
		AstraBodyStateSnapshot *out_states,
		int32_t body_count,
		const uint64_t *joint_rids,
		const AstraJointDriveCmd *cmds,
		int32_t joint_count,
		float delta_seconds);

ARCH_ABI_EXPORT int32_t astra_physx_articulation_create(
		uint64_t space_rid_u64,
		int32_t max_links,
		uint32_t disable_self_collision);

ARCH_ABI_EXPORT int32_t astra_physx_articulation_add_capsule_link(
		int32_t art_handle,
		int32_t parent_link_handle,
		const AstraArticulationLinkDesc *desc);

ARCH_ABI_EXPORT int32_t astra_physx_articulation_add_to_scene(
		int32_t art_handle,
		uint64_t space_rid_u64);

ARCH_ABI_EXPORT int32_t astra_physx_articulation_destroy(int32_t art_handle);

ARCH_ABI_EXPORT int32_t astra_physx_articulation_sync_and_drive(
		int32_t art_handle,
		const int32_t *link_handles,
		AstraBodyStateSnapshot *out_states,
		int32_t link_count,
		const AstraJointDriveCmd *cmds,
		int32_t joint_count);

ARCH_ABI_EXPORT int32_t astra_physx_articulation_apply_force_or_impulse(
		int32_t link_handle,
		int32_t op_kind,
		float x,
		float y,
		float z);

ARCH_ABI_EXPORT int32_t astra_physx_articulation_teleport_root(
		int32_t art_handle,
		ArchVec3 pos,
		ArchQuat rot,
		int32_t reset_velocities);

// Astra: the Godot body RID of a link (0 when the link has none). The body adopts the link as its actor.
ARCH_ABI_EXPORT uint64_t astra_physx_articulation_link_body_rid(int32_t link_handle);

ARCH_ABI_EXPORT int32_t astra_physx_articulation_set_link_severed(
		int32_t link_handle,
		int32_t severed);

// Astra: extra inertia on the axes of a link's inbound joint, in kg*m^2. Without it the solver cannot hold a light
// link under a heavy chain (a foot under a body), and the joint sags under its drive. Returns 0 on success.
ARCH_ABI_EXPORT int32_t astra_physx_articulation_set_link_armature(
		int32_t link_handle,
		float armature);

void astra_physx_abi_shutdown();
