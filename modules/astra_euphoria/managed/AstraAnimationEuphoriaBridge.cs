#nullable enable
using System;
using System.Numerics;
using Astra.Animation;

namespace Astra.Euphoria;

/// <summary>
/// Unified Animation &lt;-&gt; Euphoria Active Ragdoll bridge.
/// Publishes solved kinematic/retargeted poses into the shared Astra.Animation pose buffer
/// and computes traversal-modulated active ragdoll stiffness, damping, and impulse gains.
/// </summary>
public static class AstraAnimationEuphoriaBridge
{
    public static int SyncAnimationTargetPose(ulong actorId, ReadOnlySpan<Vector3> positions, ReadOnlySpan<Quaternion> rotations)
        => AstraAnimationKinematics.PublishPoseBuffer(actorId, positions, rotations);

    public static int ReadTargetPose(ulong actorId, Span<Vector3> outPositions, Span<Quaternion> outRotations)
        => AstraAnimationKinematics.ReadPoseBuffer(actorId, outPositions, outRotations);

    public static AstraTraversalKinematicsOutput ComputeTraversalActiveRagdollState(
        ulong actorId,
        in AstraTraversalKinematicsInput traversal,
        Span<Vector3> outPosePositions,
        Span<Quaternion> outPoseRotations,
        out int poseBoneCount)
    {
        poseBoneCount = actorId != 0 && !outPosePositions.IsEmpty && !outPoseRotations.IsEmpty
            ? AstraAnimationKinematics.ReadPoseBuffer(actorId, outPosePositions, outPoseRotations)
            : 0;
        return AstraAnimationKinematics.SolveTraversalKinematics(in traversal);
    }
}
