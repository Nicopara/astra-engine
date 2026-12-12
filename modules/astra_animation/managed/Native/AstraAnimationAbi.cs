using System;
using System.Runtime.InteropServices;
using Godot;
using Vector3 = System.Numerics.Vector3;
using Quaternion = System.Numerics.Quaternion;

namespace Astra.Animation;

/// <summary>Detailed result of an Astra skeleton-pose submission.</summary>
public enum AstraAnimationResult
{
    Success = 0,
    WrongThread = 1,
    InvalidArgument = 2,
    InvalidSkeleton = 3,
    BoneCountMismatch = 4,
    NonFinitePose = 5,
    DegenerateBasis = 6,
    Unavailable = 100,
    NativeError = 101
}

/// <summary>Float32 column-major basis and origin used by the Astra Animation ABI.</summary>
[StructLayout(LayoutKind.Sequential)]
public struct AstraAnimationTransform
{
    public Vector3 X;
    public Vector3 Y;
    public Vector3 Z;
    public Vector3 Origin;

    public AstraAnimationTransform(in Transform3D pose)
    {
        X = new Vector3(pose.Basis.X.X, pose.Basis.X.Y, pose.Basis.X.Z);
        Y = new Vector3(pose.Basis.Y.X, pose.Basis.Y.Y, pose.Basis.Y.Z);
        Z = new Vector3(pose.Basis.Z.X, pose.Basis.Z.Y, pose.Basis.Z.Z);
        Origin = new Vector3(pose.Origin.X, pose.Origin.Y, pose.Origin.Z);
    }

    public readonly Transform3D ToGodotTransform() =>
        new(
            new Basis(
                new Godot.Vector3(X.X, X.Y, X.Z),
                new Godot.Vector3(Y.X, Y.Y, Y.Z),
                new Godot.Vector3(Z.X, Z.Y, Z.Z)),
            new Godot.Vector3(Origin.X, Origin.Y, Origin.Z));
}

/// <summary>Versioned batched skeleton-pose and SLERP API exported by Ad Astra Engine.</summary>
public static unsafe class AstraAnimationAbi
{
    private static readonly delegate* unmanaged[Cdecl]<ulong, Vector3*, Quaternion*, int, int> ApplyPoseV1;
    private static readonly delegate* unmanaged[Cdecl]<ulong, Vector3*, Quaternion*, int, int> ApplyPoseV2;
    private static readonly delegate* unmanaged[Cdecl]<ulong, AstraAnimationTransform*, int, int> ApplyTransformsV2;
    private static readonly delegate* unmanaged[Cdecl]<AstraAnimationTransform*, AstraAnimationTransform*, float, int, AstraAnimationTransform*, int> SlerpPosesNative;

    public static uint Version { get; }
    public static bool IsAvailable => ApplyPoseV1 != null || ApplyPoseV2 != null;
    public static bool SupportsTransforms => ApplyTransformsV2 != null;
    public static bool SupportsNativeSlerp => SlerpPosesNative != null;
    public static string AbiMode => IsAvailable ? "native_v4" : "managed_fallback";

    static AstraAnimationAbi()
    {
        if (System.Environment.GetEnvironmentVariable("ASTRA_DISABLE_ANIMATION_ABI") == "1"
            || sizeof(Vector3) != 12 || sizeof(Quaternion) != 16 || sizeof(AstraAnimationTransform) != 48)
            return;

        nint executable = NativeLibrary.GetMainProgramHandle();
        if (executable == 0
            || !NativeLibrary.TryGetExport(executable, "astra_animation_abi_version", out nint versionAddress))
            return;

        uint version = ((delegate* unmanaged[Cdecl]<uint>)versionAddress)();
        if (version == 1 && NativeLibrary.TryGetExport(executable, "astra_animation_apply_skeleton_pose", out nint v1))
        {
            Version = version;
            ApplyPoseV1 = (delegate* unmanaged[Cdecl]<ulong, Vector3*, Quaternion*, int, int>)v1;
        }
        else if (version >= 2
            && NativeLibrary.TryGetExport(executable, "astra_animation_apply_skeleton_pose_v2", out nint v2)
            && NativeLibrary.TryGetExport(executable, "astra_animation_apply_skeleton_transforms_v2", out nint transforms))
        {
            Version = version;
            ApplyPoseV2 = (delegate* unmanaged[Cdecl]<ulong, Vector3*, Quaternion*, int, int>)v2;
            ApplyTransformsV2 = (delegate* unmanaged[Cdecl]<ulong, AstraAnimationTransform*, int, int>)transforms;
        }

        if (NativeLibrary.TryGetExport(executable, "astra_animation_slerp_poses", out nint slerp))
        {
            SlerpPosesNative = (delegate* unmanaged[Cdecl]<AstraAnimationTransform*, AstraAnimationTransform*, float, int, AstraAnimationTransform*, int>)slerp;
        }
    }

    public static AstraAnimationResult ApplyPose(Skeleton3D skeleton, ReadOnlySpan<Vector3> positions, ReadOnlySpan<Quaternion> rotations)
    {
        if (!IsAvailable) return AstraAnimationResult.Unavailable;
        if (!GodotObject.IsInstanceValid(skeleton)) return AstraAnimationResult.InvalidSkeleton;
        if (positions.IsEmpty || positions.Length != rotations.Length) return AstraAnimationResult.InvalidArgument;

        fixed (Vector3* positionPtr = positions)
        fixed (Quaternion* rotationPtr = rotations)
        {
            if (ApplyPoseV2 != null)
                return Decode(ApplyPoseV2(skeleton.GetInstanceId(), positionPtr, rotationPtr, positions.Length));
            return ApplyPoseV1(skeleton.GetInstanceId(), positionPtr, rotationPtr, positions.Length) == 1
                ? AstraAnimationResult.Success : AstraAnimationResult.NativeError;
        }
    }

    public static AstraAnimationResult ApplyTransforms(Skeleton3D skeleton, ReadOnlySpan<AstraAnimationTransform> transforms)
    {
        if (ApplyTransformsV2 == null) return AstraAnimationResult.Unavailable;
        if (!GodotObject.IsInstanceValid(skeleton)) return AstraAnimationResult.InvalidSkeleton;
        if (transforms.IsEmpty) return AstraAnimationResult.InvalidArgument;
        fixed (AstraAnimationTransform* ptr = transforms)
            return Decode(ApplyTransformsV2(skeleton.GetInstanceId(), ptr, transforms.Length));
    }

    public static AstraAnimationResult SlerpPoses(
        ReadOnlySpan<AstraAnimationTransform> prevPoses,
        ReadOnlySpan<AstraAnimationTransform> currPoses,
        float alpha,
        Span<AstraAnimationTransform> outPoses)
    {
        if (prevPoses.IsEmpty || prevPoses.Length != currPoses.Length || outPoses.Length < prevPoses.Length)
            return AstraAnimationResult.InvalidArgument;

        if (SlerpPosesNative != null)
        {
            fixed (AstraAnimationTransform* pPtr = prevPoses)
            fixed (AstraAnimationTransform* cPtr = currPoses)
            fixed (AstraAnimationTransform* oPtr = outPoses)
            {
                return Decode(SlerpPosesNative(pPtr, cPtr, alpha, prevPoses.Length, oPtr));
            }
        }

        return SlerpPosesManaged(prevPoses, currPoses, alpha, outPoses);
    }

    /// <summary>Managed reference implementation used when the native entry point is unavailable.</summary>
    internal static AstraAnimationResult SlerpPosesManaged(
        ReadOnlySpan<AstraAnimationTransform> prevPoses,
        ReadOnlySpan<AstraAnimationTransform> currPoses,
        float alpha,
        Span<AstraAnimationTransform> outPoses)
    {
        float t = Math.Clamp(alpha, 0f, 1f);
        for (int i = 0; i < prevPoses.Length; i++)
        {
            Transform3D p = prevPoses[i].ToGodotTransform();
            Transform3D c = currPoses[i].ToGodotTransform();
            Godot.Quaternion qp = p.Basis.GetRotationQuaternion();
            Godot.Quaternion qc = c.Basis.GetRotationQuaternion();
            Basis br = new(qp.Slerp(qc, t).Normalized());
            outPoses[i] = new AstraAnimationTransform(new Transform3D(br, p.Origin.Lerp(c.Origin, t)));
        }
        return AstraAnimationResult.Success;
    }

    public static bool TryApplyPose(Skeleton3D skeleton, ReadOnlySpan<Vector3> positions, ReadOnlySpan<Quaternion> rotations)
        => ApplyPose(skeleton, positions, rotations) == AstraAnimationResult.Success;

    private static AstraAnimationResult Decode(int result) =>
        result >= 0 && result <= (int)AstraAnimationResult.DegenerateBasis
            ? (AstraAnimationResult)result : AstraAnimationResult.NativeError;
}
