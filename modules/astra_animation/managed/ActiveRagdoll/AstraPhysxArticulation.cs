using System;
using System.Runtime.InteropServices;
using Godot;
using Vector3 = System.Numerics.Vector3;
using Quaternion = System.Numerics.Quaternion;

namespace Astra.Animation;

/// <summary>Drive for one joint of a physics articulation, in the layout the PhysX ABI reads.</summary>
[StructLayout(LayoutKind.Sequential, Pack = 4)]
internal struct AstraJointDriveCommand
{
    public int Joint;
    public uint Enabled;
    public Quaternion TargetRotation;
    public float Stiffness;
    public float Damping;
    public float TorqueLimit;
}

/// <summary>State of one articulation link, in the layout the PhysX ABI writes. Rotations and positions are world space.</summary>
[StructLayout(LayoutKind.Sequential, Pack = 4)]
internal struct AstraLinkState
{
    public int Body;
    public uint Flags;
    public Vector3 Position;
    public Quaternion Rotation;
    public Vector3 LinearVelocity;
    public Vector3 AngularVelocity;

    public bool IsPresent => (Flags & 1u) != 0;
}

/// <summary>Description of one capsule link added to a physics articulation, in the layout the PhysX ABI reads.</summary>
[StructLayout(LayoutKind.Sequential, Pack = 4)]
internal struct AstraLinkDescription
{
    public uint Mode;
    public uint CollisionLayer;
    public uint CollisionMask;
    public float Mass;
    public float Friction;
    public float Restitution;
    public float LinearDamping;
    public float AngularDamping;
    public float CapsuleRadius;
    public float CapsuleHeight;
    public Vector3 Position;
    public Quaternion Rotation;
    public Vector3 ShapeOffset;
    public Quaternion ShapeRotation;
    public Vector3 ParentAnchor;
    public Quaternion ParentFrameRotation;
    public Vector3 ChildAnchor;
    public Quaternion ChildFrameRotation;
    public Vector3 AngularLowerLimitRadians;
    public Vector3 AngularUpperLimitRadians;
    public float Stiffness;
    public float Damping;
    public float TorqueLimit;
    public uint Flags;
}

/// <summary>
/// The few functions of the PhysX articulation ABI that the active ragdoll uses:
/// create an articulation of capsule links, read link states while driving it,
/// push a link, and destroy it.
/// </summary>
internal static unsafe class AstraPhysxArticulation
{
    /// <summary>Joint limits are only applied when the link carries this flag.</summary>
    private const uint EnableAngularLimits = 1u << 1;

    private static readonly delegate* unmanaged[Cdecl]<ulong, int, uint, int> CreateNative;
    private static readonly delegate* unmanaged[Cdecl]<int, int, AstraLinkDescription*, int> AddCapsuleLinkNative;
    private static readonly delegate* unmanaged[Cdecl]<int, ulong, int> AddToSceneNative;
    private static readonly delegate* unmanaged[Cdecl]<int, int> DestroyNative;
    private static readonly delegate* unmanaged[Cdecl]<int, int*, AstraLinkState*, int, AstraJointDriveCommand*, int, int> SyncAndDriveNative;
    private static readonly delegate* unmanaged[Cdecl]<int, int, float, float, float, int> ApplyForceOrImpulseNative;
    private static readonly delegate* unmanaged[Cdecl]<int, ulong> LinkBodyRidNative;
    private static readonly delegate* unmanaged[Cdecl]<int, Vector3, Quaternion, int, int> TeleportRootNative;
    private static readonly delegate* unmanaged[Cdecl]<int, int, int> SetLinkSeveredNative;
    private static readonly delegate* unmanaged[Cdecl]<int, float, int> SetLinkArmatureNative;

    public static bool IsAvailable { get; }

    static AstraPhysxArticulation()
    {
        if (sizeof(Vector3) != 12
            || sizeof(Quaternion) != 16
            || sizeof(AstraJointDriveCommand) != 36
            || sizeof(AstraLinkState) != 60
            || sizeof(AstraLinkDescription) != 192)
        {
            return;
        }

        nint executable = NativeLibrary.GetMainProgramHandle();
        if (executable == 0
            || !NativeLibrary.TryGetExport(executable, "astra_physx_articulation_create", out nint create)
            || !NativeLibrary.TryGetExport(executable, "astra_physx_articulation_add_capsule_link", out nint addLink)
            || !NativeLibrary.TryGetExport(executable, "astra_physx_articulation_add_to_scene", out nint addToScene)
            || !NativeLibrary.TryGetExport(executable, "astra_physx_articulation_destroy", out nint destroy)
            || !NativeLibrary.TryGetExport(executable, "astra_physx_articulation_sync_and_drive", out nint syncAndDrive)
            || !NativeLibrary.TryGetExport(executable, "astra_physx_articulation_apply_force_or_impulse", out nint apply)
            || !NativeLibrary.TryGetExport(executable, "astra_physx_articulation_teleport_root", out nint teleport)
            || !NativeLibrary.TryGetExport(executable, "astra_physx_articulation_set_link_severed", out nint sever)
            || !NativeLibrary.TryGetExport(executable, "astra_physx_articulation_link_body_rid", out nint bodyRid)
            || !NativeLibrary.TryGetExport(executable, "astra_physx_articulation_set_link_armature", out nint armature))
        {
            return;
        }

        CreateNative = (delegate* unmanaged[Cdecl]<ulong, int, uint, int>)create;
        AddCapsuleLinkNative = (delegate* unmanaged[Cdecl]<int, int, AstraLinkDescription*, int>)addLink;
        AddToSceneNative = (delegate* unmanaged[Cdecl]<int, ulong, int>)addToScene;
        DestroyNative = (delegate* unmanaged[Cdecl]<int, int>)destroy;
        SyncAndDriveNative = (delegate* unmanaged[Cdecl]<int, int*, AstraLinkState*, int, AstraJointDriveCommand*, int, int>)syncAndDrive;
        ApplyForceOrImpulseNative = (delegate* unmanaged[Cdecl]<int, int, float, float, float, int>)apply;
        TeleportRootNative = (delegate* unmanaged[Cdecl]<int, Vector3, Quaternion, int, int>)teleport;
        SetLinkSeveredNative = (delegate* unmanaged[Cdecl]<int, int, int>)sever;
        LinkBodyRidNative = (delegate* unmanaged[Cdecl]<int, ulong>)bodyRid;
        SetLinkArmatureNative = (delegate* unmanaged[Cdecl]<int, float, int>)armature;
        IsAvailable = true;
    }

    /// <summary>Kind of push for <see cref="Apply"/>: a force in newtons, a torque in newton metres, or an impulse in newton seconds.</summary>
    public enum Push
    {
        Force = 0,
        Torque = 1,
        Impulse = 2,
    }

    public static int Create(ulong spaceRid, int maxLinks, bool disableSelfCollision) =>
        CreateNative != null ? CreateNative(spaceRid, maxLinks, disableSelfCollision ? 1u : 0u) : -1;

    /// <summary>Adds a capsule link. <paramref name="parentLinkHandle"/> is 0 for the root link. Returns the link handle, or a value at or below zero on failure.</summary>
    public static int AddCapsuleLink(int articulation, int parentLinkHandle, in AstraLinkDescription description)
    {
        fixed (AstraLinkDescription* pointer = &description)
        {
            return AddCapsuleLinkNative != null ? AddCapsuleLinkNative(articulation, parentLinkHandle, pointer) : -1;
        }
    }

    public static int AddToScene(int articulation, ulong spaceRid) =>
        AddToSceneNative != null ? AddToSceneNative(articulation, spaceRid) : -1;

    public static int Destroy(int articulation) => DestroyNative != null ? DestroyNative(articulation) : -1;

    /// <summary>Reads the state of every link and hands the drives to the solver. Both buffers stay in native layout.</summary>
    public static int SyncAndDrive(int articulation, int[] linkHandles, AstraLinkState[] states, AstraJointDriveCommand[] drives, int driveCount)
    {
        if (SyncAndDriveNative == null || states.Length < linkHandles.Length || drives.Length < driveCount)
        {
            return -1;
        }

        fixed (int* handlePointer = linkHandles)
        fixed (AstraLinkState* statePointer = states)
        fixed (AstraJointDriveCommand* drivePointer = drives)
        {
            return SyncAndDriveNative(articulation, handlePointer, statePointer, linkHandles.Length, drivePointer, driveCount);
        }
    }

    public static int Apply(int linkHandle, Push kind, Vector3 amount) =>
        ApplyForceOrImpulseNative != null ? ApplyForceOrImpulseNative(linkHandle, (int)kind, amount.X, amount.Y, amount.Z) : -1;

    /// <summary>The Godot body RID id that a link adopted as its actor, or 0 when it has none.</summary>
    public static ulong LinkBodyRid(int linkHandle) => LinkBodyRidNative != null ? LinkBodyRidNative(linkHandle) : 0;

    /// <summary>Moves the articulation root to a pose; the rest of the articulation follows through its joints.</summary>
    public static int TeleportRoot(int articulation, Vector3 position, Quaternion rotation, bool resetVelocities) =>
        TeleportRootNative != null ? TeleportRootNative(articulation, position, rotation, resetVelocities ? 1 : 0) : -1;

    /// <summary>Severs a link: its drive is cut, so it hangs from its joint limits and stays attached.</summary>
    public static int SetLinkSevered(int linkHandle, bool severed) =>
        SetLinkSeveredNative != null ? SetLinkSeveredNative(linkHandle, severed ? 1 : 0) : -1;

    /// <summary>Extra inertia on a link's inbound joint, in kg·m². The root link has no joint.</summary>
    public static int SetLinkArmature(int linkHandle, float armature) =>
        SetLinkArmatureNative != null ? SetLinkArmatureNative(linkHandle, armature) : -1;

    /// <summary>Builds the native description of a link. Anchors are expressed in the parent's and the link's own frame; joint frames are not rotated.</summary>
    public static AstraLinkDescription Describe(
        in AstraRagdollLink link,
        Vector3 position,
        Quaternion rotation,
        Vector3 parentAnchor,
        uint collisionLayer,
        uint collisionMask,
        float restitution = 0.0f)
    {
        // With the flag set, the solver locks every axis whose two bounds meet.
        bool limited = link.ParentIndex >= 0;
        return new AstraLinkDescription
        {
            Mode = 0,
            CollisionLayer = collisionLayer,
            CollisionMask = collisionMask,
            Mass = link.Mass,
            Friction = link.Friction,
            Restitution = restitution,
            LinearDamping = link.LinearDamping,
            AngularDamping = link.AngularDamping,
            CapsuleRadius = link.CapsuleRadius,
            CapsuleHeight = link.CapsuleHeight,
            Position = position,
            Rotation = rotation,
            ShapeOffset = Vector3.Zero,
            // The engine stands capsules upright; a quarter turn about X lays one along Z.
            ShapeRotation = link.CapsuleLiesForward ? new Quaternion(0.70710677f, 0f, 0f, 0.70710677f) : Quaternion.Identity,
            ParentAnchor = parentAnchor,
            ParentFrameRotation = Quaternion.Identity,
            ChildAnchor = new Vector3(link.JointPosition.X - link.Position.X, link.JointPosition.Y - link.Position.Y, link.JointPosition.Z - link.Position.Z),
            ChildFrameRotation = Quaternion.Identity,
            AngularLowerLimitRadians = link.LowerLimit,
            AngularUpperLimitRadians = link.UpperLimit,
            Stiffness = link.Stiffness,
            Damping = link.Damping,
            TorqueLimit = link.TorqueLimit,
            Flags = limited ? EnableAngularLimits : 0u,
        };
    }
}
