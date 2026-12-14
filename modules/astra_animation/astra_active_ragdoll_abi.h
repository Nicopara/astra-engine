#pragma once

#include <cstdint>

#if defined(_WIN32)
#define ASTRA_ACTIVE_RAGDOLL_EXPORT extern "C" __declspec(dllexport)
#else
#define ASTRA_ACTIVE_RAGDOLL_EXPORT extern "C" __attribute__((visibility("default")))
#endif

#pragma pack(push, 4)

// Rest properties of one joint of an active ragdoll. Limits are radians for the
// twist, first swing and second swing axis. A zero-width range means the axis is
// locked; a locked axis is never braked.
struct AstraActiveRagdollJointDesc {
	float stiffness;
	float damping;
	float torque_limit;
	float lower_limit[3];
	float upper_limit[3];
};

// Measured state of one joint: the rotation of the child link relative to its
// parent in the joint frame, and its angular velocity relative to the parent in
// the same frame.
struct AstraActiveRagdollJointState {
	float rotation[4]; // x, y, z, w
	float angular_velocity[3]; // radians per second
};

// What the pose passes ask of one joint.
struct AstraActiveRagdollCommand {
	float target_rotation[4]; // x, y, z, w; zero means the rest pose
	float stiffness_scale;
	float damping_scale;
};

// Drive handed to the physics articulation. Same layout as the joint drive
// command of the PhysX ABI, so callers pass the buffer on without repacking.
struct AstraActiveRagdollDrive {
	int32_t joint;
	uint32_t enabled;
	float target_rotation[4]; // x, y, z, w
	float stiffness;
	float damping;
	float torque_limit;
};

// Balance pass settings for one character. Forces are in newtons and torques in
// newton metres.
struct AstraActiveRagdollBalanceSettings {
	float rest_height; // pelvis height to hold, in metres
	float height_stiffness; // upward force per metre of sag below the rest height
	float height_damping; // upward force per metre per second of fall
	float max_support_force;
	float upright_stiffness; // torque per radian of torso tilt
	float upright_damping; // torque per radian per second of tumble
	float max_upright_torque;
	float horizontal_damping; // force against sideways drift while supported, per metre per second
	float max_horizontal_force;
};

// What the balance pass needs to know about a character: its pelvis and its torso, in world space.
struct AstraActiveRagdollBalanceState {
	float position[3];
	float rotation[4]; // x, y, z, w
	float linear_velocity[3];
	float angular_velocity[3];
	float torso_rotation[4]; // x, y, z, w
	float torso_angular_velocity[3];
};

struct AstraActiveRagdollBalanceOutput {
	float force[3]; // to apply to the pelvis
	float torque[3]; // to apply to the torso
};

#pragma pack(pop)



static_assert(sizeof(AstraActiveRagdollJointDesc) == 36, "AstraActiveRagdollJointDesc size mismatch");
static_assert(sizeof(AstraActiveRagdollJointState) == 28, "AstraActiveRagdollJointState size mismatch");
static_assert(sizeof(AstraActiveRagdollCommand) == 24, "AstraActiveRagdollCommand size mismatch");
static_assert(sizeof(AstraActiveRagdollDrive) == 36, "AstraActiveRagdollDrive size mismatch");
static_assert(sizeof(AstraActiveRagdollBalanceSettings) == 36, "AstraActiveRagdollBalanceSettings size mismatch");
static_assert(sizeof(AstraActiveRagdollBalanceState) == 80, "AstraActiveRagdollBalanceState size mismatch");
static_assert(sizeof(AstraActiveRagdollBalanceOutput) == 24, "AstraActiveRagdollBalanceOutput size mismatch");

ASTRA_ACTIVE_RAGDOLL_EXPORT uint32_t astra_active_ragdoll_abi_version();

// Actuation pass of the active ragdoll. Turns what the pose passes ask of each
// joint into a drive for the articulation, and adds a brake torque on any axis
// that is moving toward its limit.
//
//   joints            [count] rest properties
//   ids               [count] child link handles, copied into the drives
//   states            [count] measured joint states
//   commands          [count] or null to hold the rest pose
//   out_drives        [count] drives, one per joint
//   out_brake_torque  [count * 3] brake torque in the joint frame, in newton metres
//
// Returns 0 on success, 1 for null buffers or a negative count, and 2 when an
// input was not a finite number; such a joint gets a disabled drive and no brake.
ASTRA_ACTIVE_RAGDOLL_EXPORT int32_t astra_active_ragdoll_actuate(
		const AstraActiveRagdollJointDesc *joints,
		const int32_t *ids,
		const AstraActiveRagdollJointState *states,
		const AstraActiveRagdollCommand *commands,
		int32_t count,
		AstraActiveRagdollDrive *out_drives,
		float *out_brake_torque);
// Balance pass of the active ragdoll. Keeps a standing character on its feet:
//
//   - an upward force on the pelvis that rises with the sag below the rest height
//     and fades with how far the torso is tipped, so a fallen body is not lifted;
//   - while supported, a force against sideways drift, which stands in for the
//     friction of planted feet;
//   - a torque on the torso that turns it upright and damps its tumble.
//   - nothing at all once the torso is tipped past 60 degrees: a character that is
//     down stays down until the game stands it up.
//
// Returns 0 on success, 1 for null pointers and 2 for an input that is not a
// finite number, in which case the output is zero.
ASTRA_ACTIVE_RAGDOLL_EXPORT int32_t astra_active_ragdoll_stabilize(
		const AstraActiveRagdollBalanceSettings *settings,
		const AstraActiveRagdollBalanceState *state,
		AstraActiveRagdollBalanceOutput *out);
