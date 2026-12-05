using System;
using Godot;
using GQuat = Godot.Quaternion;
using GVec3 = Godot.Vector3;

namespace Astra.Animation;

/// <summary>
/// Runtime ragdoll-to-skeleton bridge. Physics publishes copied world transforms through two
/// rotating buffers; rendering interpolates those values without retaining physics state pointers.
/// </summary>
public sealed class CustomBoneRigInstance
{
    private readonly object _bufferLock = new();
    private readonly CustomSkeletonAsset _asset;
    private Transform3D[] _writeBodyWorld;
    private readonly bool[] _severedRoots;
    private readonly bool[] _isBodyDriven;
    private readonly Transform3D[] _boneModelWorld;
    private readonly Transform3D[] _localPoses;
    private readonly AstraAnimationTransform[] _astraLocalPoses;
    private AstraAnimationResult? _lastAstraPoseError;
    public long AstraPoseSubmissionCount { get; private set; }
    private readonly bool[] _collapsed;

    public CustomSkeletonAsset Asset => _asset;
    public AstraAnimationResult? LastAstraPoseError => _lastAstraPoseError;

    public int DrivenBoneCount
    {
        get
        {
            lock (_bufferLock)
            {
                int c = 0;
                for (int i = 0; i < _isBodyDriven.Length; i++)
                    if (_isBodyDriven[i]) c++;
                return c;
            }
        }
    }

    public int SeveredBoneCount
    {
        get
        {
            lock (_bufferLock)
            {
                int c = 0;
                for (int i = 0; i < _severedRoots.Length; i++)
                    if (_severedRoots[i]) c++;
                return c;
            }
        }
    }

    /// <summary>Published physics buffers. Consumers should treat the arrays as read-only.</summary>
    public Transform3D[] PrevBodyWorld { get; private set; }
    public Transform3D[] CurrBodyWorld { get; private set; }

    public CustomBoneRigInstance(CustomSkeletonAsset asset)
    {
        _asset = asset ?? throw new ArgumentNullException(nameof(asset));
        PrevBodyWorld = (Transform3D[])asset.BodyBindWorldPose.Clone();
        CurrBodyWorld = (Transform3D[])asset.BodyBindWorldPose.Clone();
        _writeBodyWorld = (Transform3D[])asset.BodyBindWorldPose.Clone();
        _severedRoots = new bool[asset.BoneCount];
        _isBodyDriven = new bool[asset.BoneCount];
        _boneModelWorld = new Transform3D[asset.BoneCount];
        _localPoses = new Transform3D[asset.BoneCount];
        _astraLocalPoses = new AstraAnimationTransform[asset.BoneCount];
        _collapsed = new bool[asset.BoneCount];
    }

    public void BeginPhysicsStep()
    {
        lock (_bufferLock)
            Array.Copy(CurrBodyWorld, _writeBodyWorld, _asset.BoneCount);
    }

    public void SetBodyWorldPose(int boneIndex, in Transform3D worldPose)
    {
        if ((uint)boneIndex >= (uint)_asset.BoneCount) throw new ArgumentOutOfRangeException(nameof(boneIndex));
        lock (_bufferLock)
        {
            _isBodyDriven[boneIndex] = true;
            _writeBodyWorld[boneIndex] = worldPose;
        }
    }

    public void CommitPhysicsStep()
    {
        lock (_bufferLock)
        {
            Transform3D[] reusable = PrevBodyWorld;
            PrevBodyWorld = CurrBodyWorld;
            CurrBodyWorld = _writeBodyWorld;
            _writeBodyWorld = reusable;
        }
    }

    public void Sever(int boneIndex)
    {
        if ((uint)boneIndex >= (uint)_asset.BoneCount) throw new ArgumentOutOfRangeException(nameof(boneIndex));
        lock (_bufferLock)
            _severedRoots[boneIndex] = true;
    }

    public void Reattach(int boneIndex)
    {
        if ((uint)boneIndex >= (uint)_asset.BoneCount) throw new ArgumentOutOfRangeException(nameof(boneIndex));
        lock (_bufferLock)
            _severedRoots[boneIndex] = false;
    }

    public void Render(Skeleton3D skeleton, bool useRenderingServer = false)
    {
        if (skeleton == null || !GodotObject.IsInstanceValid(skeleton) || !skeleton.IsInsideTree())
            return;
        if (skeleton.GetBoneCount() != _asset.BoneCount)
            throw new ArgumentException("The target Skeleton3D bone count does not match the baked asset.", nameof(skeleton));

        float alpha = Mathf.Clamp((float)Engine.GetPhysicsInterpolationFraction(), 0f, 1f);
        Transform3D skeletonWorldInverse = skeleton.GlobalTransform.AffineInverse();

        lock (_bufferLock)
        {
            SolvePosesLocked(alpha, skeletonWorldInverse);

            bool uploadedViaServer = false;
            if (useRenderingServer)
            {
                int childCount = skeleton.GetChildCount();
                for (int i = 0; i < childCount; i++)
                {
                    if (skeleton.GetChild(i) is not MeshInstance3D mesh) continue;
                    SkinReference? skinRef = mesh.GetSkinReference();
                    if (skinRef == null) continue;
                    Rid skelRid = skinRef.GetSkeleton();
                    if (!skelRid.IsValid) continue;
                    Skin? skin = skinRef.GetSkin();
                    ApplyToRenderingSkeletonLocked(skelRid, skin);
                    uploadedViaServer = true;
                }
            }

            if (!uploadedViaServer)
            {
                var result = AstraAnimationResult.Unavailable;
                if (AstraAnimationAbi.SupportsTransforms)
                {
                    for (int bone = 0; bone < _asset.BoneCount; bone++)
                        _astraLocalPoses[bone] = new AstraAnimationTransform(_localPoses[bone]);
                    result = AstraAnimationAbi.ApplyTransforms(skeleton, _astraLocalPoses);
                    if (result == AstraAnimationResult.Success) AstraPoseSubmissionCount++;
                }
                if (result == AstraAnimationResult.Unavailable)
                {
                    bool valid = true;
                    for (int bone = 0; valid && bone < _asset.BoneCount; bone++)
                    {
                        var pose = _localPoses[bone];
                        valid = pose.Origin.IsFinite() && pose.Basis.X.IsFinite()
                            && pose.Basis.Y.IsFinite() && pose.Basis.Z.IsFinite();
                        bool collapsed = pose.Basis.X == GVec3.Zero && pose.Basis.Y == GVec3.Zero && pose.Basis.Z == GVec3.Zero;
                        if (valid && !collapsed && pose.Basis.Determinant() == 0f)
                        {
                            valid = false;
                            result = AstraAnimationResult.DegenerateBasis;
                        }
                    }
                    if (valid)
                    {
                        for (int bone = 0; bone < _asset.BoneCount; bone++)
                        {
                            var pose = _localPoses[bone];
                            if (pose.Basis.X == GVec3.Zero && pose.Basis.Y == GVec3.Zero && pose.Basis.Z == GVec3.Zero)
                            {
                                skeleton.SetBonePosePosition(bone, pose.Origin);
                                skeleton.SetBonePoseRotation(bone, GQuat.Identity);
                                skeleton.SetBonePoseScale(bone, GVec3.Zero);
                            }
                            else
                            {
                                skeleton.SetBonePose(bone, pose);
                            }
                        }
                        result = AstraAnimationResult.Success;
                    }
                    else if (result == AstraAnimationResult.Unavailable)
                    {
                        result = AstraAnimationResult.NonFinitePose;
                    }
                }
                if (result != AstraAnimationResult.Success && _lastAstraPoseError != result)
                    GD.PushError($"Astra animation: ragdoll pose submission failed: {result}.");
                _lastAstraPoseError = result == AstraAnimationResult.Success ? null : result;
            }
        }
    }

    public void RenderToServer(Rid skeletonRid, in Transform3D skeletonWorldTransform, Skin? skin = null)
    {
        if (!skeletonRid.IsValid)
            throw new ArgumentException("RenderingServer skeleton RID must be valid.", nameof(skeletonRid));

        float alpha = Mathf.Clamp((float)Engine.GetPhysicsInterpolationFraction(), 0f, 1f);
        Transform3D skeletonWorldInverse = skeletonWorldTransform.AffineInverse();

        lock (_bufferLock)
        {
            SolvePosesLocked(alpha, skeletonWorldInverse);
            ApplyToRenderingSkeletonLocked(skeletonRid, skin);
        }
    }

    private void SolvePosesLocked(float alpha, in Transform3D skeletonWorldInverse)
    {
        for (int orderIndex = 0; orderIndex < _asset.TopologicalOrder.Length; orderIndex++)
        {
            int bone = _asset.TopologicalOrder[orderIndex];
            int parent = _asset.ParentIndex[bone];
            bool parentCollapsed = parent >= 0 && parent < _asset.BoneCount && _collapsed[parent];
            bool startsSeveredSubtree = _severedRoots[bone];
            _collapsed[bone] = startsSeveredSubtree || parentCollapsed;

            if (startsSeveredSubtree)
            {
                Transform3D rest = _asset.GetRestLocalTransform(bone);
                _localPoses[bone] = new Transform3D(new Basis(GVec3.Zero, GVec3.Zero, GVec3.Zero), rest.Origin);
                _boneModelWorld[bone] = parent >= 0 && parent < _asset.BoneCount
                    ? _boneModelWorld[parent] * _localPoses[bone]
                    : _localPoses[bone];
                continue;
            }

            if (parentCollapsed)
            {
                _localPoses[bone] = _asset.GetRestLocalTransform(bone);
                _boneModelWorld[bone] = _boneModelWorld[parent] * _localPoses[bone];
                continue;
            }

            if (!_isBodyDriven[bone])
            {
                _localPoses[bone] = _asset.GetRestLocalTransform(bone);
                _boneModelWorld[bone] = parent >= 0 && parent < _asset.BoneCount
                    ? _boneModelWorld[parent] * _localPoses[bone]
                    : _localPoses[bone];
                continue;
            }

            Transform3D bodyPose = InterpolateBodyPose(bone, alpha);
            Transform3D boneWorld = bodyPose * _asset.T_bodyToBone[bone];
            Transform3D modelPose = skeletonWorldInverse * boneWorld;
            if (parent >= 0 && parent < _asset.BoneCount)
            {
                _localPoses[bone] = _boneModelWorld[parent].AffineInverse() * modelPose;
                _boneModelWorld[bone] = modelPose;
            }
            else
            {
                _localPoses[bone] = modelPose;
                _boneModelWorld[bone] = modelPose;
            }
        }
    }

    private void ApplyToRenderingSkeletonLocked(Rid skelRid, Skin? skin)
    {
        if (skin != null)
        {
            int bindCount = skin.GetBindCount();
            for (int b = 0; b < bindCount; b++)
            {
                int bone = skin.GetBindBone(b);
                if ((uint)bone >= (uint)_asset.BoneCount) continue;
                Transform3D skinTransform = _boneModelWorld[bone] * skin.GetBindPose(b);
                RenderingServer.SkeletonBoneSetTransform(skelRid, b, skinTransform);
            }
            return;
        }

        for (int bone = 0; bone < _asset.BoneCount; bone++)
        {
            RenderingServer.SkeletonBoneSetTransform(skelRid, bone, _boneModelWorld[bone] * _asset.GetRestModelPoseInverse(bone));
        }
    }

    private Transform3D InterpolateBodyPose(int bone, float alpha)
    {
        Transform3D previous = PrevBodyWorld[bone];
        Transform3D current = CurrBodyWorld[bone];
        GQuat previousRotation = previous.Basis.GetRotationQuaternion();
        GQuat currentRotation = current.Basis.GetRotationQuaternion();
        GQuat rotation = previousRotation.Slerp(currentRotation, alpha).Normalized();
        int parent = _asset.ParentIndex[bone];
        GVec3 position = parent < 0
            ? previous.Origin.Lerp(current.Origin, alpha)
            : current.Origin;
        return new Transform3D(new Basis(rotation), position);
    }
}
