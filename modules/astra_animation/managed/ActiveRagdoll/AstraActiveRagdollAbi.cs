using System;
using System.Runtime.InteropServices;
using Vector3 = System.Numerics.Vector3;
using Quaternion = System.Numerics.Quaternion;

namespace Astra.Animation;

/// <summary>Rest properties of one joint of an active ragdoll. Limits are radians for the twist, first swing and second swing axis; equal bounds lock the axis.</summary>
[StructLayout(LayoutKind.Sequential, Pack = 4)]
public struct AstraRagdollJoint
{
    public float Stiffness;
    public float Damping;
    public float TorqueLimit;
    public Vector3 LowerLimit;
    public Vector3 UpperLimit;

    public AstraRagdollJoint(float stiffness, float damping, float torqueLimit, Vector3 lowerLimit, Vector3 upperLimit)
    {
        Stiffness = stiffness;
        Damping = damping;
        TorqueLimit = torqueLimit;
        LowerLimit = lowerLimit;
        UpperLimit = upperLimit;
    }
}

/// <summary>Measured state of one joint: the child link's rotation relative to its parent in the joint frame, and its angular velocity relative to the parent in the same frame.</summary>
[StructLayout(LayoutKind.Sequential, Pack = 4)]
public struct AstraRagdollJointState
{
    public Quaternion Rotation;
    public Vector3 AngularVelocity;

    public AstraRagdollJointState(Quaternion rotation, Vector3 angularVelocity)
    {
        Rotation = rotation;
        AngularVelocity = angularVelocity;
    }

    public static AstraRagdollJointState Rest => new(Quaternion.Identity, Vector3.Zero);
}

/// <summary>What the pose passes ask of one joint: a target rotation and how hard to pull toward it.</summary>
[StructLayout(LayoutKind.Sequential, Pack = 4)]
public struct AstraRagdollJointCommand
{
    public Quaternion TargetRotation;
    public float StiffnessScale;
    public float DampingScale;

    public AstraRagdollJointCommand(Quaternion targetRotation, float stiffnessScale, float dampingScale)
    {
        TargetRotation = targetRotation;
        StiffnessScale = stiffnessScale;
        DampingScale = dampingScale;
    }

    /// <summary>Hold the rest pose at the joint's rest strength.</summary>
    public static AstraRagdollJointCommand Hold => new(Quaternion.Identity, 1f, 1f);
}

/// <summary>A drive for the physics articulation. Same layout as the joint drive command of the PhysX ABI.</summary>
[StructLayout(LayoutKind.Sequential, Pack = 4)]
public struct AstraRagdollDrive
{
    public int Joint;
    public uint Enabled;
    public Quaternion TargetRotation;
    public float Stiffness;
    public float Damping;
    public float TorqueLimit;
}

/// <summary>
/// Balance settings for one character: how hard to hold the pelvis at its rest height, to keep the
/// torso upright and to resist sideways drift. Forces are in newtons and torques in newton metres.
/// </summary>
[StructLayout(LayoutKind.Sequential, Pack = 4)]
public record struct AstraRagdollBalance
{
    /// <summary>Pelvis height to hold, in metres.</summary>
    public float RestHeight;

    /// <summary>Upward force per metre of sag below the rest height.</summary>
    public float HeightStiffness;

    /// <summary>Upward force per metre per second of fall.</summary>
    public float HeightDamping;

    public float MaxSupportForce;

    /// <summary>Torque per radian of torso tilt.</summary>
    public float UprightStiffness;

    /// <summary>Torque per radian per second of tumble.</summary>
    public float UprightDamping;

    public float MaxUprightTorque;

    /// <summary>Force against sideways drift while supported, per metre per second.</summary>
    public float HorizontalDamping;

    public float MaxHorizontalForce;

    /// <summary>Settings for a standing character of about 65 kg. <see cref="RestHeight"/> is the world height of the pelvis.</summary>
    public static AstraRagdollBalance Standing => new()
    {
        RestHeight = 0.98f,
        HeightStiffness = 4000f,
        HeightDamping = 400f,
        MaxSupportForce = 500f,
        UprightStiffness = 1500f,
        UprightDamping = 200f,
        MaxUprightTorque = 600f,
        HorizontalDamping = 250f,
        MaxHorizontalForce = 300f,
    };
}

/// <summary>What the balance pass needs to know about a character: its pelvis and its torso, in world space.</summary>
[StructLayout(LayoutKind.Sequential, Pack = 4)]
public record struct AstraRagdollBalanceState
{
    public Vector3 Position;
    public Quaternion Rotation;
    public Vector3 LinearVelocity;
    public Vector3 AngularVelocity;
    public Quaternion TorsoRotation;
    public Vector3 TorsoAngularVelocity;

    public AstraRagdollBalanceState()
    {
        Position = default;
        Rotation = Quaternion.Identity;
        LinearVelocity = default;
        AngularVelocity = default;
        TorsoRotation = Quaternion.Identity;
        TorsoAngularVelocity = default;
    }
}

/// <summary>Actuation pass of the active ragdoll, exported by Ad Astra Engine. Turns joint commands into drives and brake torques.</summary>
public static unsafe class AstraActiveRagdollAbi
{
    private static readonly delegate* unmanaged[Cdecl]<uint> VersionNative;
    private static readonly delegate* unmanaged[Cdecl]<AstraRagdollJoint*, int*, AstraRagdollJointState*, AstraRagdollJointCommand*, int, AstraRagdollDrive*, float*, int> ActuateNative;
    private static readonly delegate* unmanaged[Cdecl]<AstraRagdollBalance*, AstraRagdollBalanceState*, void*, int> StabilizeNative;

    public static uint Version { get; }
    public static bool IsAvailable => ActuateNative != null;

    /// <summary>Whether this build also exports the balance pass.</summary>
    public static bool SupportsBalance => StabilizeNative != null;

    /// <summary>Why the native pass is unavailable, or empty when it is available.</summary>
    public static string UnavailableReason { get; private set; } = string.Empty;

    static AstraActiveRagdollAbi()
    {
        if (Environment.GetEnvironmentVariable("ASTRA_DISABLE_ANIMATION_ABI") == "1"
            || sizeof(Vector3) != 12
            || sizeof(Quaternion) != 16
            || sizeof(AstraRagdollJoint) != 36
            || sizeof(AstraRagdollJointState) != 28
            || sizeof(AstraRagdollJointCommand) != 24
            || sizeof(AstraRagdollDrive) != 36
            || sizeof(AstraRagdollBalance) != 36
            || sizeof(AstraRagdollBalanceState) != 80)
        {
            UnavailableReason = "disabled by ASTRA_DISABLE_ANIMATION_ABI, or a struct layout does not match the native ABI";
            return;
        }

        nint executable = NativeLibrary.GetMainProgramHandle();
        if (executable == 0 || !NativeLibrary.TryGetExport(executable, "astra_active_ragdoll_abi_version", out nint version))
        {
            UnavailableReason = "this engine build does not export astra_active_ragdoll_abi_version";
            return;
        }

        Version = ((delegate* unmanaged[Cdecl]<uint>)version)();
        if (Version == 1 && NativeLibrary.TryGetExport(executable, "astra_active_ragdoll_actuate", out nint actuate))
        {
            ActuateNative = (delegate* unmanaged[Cdecl]<AstraRagdollJoint*, int*, AstraRagdollJointState*, AstraRagdollJointCommand*, int, AstraRagdollDrive*, float*, int>)actuate;
            if (NativeLibrary.TryGetExport(executable, "astra_active_ragdoll_stabilize", out nint stabilize))
            {
                StabilizeNative = (delegate* unmanaged[Cdecl]<AstraRagdollBalance*, AstraRagdollBalanceState*, void*, int>)stabilize;
            }
        }
        else
        {
            UnavailableReason = $"active ragdoll ABI version {Version} has no actuation pass";
        }
    }

    /// <summary>
    /// Works out the force to apply to the pelvis and the torque to apply to the torso that keep a
    /// standing character on its feet.
    /// </summary>
    public static AstraAnimationResult Stabilize(in AstraRagdollBalance balance, in AstraRagdollBalanceState state, out Vector3 force, out Vector3 torque)
    {
        force = Vector3.Zero;
        torque = Vector3.Zero;
        if (StabilizeNative == null)
        {
            return AstraAnimationResult.Unavailable;
        }

        float* output = stackalloc float[6];
        fixed (AstraRagdollBalance* balancePointer = &balance)
        fixed (AstraRagdollBalanceState* statePointer = &state)
        {
            int result = StabilizeNative(balancePointer, statePointer, output);
            if (result != 0)
            {
                return result == 1 ? AstraAnimationResult.InvalidArgument : AstraAnimationResult.NonFinitePose;
            }
        }

        force = new Vector3(output[0], output[1], output[2]);
        torque = new Vector3(output[3], output[4], output[5]);
        return AstraAnimationResult.Success;
    }

    /// <summary>
    /// Fills <paramref name="drives"/> and <paramref name="brakeTorque"/> (three floats per joint, joint frame, newton metres)
    /// from the joints' rest properties, measured states and commands. An empty command span holds the rest pose.
    /// </summary>
    public static AstraAnimationResult Actuate(
        ReadOnlySpan<AstraRagdollJoint> joints,
        ReadOnlySpan<int> jointIds,
        ReadOnlySpan<AstraRagdollJointState> states,
        ReadOnlySpan<AstraRagdollJointCommand> commands,
        Span<AstraRagdollDrive> drives,
        Span<float> brakeTorque)
    {
        if (ActuateNative == null)
        {
            return AstraAnimationResult.Unavailable;
        }

        if (jointIds.Length != joints.Length || states.Length != joints.Length || drives.Length < joints.Length
            || brakeTorque.Length < joints.Length * 3 || (!commands.IsEmpty && commands.Length != joints.Length))
        {
            return AstraAnimationResult.InvalidArgument;
        }

        fixed (AstraRagdollJoint* jointPointer = joints)
        fixed (int* idPointer = jointIds)
        fixed (AstraRagdollJointState* statePointer = states)
        fixed (AstraRagdollJointCommand* commandPointer = commands)
        fixed (AstraRagdollDrive* drivePointer = drives)
        fixed (float* brakePointer = brakeTorque)
        {
            int result = ActuateNative(jointPointer, idPointer, statePointer, commandPointer, joints.Length, drivePointer, brakePointer);
            return result switch
            {
                0 => AstraAnimationResult.Success,
                1 => AstraAnimationResult.InvalidArgument,
                2 => AstraAnimationResult.NonFinitePose,
                _ => AstraAnimationResult.NativeError,
            };
        }
    }
}
