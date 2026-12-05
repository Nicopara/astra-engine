using System;
using System.Collections.Generic;
using System.Numerics;
using Godot;
using Quaternion = System.Numerics.Quaternion;
using Vector3 = System.Numerics.Vector3;
using GQuat = Godot.Quaternion;
using GVec3 = Godot.Vector3;

namespace Astra.Animation;

/// <summary>
/// Load-time, structure-of-arrays skeleton data. Arrays are created once by Bake and treated as
/// immutable by runtime instances. Bind transforms preserve each source rig's authored bone axes.
/// </summary>
public sealed class CustomSkeletonAsset
{
    public readonly int BoneCount;
    public readonly int[] ParentIndex;
    public readonly string[] BoneNames;
    public readonly Vector3[] RestLocalPos;
    public readonly Quaternion[] RestLocalRot;
    public readonly Matrix4x4[] RestModelPose;
    public readonly Matrix4x4[] InverseBindPose;
    public readonly Transform3D[] T_bodyToBone;

    /// <summary>Bind-time world transform used to seed a body before its first physics sample.</summary>
    public readonly Transform3D[] BodyBindWorldPose;

    /// <summary>Parent-before-child traversal that also supports skeletons with non-ordered bone IDs.</summary>
    public readonly int[] TopologicalOrder;

    private readonly Transform3D[] _restLocalTransform;

    private CustomSkeletonAsset(
        int[] parentIndex,
        string[] boneNames,
        Vector3[] restLocalPos,
        Quaternion[] restLocalRot,
        Matrix4x4[] restModelPose,
        Matrix4x4[] inverseBindPose,
        Transform3D[] bodyToBone,
        Transform3D[] bodyBindWorldPose,
        int[] topologicalOrder,
        Transform3D[] restLocalTransform)
    {
        BoneCount = parentIndex.Length;
        ParentIndex = parentIndex;
        BoneNames = boneNames;
        RestLocalPos = restLocalPos;
        RestLocalRot = restLocalRot;
        RestModelPose = restModelPose;
        InverseBindPose = inverseBindPose;
        T_bodyToBone = bodyToBone;
        BodyBindWorldPose = bodyBindWorldPose;
        TopologicalOrder = topologicalOrder;
        _restLocalTransform = restLocalTransform;
    }

    public static CustomSkeletonAsset Bake(
        Skeleton3D skeleton,
        Transform3D? skeletonBindWorld = null,
        Transform3D[]? bodyBindWorlds = null)
    {
        if (skeleton == null) throw new ArgumentNullException(nameof(skeleton));
        int count = skeleton.GetBoneCount();
        if (bodyBindWorlds != null && bodyBindWorlds.Length != count)
            throw new ArgumentException("bodyBindWorlds must have one transform per skeleton bone.", nameof(bodyBindWorlds));

        Transform3D skeletonWorld = skeletonBindWorld
            ?? (skeleton.IsInsideTree() ? skeleton.GlobalTransform : Transform3D.Identity);
        var parents = new int[count];
        var names = new string[count];
        var localPositions = new Vector3[count];
        var localRotations = new Quaternion[count];
        var modelPoses = new Matrix4x4[count];
        var inverseBindPoses = new Matrix4x4[count];
        var bodyToBone = new Transform3D[count];
        var bodyBindPose = new Transform3D[count];
        var restLocalTransform = new Transform3D[count];

        for (int bone = 0; bone < count; bone++)
        {
            parents[bone] = skeleton.GetBoneParent(bone);
            names[bone] = skeleton.GetBoneName(bone);

            Transform3D restLocal = skeleton.GetBoneRest(bone);
            restLocalTransform[bone] = restLocal;
            localPositions[bone] = ToNumerics(restLocal.Origin);
            localRotations[bone] = SafeNormalize(ToNumerics(restLocal.Basis.GetRotationQuaternion()));

            Transform3D restModel = skeleton.GetBoneGlobalRest(bone);
            modelPoses[bone] = ToMatrix(restModel);
            if (!Matrix4x4.Invert(modelPoses[bone], out inverseBindPoses[bone]))
                inverseBindPoses[bone] = Matrix4x4.Identity;

            Transform3D boneBindWorld = skeletonWorld * restModel;
            Transform3D bodyBindWorld = bodyBindWorlds != null ? bodyBindWorlds[bone] : boneBindWorld;
            bodyBindPose[bone] = bodyBindWorld;
            bodyToBone[bone] = bodyBindWorld.AffineInverse() * boneBindWorld;
        }

        int[] order = BuildTopologicalOrder(parents);
        return new CustomSkeletonAsset(parents, names, localPositions, localRotations, modelPoses,
            inverseBindPoses, bodyToBone, bodyBindPose, order, restLocalTransform);
    }

    public Transform3D GetRestLocalTransform(int bone) => _restLocalTransform[bone];

    public Transform3D GetRestModelPoseInverse(int bone)
    {
        Matrix4x4 inv = InverseBindPose[bone];
        return new Transform3D(
            new Basis(
                new GVec3(inv.M11, inv.M12, inv.M13),
                new GVec3(inv.M21, inv.M22, inv.M23),
                new GVec3(inv.M31, inv.M32, inv.M33)),
            new GVec3(inv.M41, inv.M42, inv.M43));
    }

    private static int[] BuildTopologicalOrder(int[] parents)
    {
        int count = parents.Length;
        var children = new List<int>[count];
        var queue = new Queue<int>(count);
        for (int i = 0; i < count; i++) children[i] = new List<int>();
        for (int i = 0; i < count; i++)
        {
            int parent = parents[i];
            if (parent >= 0 && parent < count && parent != i)
                children[parent].Add(i);
            else
                queue.Enqueue(i);
        }

        var result = new int[count];
        var seen = new bool[count];
        int cursor = 0;
        while (queue.Count > 0)
        {
            int bone = queue.Dequeue();
            if (seen[bone]) continue;
            seen[bone] = true;
            result[cursor++] = bone;
            foreach (int child in children[bone]) queue.Enqueue(child);
        }

        for (int i = 0; i < count; i++)
            if (!seen[i]) result[cursor++] = i;
        return result;
    }

    private static Matrix4x4 ToMatrix(Transform3D transform)
    {
        Basis basis = transform.Basis;
        GVec3 origin = transform.Origin;
        return new Matrix4x4(
            basis.X.X, basis.X.Y, basis.X.Z, 0f,
            basis.Y.X, basis.Y.Y, basis.Y.Z, 0f,
            basis.Z.X, basis.Z.Y, basis.Z.Z, 0f,
            origin.X, origin.Y, origin.Z, 1f);
    }

    private static Vector3 ToNumerics(GVec3 value) => new(value.X, value.Y, value.Z);
    private static Quaternion ToNumerics(GQuat value) => new(value.X, value.Y, value.Z, value.W);

    private static Quaternion SafeNormalize(Quaternion value)
    {
        float lengthSquared = value.LengthSquared();
        return lengthSquared > 1e-12f && float.IsFinite(lengthSquared)
            ? Quaternion.Normalize(value)
            : Quaternion.Identity;
    }
}
