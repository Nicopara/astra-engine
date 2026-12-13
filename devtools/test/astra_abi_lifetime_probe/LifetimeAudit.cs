using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Reflection;
using Astra.Dsp;
using Astra.HordeNav;
using Astra.Net;
using Godot;

public partial class LifetimeAudit : Node
{
    private const int WarmupIterations = 128;
    private const int MeasuredIterations = 2048;
    private const long MaximumResidualBytes = 4L * 1024 * 1024;
    private readonly List<string> _failures = new();

    public override void _Ready()
    {
        try
        {
            Process.GetCurrentProcess().PriorityClass = ProcessPriorityClass.BelowNormal;
        }
        catch (Exception) { }
        Input.MouseMode = Input.MouseModeEnum.Visible;
        CallDeferred(MethodName.Run);
    }

    public void Run()
    {
        CheckHordeParity();
        CheckOwner("horde_flow", () => AstraHordeNav.CreateFlowField(32, 32, 2f, 2, System.Numerics.Vector2.Zero), owner =>
        {
            ((AstraFlowField)owner).SetCellCost(3, 3, AstraFlowField.CostImpassable);
            return ((AstraFlowField)owner).IsNativeBacked;
        }, true);
        CheckOwner("horde_hash", () => new AstraSpatialHash(), owner =>
        {
            ((AstraSpatialHash)owner).Insert(new AstraSpatialRecord { EntityId = 1, PosX = 1, PosZ = 2, Radius = 0.5f });
            return ((AstraSpatialHash)owner).IsNativeBacked;
        }, true);
        CheckOwner("dsp_bubble", () => new AstraBubbleSynth(), owner =>
        {
            ((AstraBubbleSynth)owner).TriggerShot(1f);
            return ((AstraBubbleSynth)owner).IsNativeBacked;
        }, true);
        CheckOwner("dsp_rig", () => new AstraDoomRig(), owner =>
        {
            ((AstraDoomRig)owner).Reset();
            return ((AstraDoomRig)owner).IsNativeBacked;
        }, true);
        CheckOwner("net_sim", () => new NetSimulator(123), owner =>
        {
            var simulator = (NetSimulator)owner;
            simulator.Configure(NetSimProfile.Broadband);
            simulator.Enqueue(0, 1, new byte[] { 1, 2, 3 });
            var field = typeof(NetSimulator).GetField("_nativeId", BindingFlags.Instance | BindingFlags.NonPublic);
            return field is not null && field.GetValue(simulator) is long nativeId && nativeId != 0;
        }, false);

        Console.WriteLine($"ABI_LIFETIME_AUDIT|TOTAL|owners=5|failures={_failures.Count}");
        GetTree().Quit(_failures.Count == 0 ? 0 : 1);
    }

    private void CheckHordeParity()
    {
        using var grid = AstraHordeNav.CreateFlowField(32, 32, 2f, 2, System.Numerics.Vector2.Zero);
        grid.StampBoxCost(2f, -4f, 0.5f, 10f, AstraFlowField.CostImpassable);
        grid.StampCircleCost(4f, 4f, 5f, AstraFlowField.CostImpassable);
        grid.SetChannelGoal(0, new System.Numerics.Vector3(10f, 0f, 0f), rebuildNow: true);
        grid.SetChannelGoal(1, new System.Numerics.Vector3(-12f, 0f, -12f), rebuildNow: true);
        int total = grid.Width * grid.Height;
        var cost = new byte[total];
        var integration = new int[total];
        var vectors = new System.Numerics.Vector2[total];
        Check(grid.CopyCostField(cost) == total, "horde parity: cost copy");
        Check(grid.CopyChannelIntegration(0, integration) == total, "horde parity: channel 0 integration copy");
        Check(grid.CopyChannelIntegration(1, integration) == total, "horde parity: channel 1 integration copy");
        Check(grid.CopyChannelFlowVectors(0, vectors) == total, "horde parity: flow-vector copy");

        uint hash = 2166136261;
        for (int i = 0; i < cost.Length; i++) hash = (hash ^ cost[i]) * 16777619;
        for (int i = 0; i < integration.Length; i++) hash = Mix(hash, integration[i]);
        for (int i = 0; i < vectors.Length; i++) hash = Mix(hash, vectors[i] != System.Numerics.Vector2.Zero ? 1 : 0);
        if (!grid.TryGetChannelInfo(0, out var channel0) || !grid.TryGetChannelInfo(1, out var channel1))
        {
            Check(false, "horde parity: channel info");
            return;
        }
        hash = Mix(hash, channel0.ReachableCellCount);
        hash = Mix(hash, channel1.ReachableCellCount);
        hash = Mix(hash, grid.ImpassableCellCount);
        string digest = hash.ToString("x8");
        Console.WriteLine($"ABI_HORDE_PARITY|digest={digest}|expected=53e37408");
        Check(digest == "53e37408", $"horde parity: native digest {digest} differs from managed digest");
    }

    private static uint Mix(uint hash, int value)
    {
        uint number = (uint)value;
        hash = (hash ^ number) * 16777619;
        return (hash ^ (number >> 16)) * 16777619;
    }

    private void CheckOwner(string name, Func<IDisposable> factory, Func<IDisposable, bool> use, bool hasFinalizer)
    {
        var nativeProbe = factory();
        bool native = use(nativeProbe);
        nativeProbe.Dispose();
        nativeProbe.Dispose();
        Check(native, $"{name}: native-backed in the editor");

        for (int i = 0; i < WarmupIterations; i++)
        {
            using var owner = factory();
            use(owner);
        }
        Collect();
        long before = PrivateBytes();
        for (int i = 0; i < MeasuredIterations; i++)
        {
            using var owner = factory();
            use(owner);
        }
        Collect();
        long disposeDelta = PrivateBytes() - before;
        Check(disposeDelta < MaximumResidualBytes, $"{name}: bounded memory after {MeasuredIterations} disposals ({disposeDelta} bytes)");

        long finalizerDelta = 0;
        if (hasFinalizer)
        {
            for (int i = 0; i < WarmupIterations; i++)
            {
                var warmup = factory();
                use(warmup);
            }
            Collect();
            long finalizerBefore = PrivateBytes();
            for (int i = 0; i < MeasuredIterations; i++)
            {
                var owner = factory();
                use(owner);
            }
            Collect();
            finalizerDelta = PrivateBytes() - finalizerBefore;
            Check(finalizerDelta < MaximumResidualBytes, $"{name}: bounded memory after finalizer cleanup ({finalizerDelta} bytes)");
        }

        Console.WriteLine(
            $"ABI_LIFETIME_AUDIT|{name}|native={native}|dispose_delta_bytes={disposeDelta}|finalizer_delta_bytes={finalizerDelta}");
    }

    private static long PrivateBytes() => Process.GetCurrentProcess().PrivateMemorySize64;

    private static void Collect()
    {
        for (int i = 0; i < 3; i++)
        {
            GC.Collect();
            GC.WaitForPendingFinalizers();
        }
    }

    private void Check(bool condition, string message)
    {
        if (condition) return;
        _failures.Add(message);
        Console.WriteLine($"ABI_LIFETIME_AUDIT|FAIL|{message}");
    }
}
