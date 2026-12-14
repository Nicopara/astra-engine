#nullable enable
using System;
using System.Collections.Generic;
using System.Numerics;
using System.Runtime.InteropServices;

namespace Astra.Animation;

public enum AstraTraversalMode
{
    Locomotion = 0,
    LedgeMantle = 1,
    WallKick = 2,
    SlideRoll = 3,
    Shootdodge = 4,
    AnthemFlight = 5,
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraSpringNodeState
{
    public Vector3 Pos;
    public Vector3 PrevPos;
    public Vector3 RestLocalDir;
    public float Length;
    public float Stiffness;
    public float Damping;
    public float GravityScale;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraTraversalKinematicsInput
{
    public int Mode;
    public float VelX, VelY, VelZ;
    public float FwdX, FwdY, FwdZ;
    public float GroundNx, GroundNy, GroundNz;
    public float LedgeHeightM;
    public float Dt;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraTraversalKinematicsOutput
{
    public float PelvisOffsetY;
    public float SpinePitchRad;
    public float SpineRollRad;
    public float ActiveRagdollStiffnessScale;
    public float ActiveRagdollDampingScale;
    public float HitImpulseGain;
}

public static unsafe class AstraAnimationKinematics
{
    private static readonly delegate* unmanaged[Cdecl]<ulong, Vector3*, Quaternion*, int, int> PublishPoseFn;
    private static readonly delegate* unmanaged[Cdecl]<ulong, Vector3*, Quaternion*, int, int> ReadPoseFn;
    private static readonly delegate* unmanaged[Cdecl]<void> ClearPosesFn;
    private static readonly delegate* unmanaged[Cdecl]<AstraSpringNodeState*, int, Vector3*, Quaternion*, float, Vector3*, void> SolveSpringFn;
    private static readonly delegate* unmanaged[Cdecl]<Quaternion*, float*, int, Quaternion*, void> SolveTwistFn;
    private static readonly delegate* unmanaged[Cdecl]<Quaternion*, Quaternion*, Quaternion*, int*, int, int, Quaternion*, void> RetargetFkFn;
    private static readonly delegate* unmanaged[Cdecl]<Vector3*, Vector3*, Vector3*, Vector3*, Vector3*, Vector3*, Vector3*, void> SolveTwoBoneIkFn;
    private static readonly delegate* unmanaged[Cdecl]<AstraTraversalKinematicsInput*, AstraTraversalKinematicsOutput*, void> SolveTraversalFn;

    private static readonly object PoseLock = new();
    private static readonly Dictionary<ulong, (Vector3[] Pos, Quaternion[] Rot)> ManagedPoses = new();

    public static bool IsNativeAvailable { get; }

    static AstraAnimationKinematics()
    {
        nint exe = NativeLibrary.GetMainProgramHandle();
        if (exe == 0) return;

        if (NativeLibrary.TryGetExport(exe, "astra_animation_publish_pose_buffer", out nint pub) &&
            NativeLibrary.TryGetExport(exe, "astra_animation_read_pose_buffer", out nint read) &&
            NativeLibrary.TryGetExport(exe, "astra_animation_clear_pose_buffers", out nint clr) &&
            NativeLibrary.TryGetExport(exe, "astra_animation_solve_spring_chain", out nint spr) &&
            NativeLibrary.TryGetExport(exe, "astra_animation_solve_twist_bones", out nint tw) &&
            NativeLibrary.TryGetExport(exe, "astra_animation_retarget_fk", out nint ret) &&
            NativeLibrary.TryGetExport(exe, "astra_animation_solve_two_bone_ik", out nint ik) &&
            NativeLibrary.TryGetExport(exe, "astra_animation_solve_traversal_kinematics", out nint trav))
        {
            PublishPoseFn = (delegate* unmanaged[Cdecl]<ulong, Vector3*, Quaternion*, int, int>)pub;
            ReadPoseFn = (delegate* unmanaged[Cdecl]<ulong, Vector3*, Quaternion*, int, int>)read;
            ClearPosesFn = (delegate* unmanaged[Cdecl]<void>)clr;
            SolveSpringFn = (delegate* unmanaged[Cdecl]<AstraSpringNodeState*, int, Vector3*, Quaternion*, float, Vector3*, void>)spr;
            SolveTwistFn = (delegate* unmanaged[Cdecl]<Quaternion*, float*, int, Quaternion*, void>)tw;
            RetargetFkFn = (delegate* unmanaged[Cdecl]<Quaternion*, Quaternion*, Quaternion*, int*, int, int, Quaternion*, void>)ret;
            SolveTwoBoneIkFn = (delegate* unmanaged[Cdecl]<Vector3*, Vector3*, Vector3*, Vector3*, Vector3*, Vector3*, Vector3*, void>)ik;
            SolveTraversalFn = (delegate* unmanaged[Cdecl]<AstraTraversalKinematicsInput*, AstraTraversalKinematicsOutput*, void>)trav;
            IsNativeAvailable = true;
        }
    }

    public static int PublishPoseBuffer(ulong actorId, ReadOnlySpan<Vector3> positions, ReadOnlySpan<Quaternion> rotations)
    {
        int count = Math.Min(positions.Length, rotations.Length);
        if (actorId == 0 || count <= 0) return 0;
        if (IsNativeAvailable)
        {
            fixed (Vector3* pp = positions)
            fixed (Quaternion* pr = rotations)
            {
                return PublishPoseFn(actorId, pp, pr, count);
            }
        }
        return PublishPoseBufferManaged(actorId, positions, rotations);
    }

    internal static int PublishPoseBufferManaged(ulong actorId, ReadOnlySpan<Vector3> positions, ReadOnlySpan<Quaternion> rotations)
    {
        int count = Math.Min(positions.Length, rotations.Length);
        lock (PoseLock)
        {
            ManagedPoses[actorId] = (positions.Slice(0, count).ToArray(), rotations.Slice(0, count).ToArray());
        }
        return count;
    }

    public static int ReadPoseBuffer(ulong actorId, Span<Vector3> outPositions, Span<Quaternion> outRotations)
    {
        int max = Math.Min(outPositions.Length, outRotations.Length);
        if (actorId == 0 || max <= 0) return 0;
        if (IsNativeAvailable)
        {
            fixed (Vector3* pp = outPositions)
            fixed (Quaternion* pr = outRotations)
            {
                return ReadPoseFn(actorId, pp, pr, max);
            }
        }
        return ReadPoseBufferManaged(actorId, outPositions, outRotations);
    }

    internal static int ReadPoseBufferManaged(ulong actorId, Span<Vector3> outPositions, Span<Quaternion> outRotations)
    {
        int max = Math.Min(outPositions.Length, outRotations.Length);
        lock (PoseLock)
        {
            if (!ManagedPoses.TryGetValue(actorId, out var entry)) return 0;
            int n = Math.Min(max, entry.Pos.Length);
            entry.Pos.AsSpan(0, n).CopyTo(outPositions);
            entry.Rot.AsSpan(0, n).CopyTo(outRotations);
            return n;
        }
    }

    public static void ClearPoseBuffers()
    {
        if (IsNativeAvailable) { ClearPosesFn(); return; }
        ClearPoseBuffersManaged();
    }

    internal static void ClearPoseBuffersManaged()
    {
        lock (PoseLock) { ManagedPoses.Clear(); }
    }

    public static void SolveSpringChain(
        Span<AstraSpringNodeState> nodes,
        Vector3 rootPos,
        Quaternion rootRot,
        float dt,
        Vector3 windAccel = default)
    {
        if (nodes.IsEmpty || dt <= 1e-5f) return;
        if (IsNativeAvailable)
        {
            fixed (AstraSpringNodeState* pn = nodes)
            {
                SolveSpringFn(pn, nodes.Length, &rootPos, &rootRot, dt, &windAccel);
            }
            return;
        }

        SolveSpringChainManaged(nodes, rootPos, rootRot, dt, windAccel);
    }

    internal static void SolveSpringChainManaged(
        Span<AstraSpringNodeState> nodes,
        Vector3 rootPos,
        Quaternion rootRot,
        float dt,
        Vector3 windAccel)
    {
        if (nodes.IsEmpty || dt <= 1e-5f) return;
        float cdt = MathF.Min(dt, 0.05f);
        Quaternion qRoot = Quaternion.Normalize(rootRot);
        nodes[0].Pos = rootPos;
        nodes[0].PrevPos = rootPos;
        for (int i = 1; i < nodes.Length; i++)
        {
            ref var n = ref nodes[i];
            Vector3 pPos = nodes[i - 1].Pos;
            Vector3 vel = (n.Pos - n.PrevPos) * Math.Clamp(1f - n.Damping * cdt, 0f, 1f);
            n.PrevPos = n.Pos;
            Vector3 tDir = Vector3.Normalize(Vector3.Transform(n.RestLocalDir, qRoot));
            float len = MathF.Max(0.01f, n.Length);
            Vector3 restPos = pPos + tDir * len;
            Vector3 force = (restPos - n.Pos) * MathF.Max(0f, n.Stiffness) + new Vector3(0, -9.81f * n.GravityScale, 0) + windAccel;
            Vector3 next = n.Pos + vel + force * (cdt * cdt);
            n.Pos = pPos + Vector3.Normalize(next - pPos) * len;
        }
    }

    public static void SolveTwistBones(ReadOnlySpan<Quaternion> sourceRots, ReadOnlySpan<float> weights, Span<Quaternion> outTwistRots)
    {
        int count = Math.Min(sourceRots.Length, Math.Min(weights.Length, outTwistRots.Length));
        if (count <= 0) return;
        if (IsNativeAvailable)
        {
            fixed (Quaternion* ps = sourceRots)
            fixed (float* pw = weights)
            fixed (Quaternion* po = outTwistRots)
            {
                SolveTwistFn(ps, pw, count, po);
            }
            return;
        }

        SolveTwistBonesManaged(sourceRots, weights, outTwistRots, count);
    }

    internal static void SolveTwistBonesManaged(ReadOnlySpan<Quaternion> sourceRots, ReadOnlySpan<float> weights, Span<Quaternion> outTwistRots, int count)
    {
        for (int i = 0; i < count; i++)
        {
            Quaternion q = Quaternion.Normalize(sourceRots[i]);
            Quaternion tw = Quaternion.Normalize(new Quaternion(0, q.Y, 0, q.W));
            if (tw.W < 0) tw = new Quaternion(-tw.X, -tw.Y, -tw.Z, -tw.W);
            // Mirror the native NLERP (id + (twist - id) * w) exactly so the
            // fallback matches astra_animation_solve_twist_bones bit-for-bit.
            float w = Math.Clamp(weights[i], 0f, 1f);
            outTwistRots[i] = Quaternion.Normalize(new Quaternion(
                tw.X * w,
                tw.Y * w,
                tw.Z * w,
                1f + (tw.W - 1f) * w));
        }
    }

    public static void RetargetFk(
        ReadOnlySpan<Quaternion> srcLocalRots,
        ReadOnlySpan<Quaternion> srcRestRots,
        ReadOnlySpan<Quaternion> dstRestRots,
        ReadOnlySpan<int> dstToSrcMap,
        Span<Quaternion> outDstRots)
    {
        int dstCount = Math.Min(dstRestRots.Length, Math.Min(dstToSrcMap.Length, outDstRots.Length));
        int srcCount = Math.Min(srcLocalRots.Length, srcRestRots.Length);
        if (dstCount <= 0 || srcCount <= 0) return;

        if (IsNativeAvailable)
        {
            fixed (Quaternion* psl = srcLocalRots)
            fixed (Quaternion* psr = srcRestRots)
            fixed (Quaternion* pdr = dstRestRots)
            fixed (int* pmap = dstToSrcMap)
            fixed (Quaternion* po = outDstRots)
            {
                RetargetFkFn(psl, psr, pdr, pmap, dstCount, srcCount, po);
            }
            return;
        }

        RetargetFkManaged(srcLocalRots, srcRestRots, dstRestRots, dstToSrcMap, outDstRots, dstCount, srcCount);
    }

    internal static void RetargetFkManaged(
        ReadOnlySpan<Quaternion> srcLocalRots,
        ReadOnlySpan<Quaternion> srcRestRots,
        ReadOnlySpan<Quaternion> dstRestRots,
        ReadOnlySpan<int> dstToSrcMap,
        Span<Quaternion> outDstRots,
        int dstCount,
        int srcCount)
    {
        for (int d = 0; d < dstCount; d++)
        {
            int s = dstToSrcMap[d];
            if (s < 0 || s >= srcCount) { outDstRots[d] = Quaternion.Normalize(dstRestRots[d]); continue; }
            Quaternion delta = Quaternion.Normalize(srcLocalRots[s]) * Quaternion.Conjugate(Quaternion.Normalize(srcRestRots[s]));
            outDstRots[d] = Quaternion.Normalize(delta * Quaternion.Normalize(dstRestRots[d]));
        }
    }

    public static void SolveTwoBoneIk(
        Vector3 rootPos, Vector3 midPos, Vector3 endPos, Vector3 targetPos, Vector3 polePos,
        out Vector3 outMidPos, out Vector3 outEndPos)
    {
        if (IsNativeAvailable)
        {
            Vector3 om = default, oe = default;
            SolveTwoBoneIkFn(&rootPos, &midPos, &endPos, &targetPos, &polePos, &om, &oe);
            outMidPos = om;
            outEndPos = oe;
            return;
        }

        SolveTwoBoneIkManaged(rootPos, midPos, endPos, targetPos, polePos, out outMidPos, out outEndPos);
    }

    internal static void SolveTwoBoneIkManaged(
        Vector3 rootPos, Vector3 midPos, Vector3 endPos, Vector3 targetPos, Vector3 polePos,
        out Vector3 outMidPos, out Vector3 outEndPos)
    {
        float l1 = MathF.Max(0.01f, (midPos - rootPos).Length());
        float l2 = MathF.Max(0.01f, (endPos - midPos).Length());
        Vector3 toT = targetPos - rootPos;
        float dist = Math.Clamp(toT.Length(), MathF.Abs(l1 - l2) + 0.001f, (l1 + l2) * 0.999f);
        Vector3 fwd = toT.LengthSquared() > 1e-6f ? Vector3.Normalize(toT) : Vector3.UnitZ;
        outEndPos = rootPos + fwd * dist;
        float cosA = Math.Clamp((l1 * l1 + dist * dist - l2 * l2) / (2f * l1 * dist), -1f, 1f);
        float sinA = MathF.Sqrt(MathF.Max(0f, 1f - cosA * cosA));
        Vector3 toP = polePos - rootPos;
        Vector3 bend = toP - fwd * Vector3.Dot(toP, fwd);
        bend = bend.LengthSquared() > 1e-6f ? Vector3.Normalize(bend) : Vector3.UnitY;
        outMidPos = rootPos + fwd * (l1 * cosA) + bend * (l1 * sinA);
    }

    public static AstraTraversalKinematicsOutput SolveTraversalKinematics(in AstraTraversalKinematicsInput input)
    {
        if (IsNativeAvailable)
        {
            AstraTraversalKinematicsOutput o = default;
            fixed (AstraTraversalKinematicsInput* pi = &input)
            {
                SolveTraversalFn(pi, &o);
            }
            return o;
        }

        return SolveTraversalKinematicsManaged(input);
    }

    internal static AstraTraversalKinematicsOutput SolveTraversalKinematicsManaged(in AstraTraversalKinematicsInput input)
    {
        float speed = MathF.Sqrt(input.VelX * input.VelX + input.VelY * input.VelY + input.VelZ * input.VelZ);
        float hSpeed = MathF.Sqrt(input.VelX * input.VelX + input.VelZ * input.VelZ);
        return (AstraTraversalMode)input.Mode switch
        {
            AstraTraversalMode.LedgeMantle => new AstraTraversalKinematicsOutput { PelvisOffsetY = Math.Clamp(input.LedgeHeightM * 0.25f, 0f, 0.45f), SpinePitchRad = 0.35f, ActiveRagdollStiffnessScale = 1.25f, ActiveRagdollDampingScale = 1.15f, HitImpulseGain = 0.6f },
            AstraTraversalMode.WallKick => new AstraTraversalKinematicsOutput { SpinePitchRad = -0.22f, SpineRollRad = 0.18f, ActiveRagdollStiffnessScale = 1.10f, ActiveRagdollDampingScale = 1f, HitImpulseGain = 0.85f },
            AstraTraversalMode.SlideRoll => new AstraTraversalKinematicsOutput { PelvisOffsetY = -0.55f, SpinePitchRad = -0.45f, ActiveRagdollStiffnessScale = 0.85f, ActiveRagdollDampingScale = 0.90f, HitImpulseGain = 0.75f },
            AstraTraversalMode.Shootdodge => new AstraTraversalKinematicsOutput { PelvisOffsetY = -0.35f, SpinePitchRad = 0.85f, ActiveRagdollStiffnessScale = 0.55f, ActiveRagdollDampingScale = 0.70f, HitImpulseGain = 1.35f },
            AstraTraversalMode.AnthemFlight => new AstraTraversalKinematicsOutput { SpinePitchRad = Math.Clamp(speed * 0.045f, 0.25f, 1.35f), ActiveRagdollStiffnessScale = 1.20f, ActiveRagdollDampingScale = 1.10f, HitImpulseGain = 0.50f },
            _ => new AstraTraversalKinematicsOutput { SpinePitchRad = Math.Clamp(hSpeed * 0.025f, 0f, 0.25f), ActiveRagdollStiffnessScale = 1f, ActiveRagdollDampingScale = 1f, HitImpulseGain = 1f },
        };
    }
}
