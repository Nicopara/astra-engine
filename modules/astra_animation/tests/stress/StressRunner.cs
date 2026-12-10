using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text.Json;
using Astra.Animation;
using Godot;
using Numerics = System.Numerics;

namespace Astra.Animation.Stress;

/// <summary>
/// Stress scene for the animation module. It builds a grid of skeletons and drives them
/// through the pose path the game uses, then reports per-frame cost statistics as JSON.
/// Later phases of the active ragdoll plan add the ragdoll and its passes to this scene.
/// </summary>
public sealed partial class StressRunner : Node
{
    private int _count = 1;
    private double _seconds = 5;
    private int _bones = 85;
    private readonly double _warmupSeconds = 1;
    private string _outPath = "";
    private double _budgetMainMs = -1;
    private double _budgetGpuMs = -1;

    private readonly List<Skeleton3D> _skeletons = new();
    private Numerics.Vector3[] _positions = Array.Empty<Numerics.Vector3>();
    private Numerics.Quaternion[] _rotations = Array.Empty<Numerics.Quaternion>();
    private readonly Dictionary<string, List<double>> _samples = new();
    private double _elapsed;
    private double _poseWriteMs;
    private long _lastFrameTicks;
    private bool _finished;

    public override void _Ready()
    {
        if (!ParseArguments())
        {
            GetTree().Quit(2);
            return;
        }
        _positions = new Numerics.Vector3[_bones];
        _rotations = new Numerics.Quaternion[_bones];
        for (int i = 0; i < _count; i++)
            _skeletons.Add(BuildSkeleton(i));
        GD.Print($"STRESS start count={_count} bones={_bones} seconds={_seconds} poseBatch={AstraAnimationAbi.IsAvailable}");
    }

    public override void _PhysicsProcess(double delta)
    {
        if (_finished)
            return;
        if (_elapsed > _warmupSeconds)
        {
            long start = Stopwatch.GetTimestamp();
            for (int b = 0; b < _bones; b++)
                _rotations[b] = Numerics.Quaternion.CreateFromAxisAngle(Numerics.Vector3.UnitX, (float)(Math.Sin(_elapsed * 6 + b * 0.2) * 0.3));
            for (int s = 0; s < _count; s++)
            {
                AstraAnimationResult result = AstraAnimationAbi.ApplyPose(_skeletons[s], _positions, _rotations);
                if (result != AstraAnimationResult.Success)
                {
                    GD.PushError($"STRESS pose submission failed: {result}");
                    GetTree().Quit(2);
                    return;
                }
            }
            _poseWriteMs = (Stopwatch.GetTimestamp() - start) * 1000.0 / Stopwatch.Frequency;
        }
        _elapsed += delta;
        if (_elapsed >= _warmupSeconds + _seconds)
            Finish();
    }

    public override void _Process(double delta)
    {
        long now = Stopwatch.GetTimestamp();
        double frameMs = _lastFrameTicks == 0 ? 0 : (now - _lastFrameTicks) * 1000.0 / Stopwatch.Frequency;
        _lastFrameTicks = now;
        if (_finished || _elapsed <= _warmupSeconds)
            return;
        Sample("frame_ms", frameMs);
        Sample("engine_process_ms", Performance.GetMonitor(Performance.Monitor.TimeProcess) * 1000.0);
        Sample("engine_physics_ms", Performance.GetMonitor(Performance.Monitor.TimePhysicsProcess) * 1000.0);
        Sample("render_setup_cpu_ms", RenderingServer.GetFrameSetupTimeCpu());
        Sample("pose_write_ms", _poseWriteMs);
        Sample("render_gpu_ms", RenderingServer.ViewportGetMeasuredRenderTimeGpu(GetViewport().GetViewportRid()));
    }

    private void Sample(string name, double value)
    {
        if (!double.IsFinite(value))
            return;
        if (!_samples.TryGetValue(name, out List<double>? values))
            _samples[name] = values = new List<double>();
        values.Add(value);
    }

    private Skeleton3D BuildSkeleton(int index)
    {
        var skeleton = new Skeleton3D { Name = $"Skeleton{index}" };
        for (int i = 0; i < _bones; i++)
            skeleton.AddBone($"bone_{i}");
        for (int i = 0; i < _bones; i++)
        {
            skeleton.SetBoneParent(i, i == 0 ? -1 : i - 1);
            var rest = new Transform3D(Basis.Identity, i == 0 ? Vector3.Zero : new Vector3(0, 0.05f, 0));
            skeleton.SetBoneRest(i, rest);
            _positions[i] = new Numerics.Vector3(rest.Origin.X, rest.Origin.Y, rest.Origin.Z);
        }
        skeleton.ResetBonePoses();
        skeleton.Position = new Vector3((index % 8) * 0.6f, 0, (index / 8) * 0.6f);
        AddChild(skeleton);
        skeleton.AddChild(BuildSkinnedMesh(skeleton));
        return skeleton;
    }

    // One two-vertex strip per bone, fully bound to that bone, so skinning and skeleton
    // uploads run for every skeleton.
    private static MeshInstance3D BuildSkinnedMesh(Skeleton3D skeleton)
    {
        int bones = skeleton.GetBoneCount();
        var vertices = new List<Vector3>();
        var normals = new List<Vector3>();
        var boneIds = new List<int>();
        var weights = new List<float>();
        var indices = new List<int>();
        for (int i = 0; i < bones; i++)
        {
            float y = i * 0.05f;
            int first = vertices.Count;
            vertices.Add(new Vector3(-0.08f, y, 0));
            vertices.Add(new Vector3(0.08f, y, 0));
            normals.Add(Vector3.Forward);
            normals.Add(Vector3.Forward);
            boneIds.AddRange(new[] { i, 0, 0, 0, i, 0, 0, 0 });
            weights.AddRange(new[] { 1f, 0f, 0f, 0f, 1f, 0f, 0f, 0f });
            if (i > 0)
                indices.AddRange(new[] { first - 2, first - 1, first, first - 1, first + 1, first });
        }
        var arrays = new Godot.Collections.Array();
        arrays.Resize((int)Mesh.ArrayType.Max);
        arrays[(int)Mesh.ArrayType.Vertex] = vertices.ToArray();
        arrays[(int)Mesh.ArrayType.Normal] = normals.ToArray();
        arrays[(int)Mesh.ArrayType.Bones] = boneIds.ToArray();
        arrays[(int)Mesh.ArrayType.Weights] = weights.ToArray();
        arrays[(int)Mesh.ArrayType.Index] = indices.ToArray();
        var mesh = new ArrayMesh();
        mesh.AddSurfaceFromArrays(Mesh.PrimitiveType.Triangles, arrays);

        var skin = new Skin();
        skin.SetBindCount(bones);
        for (int i = 0; i < bones; i++)
        {
            skin.SetBindBone(i, i);
            skin.SetBindPose(i, skeleton.GetBoneGlobalRest(i).AffineInverse());
        }
        return new MeshInstance3D { Mesh = mesh, Skin = skin, Skeleton = new NodePath("..") };
    }

    private bool ParseArguments()
    {
        foreach (string argument in OS.GetCmdlineUserArgs())
        {
            if (!argument.StartsWith("--", StringComparison.Ordinal))
                continue;
            string[] pair = argument[2..].Split('=', 2);
            string value = pair.Length == 2 ? pair[1] : "true";
            switch (pair[0])
            {
                case "count": _count = int.Parse(value); break;
                case "seconds": _seconds = double.Parse(value, System.Globalization.CultureInfo.InvariantCulture); break;
                case "bones": _bones = int.Parse(value); break;
                case "out": _outPath = value; break;
                case "budget-main-ms": _budgetMainMs = double.Parse(value, System.Globalization.CultureInfo.InvariantCulture); break;
                case "budget-gpu-ms": _budgetGpuMs = double.Parse(value, System.Globalization.CultureInfo.InvariantCulture); break;
                default:
                    GD.PushError($"STRESS unknown argument {argument}. Options: --count --seconds --bones --out --budget-main-ms --budget-gpu-ms");
                    return false;
            }
        }
        return _count >= 0 && _bones > 0 && _seconds > 0;
    }

    private void Finish()
    {
        _finished = true;
        var report = new Dictionary<string, object>
        {
            ["skeletons"] = _count,
            ["bonesPerSkeleton"] = _bones,
            ["frames"] = _samples.TryGetValue("frame_ms", out List<double>? frames) ? frames.Count : 0,
            ["poseBatchAvailable"] = AstraAnimationAbi.IsAvailable,
            ["statisticsMs"] = Summarize(),
        };
        string json = JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true });
        string path = string.IsNullOrEmpty(_outPath)
            ? ProjectSettings.GlobalizePath($"user://stress_report_{_count}.json")
            : Path.GetFullPath(_outPath);
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        File.WriteAllText(path, json);
        GD.Print($"STRESS_REPORT {path}");
        foreach (KeyValuePair<string, Dictionary<string, double>> entry in Summarize())
            GD.Print($"STRESS {entry.Key}: p50={entry.Value["p50"]:F3} p95={entry.Value["p95"]:F3} p99={entry.Value["p99"]:F3} max={entry.Value["max"]:F3}");

        bool over = false;
        if (_budgetMainMs > 0 && _samples.ContainsKey("pose_write_ms"))
        {
            double p95 = Summarize()["pose_write_ms"]["p95"];
            bool failed = p95 > _budgetMainMs;
            GD.Print($"STRESS budget main: pose_write p95 {p95:F3} ms vs {_budgetMainMs:F3} ms -> {(failed ? "FAIL" : "ok")}");
            over |= failed;
        }
        if (_budgetGpuMs > 0 && _samples.TryGetValue("render_gpu_ms", out List<double>? gpu) && gpu.Count > 0 && gpu.Max() > 0)
        {
            double p95 = Summarize()["render_gpu_ms"]["p95"];
            bool failed = p95 > _budgetGpuMs;
            GD.Print($"STRESS budget gpu: render p95 {p95:F3} ms vs {_budgetGpuMs:F3} ms -> {(failed ? "FAIL" : "ok")}");
            over |= failed;
        }
        else if (_budgetGpuMs > 0)
            GD.Print("STRESS budget gpu: no GPU timing available (run without --headless); not checked");
        GetTree().Quit(over ? 1 : 0);
    }

    private Dictionary<string, Dictionary<string, double>> Summarize()
    {
        var result = new Dictionary<string, Dictionary<string, double>>();
        foreach (KeyValuePair<string, List<double>> entry in _samples)
        {
            if (entry.Value.Count == 0)
                continue;
            List<double> sorted = new(entry.Value);
            sorted.Sort();
            double At(double q) => sorted[Math.Min(sorted.Count - 1, (int)Math.Floor(q * sorted.Count))];
            result[entry.Key] = new Dictionary<string, double>
            {
                ["min"] = sorted[0], ["p50"] = At(0.50), ["p95"] = At(0.95), ["p99"] = At(0.99), ["max"] = sorted[^1],
            };
        }
        return result;
    }
}
