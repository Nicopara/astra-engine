using System;
using System.Diagnostics;
using Vector3 = System.Numerics.Vector3;
using Quaternion = System.Numerics.Quaternion;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using Godot;
using GQuaternion = Godot.Quaternion;
using GVector3 = Godot.Vector3;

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
        if (!NativeLibrary.TryGetExport(executable, "astra_animation_abi_version", out nint versionPtr)
            || !NativeLibrary.TryGetExport(executable, "astra_animation_apply_skeleton_pose_v2", out nint posePtr)
            || !NativeLibrary.TryGetExport(executable, "astra_animation_apply_skeleton_transforms_v2", out nint transformPtr)
            || !NativeLibrary.TryGetExport(executable, "astra_animation_apply_skeleton_pose", out nint v1Ptr))
        {
            GD.PrintErr("ASTRA_TEST required exports: FAIL");
            GetTree().Quit(1);
            return;
        }

        var version = Marshal.GetDelegateForFunctionPointer<VersionFn>(versionPtr);
        var apply = Marshal.GetDelegateForFunctionPointer<ApplyPoseFn>(posePtr);
        var transforms = Marshal.GetDelegateForFunctionPointer<ApplyTransformsFn>(transformPtr);
        var legacy = Marshal.GetDelegateForFunctionPointer<ApplyPoseFn>(v1Ptr);
        Check(version() == 2, "ABI version");
        Check(sizeof(Vector3) == 12 && sizeof(Quaternion) == 16 && sizeof(NativeTransform) == 48, "ABI layout");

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
