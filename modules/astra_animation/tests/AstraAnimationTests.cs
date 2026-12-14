using System;
using System.Diagnostics;
using Vector3 = System.Numerics.Vector3;
using Quaternion = System.Numerics.Quaternion;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using Godot;
using GQuaternion = Godot.Quaternion;
using GVector3 = Godot.Vector3;
using Astra.Animation;

public partial class AstraAnimationTests : Node
{
    [StructLayout(LayoutKind.Sequential)]
    private struct NativeTransform
    {
        public Vector3 X;
        public Vector3 Y;
        public Vector3 Z;
        public Vector3 Origin;

        public NativeTransform(Transform3D pose)
        {
            X = new Vector3(pose.Basis.X.X, pose.Basis.X.Y, pose.Basis.X.Z);
            Y = new Vector3(pose.Basis.Y.X, pose.Basis.Y.Y, pose.Basis.Y.Z);
            Z = new Vector3(pose.Basis.Z.X, pose.Basis.Z.Y, pose.Basis.Z.Z);
            Origin = new Vector3(pose.Origin.X, pose.Origin.Y, pose.Origin.Z);
        }
    }

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate uint VersionFn();
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private unsafe delegate int ApplyPoseFn(ulong id, Vector3* positions, Quaternion* rotations, int count);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private unsafe delegate int ApplyTransformsFn(ulong id, NativeTransform* poses, int count);

    private int _failures;
    private void Check(bool success, string label)
    {
        GD.Print($"ASTRA_TEST {label}: {(success ? "PASS" : "FAIL")}");
        if (!success) _failures++;
    }

    public override unsafe void _Ready()
    {
        nint executable = NativeLibrary.GetMainProgramHandle();
        // Required exports: v1/v2 preserved, plus the v4 kinematics and ABP entry points.
        string[] requiredExports =
        {
            "astra_animation_abi_version",
            "astra_animation_apply_skeleton_pose",
            "astra_animation_apply_skeleton_pose_v2",
            "astra_animation_apply_skeleton_transforms_v2",
            "astra_animation_publish_pose_buffer",
            "astra_animation_read_pose_buffer",
            "astra_animation_clear_pose_buffers",
            "astra_animation_solve_spring_chain",
            "astra_animation_solve_twist_bones",
            "astra_animation_retarget_fk",
            "astra_animation_solve_two_bone_ik",
            "astra_animation_solve_traversal_kinematics",
            "astra_animation_blend_poses",
            "astra_animation_layered_blend_per_bone",
            "astra_animation_eval_blendspace_2d",
        };
        foreach (string name in requiredExports)
        {
            if (!NativeLibrary.TryGetExport(executable, name, out _))
            {
                GD.PrintErr($"ASTRA_TEST required export missing: {name}");
                GetTree().Quit(1);
                return;
            }
        }

        NativeLibrary.TryGetExport(executable, "astra_animation_abi_version", out nint versionPtr);
        NativeLibrary.TryGetExport(executable, "astra_animation_apply_skeleton_pose_v2", out nint posePtr);
        NativeLibrary.TryGetExport(executable, "astra_animation_apply_skeleton_transforms_v2", out nint transformPtr);
        NativeLibrary.TryGetExport(executable, "astra_animation_apply_skeleton_pose", out nint v1Ptr);

        var version = Marshal.GetDelegateForFunctionPointer<VersionFn>(versionPtr);
        var apply = Marshal.GetDelegateForFunctionPointer<ApplyPoseFn>(posePtr);
        var transforms = Marshal.GetDelegateForFunctionPointer<ApplyTransformsFn>(transformPtr);
        var legacy = Marshal.GetDelegateForFunctionPointer<ApplyPoseFn>(v1Ptr);
        Check(version() == 4, "ABI version is v4");
        Check(sizeof(Vector3) == 12 && sizeof(Quaternion) == 16 && sizeof(NativeTransform) == 48, "ABI layout");

        // The repaired managed loaders must resolve to native in this host,
        // never silently fall back to managed.
        Check(AstraAnimationAbi.Version == 4 && AstraAnimationAbi.IsAvailable, "managed loader: v4 native available");
        Check(AstraAnimationAbi.AbiMode == "native_v4", $"managed loader reports native_v4 (got {AstraAnimationAbi.AbiMode})");
        Check(AstraAnimationAbi.SupportsTransforms, "managed loader: v2 transforms native");
        Check(AstraAnimationAbi.SupportsNativeSlerp, "managed loader: native SLERP");
        Check(AstraAnimationKinematics.IsNativeAvailable, "managed loader: kinematics native");
        Check(AstraAnimGraphEvaluator.IsNativeAbpAvailable, "managed loader: ABP native");
        if (AstraAnimationKinematics.IsNativeAvailable)
            RunNativeParity();

        var skeleton = new Skeleton3D();
        var reference = new Skeleton3D();
        AddChild(skeleton);
        AddChild(reference);
        foreach (var target in new[] { skeleton, reference })
        {
            target.AddBone("root");
            target.AddBone("child");
            target.SetBoneParent(1, 0);
            target.SetBonePoseScale(1, new GVector3(1.2f, .8f, 1.1f));
        }

        var positions = new[] { new Vector3(1, 2, 3), new Vector3(-4, 5, 6) };
        var rotations = new[] { Quaternion.Identity, Quaternion.CreateFromAxisAngle(Vector3.UnitY, .75f) };
        fixed (Vector3* pp = positions)
        fixed (Quaternion* pr = rotations)
        {
            Check(apply(skeleton.GetInstanceId(), pp, pr, 2) == 0, "pose submission");
            Check(legacy(skeleton.GetInstanceId(), pp, pr, 2) == 1, "v1 compatibility");
            Check(apply(skeleton.GetInstanceId(), pp, pr, 1) == 4, "bone count error");
            Check(apply(0, pp, pr, 2) == 3, "invalid skeleton error");
            Check(apply(skeleton.GetInstanceId(), null, pr, 2) == 2, "null pointer error");
        }
        Check(skeleton.GetBonePosePosition(0).IsEqualApprox(new GVector3(1, 2, 3))
            && skeleton.GetBonePosePosition(1).IsEqualApprox(new GVector3(-4, 5, 6))
            && Mathf.Abs(skeleton.GetBonePoseRotation(1).Dot(new GQuaternion(0, MathF.Sin(.375f), 0, MathF.Cos(.375f)))) > .99999f
            && skeleton.GetBonePoseScale(1).IsEqualApprox(new GVector3(1.2f, .8f, 1.1f)), "pose and scale equivalence");
        var before = skeleton.GetBonePose(0);
        positions[1] = new Vector3(float.NaN, 0, 0);
        fixed (Vector3* pp = positions)
        fixed (Quaternion* pr = rotations)
            Check(apply(skeleton.GetInstanceId(), pp, pr, 2) == 5
                && skeleton.GetBonePose(0).IsEqualApprox(before), "invalid pose is atomic");
        positions[1] = new Vector3(-4, 5, 6);

        var poses = new[] {
            new Transform3D(new Basis(new GQuaternion(GVector3.Right, .4f)).Scaled(new GVector3(1.5f, .7f, 1.1f)), new GVector3(2, 3, 4)),
            new Transform3D(new Basis(GVector3.Zero, GVector3.Zero, GVector3.Zero), new GVector3(.4f, .5f, .6f))
        };
        reference.SetBonePose(0, poses[0]);
        reference.SetBonePosePosition(1, poses[1].Origin);
        reference.SetBonePoseRotation(1, GQuaternion.Identity);
        reference.SetBonePoseScale(1, GVector3.Zero);
        var native = new[] { new NativeTransform(poses[0]), new NativeTransform(poses[1]) };
        fixed (NativeTransform* ptr = native)
            Check(transforms(skeleton.GetInstanceId(), ptr, 2) == 0, "transform submission");
        Check(skeleton.GetBonePose(0).IsEqualApprox(reference.GetBonePose(0))
            && skeleton.GetBonePose(1).IsEqualApprox(reference.GetBonePose(1)), "full transform equivalence");

        var snapshot = skeleton.GetBonePose(0);
        native[1].X = Vector3.UnitX;
        fixed (NativeTransform* ptr = native)
            Check(transforms(skeleton.GetInstanceId(), ptr, 2) == 6
                && skeleton.GetBonePose(0).IsEqualApprox(snapshot), "degenerate transform is atomic");

        ulong instanceId = skeleton.GetInstanceId();
        int workerResult = Task.Run(() =>
        {
            var p = new[] { Vector3.Zero, Vector3.Zero };
            var r = new[] { Quaternion.Identity, Quaternion.Identity };
            fixed (Vector3* pp = p)
            fixed (Quaternion* pr = r)
                return apply(instanceId, pp, pr, 2);
        }).GetAwaiter().GetResult();
        Check(workerResult == 1, "main thread enforcement");
        skeleton.Free();
        fixed (Vector3* pp = positions)
        fixed (Quaternion* pr = rotations)
            Check(apply(instanceId, pp, pr, 2) == 3, "freed skeleton error");

        CheckAbpConditionsAndStates();

        if (System.Environment.GetEnvironmentVariable("ASTRA_RUN_ANIMATION_BENCHMARK") == "1")
            RunBenchmark(apply);

        GD.Print($"ASTRA_TEST failures={_failures}");
        GetTree().Quit(_failures == 0 ? 0 : 1);
    }

    // Native vs managed parity for the v4 kinematics and ABP surfaces.
    // Runs only when the native entry points are loaded; otherwise the
    // managed fallbacks are exercised by the module's own usage.
    private void RunNativeParity()
    {
        const float Tolerance = 1e-5f;
        uint state = 0x5EED5EEDu;
        float Next()
        {
            state = state * 1664525u + 1013904223u;
            return (float)(state / 4294967295.0) * 2f - 1f;
        }

        // Pose buffer round-trip: native vs managed.
        const int Bones = 8;
        var pubPos = new Vector3[Bones];
        var pubRot = new Quaternion[Bones];
        for (int i = 0; i < Bones; i++)
        {
            pubPos[i] = new Vector3(Next(), Next(), Next());
            pubRot[i] = Quaternion.CreateFromAxisAngle(Vector3.UnitZ, (float)i * 0.4f);
        }
        const ulong Actor = 0x000000000000A110UL;
        int pubN = AstraAnimationKinematics.PublishPoseBuffer(Actor, pubPos, pubRot);
        int pubM = AstraAnimationKinematics.PublishPoseBufferManaged(Actor, pubPos, pubRot);
        Check(pubN == pubM && pubN == Bones, "kinematics: pose buffer publish");
        var readPosN = new Vector3[Bones];
        var readRotN = new Quaternion[Bones];
        var readPosM = new Vector3[Bones];
        var readRotM = new Quaternion[Bones];
        int readN = AstraAnimationKinematics.ReadPoseBuffer(Actor, readPosN, readRotN);
        int readM = AstraAnimationKinematics.ReadPoseBufferManaged(Actor, readPosM, readRotM);
        bool poseParity = readN == readM && readN == Bones;
        for (int i = 0; poseParity && i < Bones; i++)
        {
            if (readPosN[i] != readPosM[i] || readRotN[i] != readRotM[i]) poseParity = false;
            if (readPosN[i] != pubPos[i] || readRotN[i] != pubRot[i]) poseParity = false;
        }
        Check(poseParity, "kinematics: pose buffer native/managed parity");
        AstraAnimationKinematics.ClearPoseBuffers();
        AstraAnimationKinematics.ClearPoseBuffersManaged();

        // Spring chain: native vs managed on identical inputs.
        for (int trial = 0; trial < 4; trial++)
        {
            int nodes = 3 + trial;
            var springN = new AstraSpringNodeState[nodes];
            var springM = new AstraSpringNodeState[nodes];
            for (int i = 0; i < nodes; i++)
            {
                springN[i] = new AstraSpringNodeState
                {
                    Pos = new Vector3(0f, 1.0f - i * 0.3f, 0f),
                    PrevPos = new Vector3(0f, 1.0f - i * 0.3f, 0f),
                    RestLocalDir = new Vector3(0f, -1f, 0f),
                    Length = 0.3f + 0.01f * i,
                    Stiffness = 220f + trial * 40f,
                    Damping = 8f + trial,
                    GravityScale = 1f,
                };
                springM[i] = springN[i];
            }
            var rootPos = new Vector3(0f, 1f, 0f);
            var rootRot = Quaternion.CreateFromAxisAngle(Vector3.UnitX, 0.1f * trial);
            var wind = new Vector3(0.5f * trial, 0f, 0.25f * trial);
            AstraAnimationKinematics.SolveSpringChain(springN, rootPos, rootRot, 1f / 60f, wind);
            AstraAnimationKinematics.SolveSpringChainManaged(springM, rootPos, rootRot, 1f / 60f, wind);
            bool ok = true;
            for (int i = 0; i < nodes && ok; i++)
            {
                var dn = springN[i].Pos - springM[i].Pos;
                ok = dn.Length() < Tolerance;
            }
            if (!ok) { Check(false, $"kinematics: spring chain parity trial {trial}"); break; }
        }

        // Twist bones: native vs managed (compare via dot to ignore double cover).
        {
            int count = 6;
            var srcN = new Quaternion[count];
            var srcM = new Quaternion[count];
            var weights = new float[count];
            var outN = new Quaternion[count];
            var outM = new Quaternion[count];
            for (int i = 0; i < count; i++)
            {
                srcN[i] = Quaternion.CreateFromAxisAngle(new Vector3(0.2f, 1f, -0.3f), (float)i * 0.35f);
                srcM[i] = srcN[i];
                weights[i] = (float)i / (count - 1f);
            }
            AstraAnimationKinematics.SolveTwistBones(srcN, weights, outN);
            AstraAnimationKinematics.SolveTwistBonesManaged(srcM, weights, outM, count);
            bool ok = true;
            for (int i = 0; i < count && ok; i++)
                ok = Math.Abs(Quaternion.Dot(Quaternion.Normalize(outN[i]), Quaternion.Normalize(outM[i]))) > 1f - 1e-6f;
            Check(ok, "kinematics: twist bones native/managed parity");
        }

        // FK retarget: native vs managed.
        {
            const int Src = 5;
            const int Dst = 6;
            var srcLocal = new Quaternion[Src];
            var srcRest = new Quaternion[Src];
            var dstRest = new Quaternion[Dst];
            var map = new int[Dst];
            for (int i = 0; i < Src; i++)
            {
                srcLocal[i] = Quaternion.CreateFromAxisAngle(Vector3.UnitX, 0.1f + 0.05f * i);
                srcRest[i] = Quaternion.CreateFromAxisAngle(Vector3.UnitY, 0.05f * i);
            }
            for (int i = 0; i < Dst; i++)
            {
                dstRest[i] = Quaternion.CreateFromAxisAngle(Vector3.UnitZ, -0.07f * i);
                map[i] = i % Src;
            }
            var retN = new Quaternion[Dst];
            var retM = new Quaternion[Dst];
            AstraAnimationKinematics.RetargetFk(srcLocal, srcRest, dstRest, map, retN);
            AstraAnimationKinematics.RetargetFkManaged(srcLocal, srcRest, dstRest, map, retM, Dst, Src);
            bool ok = true;
            for (int i = 0; i < Dst && ok; i++)
                ok = Math.Abs(Quaternion.Dot(Quaternion.Normalize(retN[i]), Quaternion.Normalize(retM[i]))) > 1f - 1e-6f;
            Check(ok, "kinematics: retarget FK native/managed parity");
        }

        // Two-bone IK: native vs managed.
        {
            var root = new Vector3(0f, 0f, 0f);
            var mid = new Vector3(0f, 0.6f, 0f);
            var end = new Vector3(0f, 1.1f, 0f);
            var target = new Vector3(0.5f, 0.9f, 0.1f);
            var pole = new Vector3(0f, 0.6f, 0.8f);
            AstraAnimationKinematics.SolveTwoBoneIk(root, mid, end, target, pole, out Vector3 mN, out Vector3 eN);
            AstraAnimationKinematics.SolveTwoBoneIkManaged(root, mid, end, target, pole, out Vector3 mM, out Vector3 eM);
            Check((mN - mM).Length() < Tolerance && (eN - eM).Length() < Tolerance, "kinematics: two-bone IK native/managed parity");
        }

        // Traversal kinematics: all modes, native vs managed.
        for (int mode = 0; mode < 6; mode++)
        {
            var input = new AstraTraversalKinematicsInput
            {
                Mode = mode,
                VelX = 3f + mode * 0.5f,
                VelY = 0.2f * mode,
                VelZ = 1.5f,
                FwdX = 0f,
                FwdY = 0f,
                FwdZ = 1f,
                GroundNx = 0f,
                GroundNy = 1f,
                GroundNz = 0f,
                LedgeHeightM = 0.6f,
                Dt = 1f / 60f,
            };
            var outN = AstraAnimationKinematics.SolveTraversalKinematics(in input);
            var outM = AstraAnimationKinematics.SolveTraversalKinematicsManaged(in input);
            bool ok = Math.Abs(outN.PelvisOffsetY - outM.PelvisOffsetY) < Tolerance
                && Math.Abs(outN.SpinePitchRad - outM.SpinePitchRad) < Tolerance
                && Math.Abs(outN.SpineRollRad - outM.SpineRollRad) < Tolerance
                && Math.Abs(outN.ActiveRagdollStiffnessScale - outM.ActiveRagdollStiffnessScale) < Tolerance
                && Math.Abs(outN.ActiveRagdollDampingScale - outM.ActiveRagdollDampingScale) < Tolerance
                && Math.Abs(outN.HitImpulseGain - outM.HitImpulseGain) < Tolerance;
            if (!ok) { Check(false, $"kinematics: traversal parity mode {mode}"); break; }
        }

        // ABP pose blending: native vs managed.
        {
            const int Bones2 = 6;
            var posA = new Vector3[Bones2];
            var posB = new Vector3[Bones2];
            var rotA = new Quaternion[Bones2];
            var rotB = new Quaternion[Bones2];
            for (int i = 0; i < Bones2; i++)
            {
                posA[i] = new Vector3(Next(), Next(), Next());
                posB[i] = new Vector3(Next(), Next(), Next());
                rotA[i] = Quaternion.CreateFromAxisAngle(Vector3.UnitY, 0.1f * i);
                rotB[i] = Quaternion.CreateFromAxisAngle(Vector3.UnitX, 0.2f * i);
            }
            var outPosN = new Vector3[Bones2];
            var outRotN = new Quaternion[Bones2];
            var outPosM = new Vector3[Bones2];
            var outRotM = new Quaternion[Bones2];
            const float Alpha = 0.3f;
            AstraAnimGraphEvaluator.BlendPoses(posA, rotA, posB, rotB, Alpha, outPosN, outRotN);
            AstraAnimGraphEvaluator.BlendPosesManaged(posA, rotA, posB, rotB, Alpha, outPosM, outRotM, Bones2);
            bool ok = true;
            for (int i = 0; i < Bones2 && ok; i++)
            {
                if ((outPosN[i] - outPosM[i]).Length() >= Tolerance) ok = false;
                if (ok) ok = Math.Abs(Quaternion.Dot(Quaternion.Normalize(outRotN[i]), Quaternion.Normalize(outRotM[i]))) > 1f - 1e-6f;
            }
            Check(ok, "abp: blend poses native/managed parity");
        }

        // BlendSpace2D: native vs managed.
        {
            const int Cells = 8;
            var sx = new float[Cells];
            var sy = new float[Cells];
            for (int i = 0; i < Cells; i++)
            {
                sx[i] = (float)i / (Cells - 1f) - 0.5f;
                sy[i] = 0.4f * MathF.Sin(i * 1.7f);
            }
            var wN = new float[Cells];
            var wM = new float[Cells];
            AstraAnimGraphEvaluator.EvalBlendSpace2D(sx, sy, 0.15f, 0.2f, wN);
            AstraAnimGraphEvaluator.EvalBlendSpace2DManaged(sx, sy, 0.15f, 0.2f, wM, Cells);
            bool ok = true;
            float sumN = 0f, sumM = 0f;
            for (int i = 0; i < Cells && ok; i++)
            {
                if (Math.Abs(wN[i] - wM[i]) >= 1e-4f) ok = false;
                sumN += wN[i];
                sumM += wM[i];
            }
            Check(ok && Math.Abs(sumN - 1f) < 1e-3f && Math.Abs(sumM - 1f) < 1e-3f, "abp: blendspace2d native/managed parity");
        }
    private void CheckAbpConditionsAndStates()
    {
        // A transition condition must mean the same thing on every machine.
        var previous = System.Globalization.CultureInfo.CurrentCulture;
        try
        {
            System.Globalization.CultureInfo.CurrentCulture = new System.Globalization.CultureInfo("de-DE");
            var parameters = new System.Collections.Generic.Dictionary<string, double> { ["speed"] = 1.0 };
            Check(Astra.Animation.AstraAnimGraphEvaluator.EvalCondition("speed > 0.25", parameters), "ABP condition is culture independent");
        }
        finally
        {
            System.Globalization.CultureInfo.CurrentCulture = previous;
        }

        // A transition may only enter a state the machine owns.
        var blueprint = Astra.Animation.AstraAnimBlueprint.CreateDefaultTemplate();
        var machine = blueprint.StateMachines[0];
        machine.Transitions.Add(new Astra.Animation.AstraAbpTransition { Id = "tr_missing", FromStateId = "st_idle", ToStateId = "st_missing", ConditionExpr = "true" });
        var runtime = new Astra.Animation.AstraAbpRuntimeInstance(blueprint);
        runtime.Step(0.016f);
        Check(runtime.ActiveStates[machine.Id] == "st_idle", "ABP ignores transitions to unknown states");

        // An unknown entry state falls back to a state the machine owns.
        machine.Transitions.RemoveAt(machine.Transitions.Count - 1);
        machine.EntryStateId = "st_missing";
        runtime = new Astra.Animation.AstraAbpRuntimeInstance(blueprint);
        Check(runtime.ActiveStates[machine.Id] == "st_idle", "ABP falls back when the entry state is unknown");
    }

    private unsafe void RunBenchmark(ApplyPoseFn apply)
    {
        const int bones = 85;
        const int iterations = 3000;
        var target = new Skeleton3D();
        AddChild(target);
        var positions = new Vector3[bones];
        var rotations = new Quaternion[bones];
        for (int i = 0; i < bones; i++)
        {
            target.AddBone($"bone_{i}");
            positions[i] = new Vector3(i * .001f, .01f, -.02f);
            rotations[i] = Quaternion.Identity;
        }

        long MeasureNative()
        {
            var watch = Stopwatch.StartNew();
            for (int iteration = 0; iteration < iterations; iteration++)
            {
                fixed (Vector3* pp = positions)
                fixed (Quaternion* pr = rotations)
                {
                    if (apply(target.GetInstanceId(), pp, pr, bones) != 0)
                        throw new InvalidOperationException("Native benchmark pose failed");
                }
            }
            return watch.ElapsedTicks;
        }

        long MeasureManaged()
        {
            var watch = Stopwatch.StartNew();
            for (int iteration = 0; iteration < iterations; iteration++)
            {
                for (int bone = 0; bone < bones; bone++)
                {
                    var p = positions[bone];
                    var q = rotations[bone];
                    target.SetBonePosePosition(bone, new GVector3(p.X, p.Y, p.Z));
                    target.SetBonePoseRotation(bone, new GQuaternion(q.X, q.Y, q.Z, q.W));
                }
            }
            return watch.ElapsedTicks;
        }

        MeasureNative();
        MeasureManaged();
        for (int sample = 0; sample < 3; sample++)
        {
            long nativeTicks;
            long managedTicks;
            if ((sample & 1) == 0)
            {
                nativeTicks = MeasureNative();
                managedTicks = MeasureManaged();
            }
            else
            {
                managedTicks = MeasureManaged();
                nativeTicks = MeasureNative();
            }
            double microseconds = 1_000_000.0 / Stopwatch.Frequency / iterations;
            GD.Print($"ASTRA_BENCH bones={bones} iterations={iterations} native_us={nativeTicks * microseconds:F3} managed_us={managedTicks * microseconds:F3}");
        }
        target.QueueFree();
    }
}
