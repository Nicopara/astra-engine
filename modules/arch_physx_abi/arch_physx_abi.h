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

struct ArchRayQuery {
	ArchVec3 origin;
	ArchVec3 direction;
	float max_distance;
	uint32_t collision_mask;
	int32_t exclude_body;
	uint32_t flags;
};

struct ArchRayHitResult {
	uint32_t flags;
	int32_t body;
	float distance;
	ArchVec3 position;
	ArchVec3 normal;
};

struct ArchGodotRayHit {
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

struct ArchJointDriveCmd {
	int32_t joint;
	uint32_t enabled;
	ArchQuat target_relative_rotation;
	float stiffness;
	float damping;
	float torque_limit;
};

struct ArchBodyStateSnapshot {
	int32_t body;
	uint32_t flags;
	ArchVec3 position;
	ArchQuat rotation;
	ArchVec3 linear_velocity;
	ArchVec3 angular_velocity;
};

struct ArchArticulationLinkDesc {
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
static_assert(sizeof(ArchRayQuery) == 40, "ArchRayQuery size mismatch");
static_assert(sizeof(ArchRayHitResult) == 36, "ArchRayHitResult size mismatch");
static_assert(sizeof(ArchGodotRayHit) == 60, "ArchGodotRayHit size mismatch");
static_assert(sizeof(ArchJointDriveCmd) == 36, "ArchJointDriveCmd size mismatch");
static_assert(sizeof(ArchBodyStateSnapshot) == 60, "ArchBodyStateSnapshot size mismatch");
static_assert(sizeof(ArchArticulationLinkDesc) == 192, "ArchArticulationLinkDesc size mismatch");

// Exported C ABI functions consumed by C# HAL via NativeLibrary.GetMainProgramHandle().
ARCH_ABI_EXPORT uint32_t arch_physx_abi_version();

ARCH_ABI_EXPORT int32_t arch_physx_raycast_batch(
		uint64_t space_rid_u64,
		const ArchRayQuery *queries,
		ArchRayHitResult *results,
		int32_t count);

ARCH_ABI_EXPORT int32_t arch_physx_raycast_batch_ex(
		uint64_t space_rid_u64,
		const ArchRayQuery *queries,
		const uint64_t *exclude_rids,
		ArchRayHitResult *results,
		uint64_t *out_hit_rids,
		int32_t count);

ARCH_ABI_EXPORT int32_t arch_physx_raycast_batch_godot(
		uint64_t space_rid_u64,
		const ArchRayQuery *queries,
		const uint64_t *per_ray_exclude_rids,
		const uint64_t *shared_exclude_rids,
		int32_t shared_exclude_count,
		ArchGodotRayHit *results,
		int32_t count);

ARCH_ABI_EXPORT int32_t arch_physx_sync_and_drive_bodies(
		const uint64_t *body_rids,
		const int32_t *body_handles,
		ArchBodyStateSnapshot *out_states,
		int32_t body_count,
		const uint64_t *joint_rids,
		const ArchJointDriveCmd *cmds,
		int32_t joint_count,
		float delta_seconds);

ARCH_ABI_EXPORT int32_t arch_physx_articulation_create(
		uint64_t space_rid_u64,
		int32_t max_links,
		uint32_t disable_self_collision);

ARCH_ABI_EXPORT int32_t arch_physx_articulation_add_capsule_link(
		int32_t art_handle,
		int32_t parent_link_handle,
		const ArchArticulationLinkDesc *desc);

ARCH_ABI_EXPORT int32_t arch_physx_articulation_add_to_scene(
		int32_t art_handle,
		uint64_t space_rid_u64);

ARCH_ABI_EXPORT int32_t arch_physx_articulation_destroy(int32_t art_handle);

ARCH_ABI_EXPORT int32_t arch_physx_articulation_sync_and_drive(
		int32_t art_handle,
		const int32_t *link_handles,
		ArchBodyStateSnapshot *out_states,
		int32_t link_count,
		const ArchJointDriveCmd *cmds,
		int32_t joint_count);

ARCH_ABI_EXPORT int32_t arch_physx_articulation_apply_force_or_impulse(
		int32_t link_handle,
		int32_t op_kind,
		float x,
		float y,
		float z);

ARCH_ABI_EXPORT int32_t arch_physx_articulation_teleport_root(
		int32_t art_handle,
		ArchVec3 pos,
		ArchQuat rot,
		int32_t reset_velocities);

ARCH_ABI_EXPORT int32_t arch_physx_articulation_set_link_severed(
		int32_t link_handle,
		int32_t severed);

void arch_physx_abi_shutdown();
