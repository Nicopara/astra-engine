using System;
using System.Numerics;
using System.Text.Json.Nodes;
using Astra.Lod;
using Astra.Mcp;

// 1. Screen-size LOD evaluation & hysteresis
var inputs = new AstraLodEvalInput[]
{
    new() { PosX = 0f, PosY = 0f, PosZ = 10f, Radius = 1.0f, CurrentTier = 2, Enabled = 1 },
    new() { PosX = 0f, PosY = 0f, PosZ = 300f, Radius = 1.0f, CurrentTier = 0, Enabled = 1 },
};
var outputs = new AstraLodEvalOutput[2];
var evalParams = new AstraLodEvalParams
{
    CamX = 0f, CamY = 0f, CamZ = 0f,
    ViewportHeightPx = 1080f, TanHalfFov = 0.7f, LodBiasScale = 1.0f,
    HysteresisRatio = 0.12f,
    Tier0Px = 90f, Tier1Px = 45f, Tier2Px = 18f, Tier3Px = 6f,
};
int churn = AstraLodRuntime.EvaluateBatch(inputs, outputs, evalParams);
if (outputs[0].NewTier != 0 || outputs[1].NewTier != 4 || churn != 2)
    throw new Exception($"LOD eval mismatch: t0={outputs[0].NewTier}, t1={outputs[1].NewTier}, churn={churn}");

// 2. Budget scaler EMA step
var bState = new AstraLodBudgetState { LodBiasScale = 1.0f, SmoothedMs = 16.67f, TargetMs = 16.67f, DynamicRenderScale = 1.0f, ShadowCascadeInterval = 4 };
var bParams = new AstraLodBudgetParams { Dt = 0.1f, MeasuredMs = 30.0f, TargetFps = 60f, MinBias = 0.4f, MaxBias = 1.2f, ScaleDownRate = 0.8f, ScaleUpRate = 0.25f, MinRenderScale = 0.75f, MaxRenderScale = 1.0f, EnableScaler = 1 };
AstraLodRuntime.StepBudget(ref bState, bParams);
if (bState.LodBiasScale >= 1.0f)
    throw new Exception($"Budget scaler did not scale down under 30ms load: {bState.LodBiasScale}");

// 3. 8-band impostor packing
var packIn = new AstraImpostorPackInput[]
{
    new() { PosX = 5f, PosY = 0f, PosZ = 12f, Yaw = 0.5f, DistanceSq = 169f, ClipDuration = 1.0f, AnimTime = 0.25f, RowIndex = 2, Eligible = 1 }
};
var packParams = new AstraImpostorPackParams { CamX = 0f, CamY = 1.7f, CamZ = 0f, Angles = 8, Elevations = 2, CrowdMode = 1, NearDistance = 10f, FarDistance = 200f, FadeWidth = 10f };
unsafe
{
    Matrix4x4 id = Matrix4x4.Identity;
    float* m = packParams.ToLocalM44;
    m[0] = id.M11; m[5] = id.M22; m[10] = id.M33; m[15] = id.M44;
}
var buf = new float[16];
int packed = AstraLodRuntime.PackImpostors(packIn, packParams, buf, 1);
if (packed != 1 || MathF.Abs(buf[13] - 0.25f) > 0.001f)
    throw new Exception($"Impostor pack mismatch: packed={packed}, phase={buf[13]}");

// 3b. Parallel entry points return what the serial ones do, including below and above their small-request cutoff.
//     Without a native host this covers the managed path; the native worker pool is covered by the standalone C++ test.
{
    var rng = new Random(1234);
    foreach (int count in new[] { 1, 2047, 2048, 4095, 4096, 16384 })
    {
        var evalInputs = new AstraLodEvalInput[count];
        var evalSerial = new AstraLodEvalOutput[count];
        var evalParallel = new AstraLodEvalOutput[count];
        for (int i = 0; i < count; i++)
        {
            evalInputs[i] = new AstraLodEvalInput
            {
                PosX = (float)rng.NextDouble() * 400f - 200f, PosY = 1f, PosZ = (float)rng.NextDouble() * 400f,
                Radius = 1f, CurrentTier = rng.Next(0, 5), Enabled = (byte)(i % 4 == 0 ? 0 : 1),
            };
        }
        int evalChurn = AstraLodRuntime.EvaluateBatch(evalInputs, evalSerial, evalParams);
        int parallelChurn = AstraLodRuntime.EvaluateBatchParallel(evalInputs, evalParallel, evalParams);
        if (evalChurn != parallelChurn || !evalSerial.AsSpan().SequenceEqual(evalParallel))
            throw new Exception($"Parallel LOD evaluation differs from the serial one at count {count}");

        var packInputs = new AstraImpostorPackInput[count];
        for (int i = 0; i < count; i++)
        {
            packInputs[i] = new AstraImpostorPackInput
            {
                PosX = i * 0.5f, PosY = 0f, PosZ = 12f, Yaw = 0.5f, DistanceSq = 169f,
                ClipDuration = 1f, AnimTime = 0.25f, RowIndex = 2, Eligible = (byte)(i % 3 == 0 ? 1 : 0),
            };
        }
        var serialBuffer = new float[count * 16];
        var parallelBuffer = new float[count * 16];
        int serialWritten = AstraLodRuntime.PackImpostors(packInputs, packParams, serialBuffer, count);
        int parallelWritten = AstraLodRuntime.PackImpostorsParallel(packInputs, packParams, parallelBuffer, count);
        if (serialWritten != parallelWritten || !serialBuffer.AsSpan().SequenceEqual(parallelBuffer))
            throw new Exception($"Parallel impostor packing differs from the serial one at count {count}");

        int truncated = AstraLodRuntime.PackImpostorsParallel(packInputs, packParams, parallelBuffer, count / 2);
        if (truncated != Math.Min(serialWritten, count / 2))
            throw new Exception($"Parallel impostor packing ignored maxInstances at count {count}: {truncated}");
    }
}

// 4. Unity-like AstraLodGroup evaluation & ForceLOD
var lodGroup = new AstraLodGroup { Size = 2.0f };
lodGroup.SetLODs(new AstraLodLevel(0.10f), new AstraLodLevel(0.04f), new AstraLodLevel(0.015f));
int nearLod = lodGroup.Evaluate(Vector3.Zero, new Vector3(0f, 0f, 5f), 0.7f);
int farLod = lodGroup.Evaluate(Vector3.Zero, new Vector3(0f, 0f, 40f), 0.7f);
lodGroup.ForceLOD(2);
int forcedLod = lodGroup.Evaluate(Vector3.Zero, new Vector3(0f, 0f, 5f), 0.7f);
if (nearLod != 0 || farLod < 1 || forcedLod != 2)
    throw new Exception($"AstraLodGroup mismatch: near={nearLod}, far={farLod}, forced={forcedLod}");

// 5. Structured Voxel LOD telemetry snapshot round-trip & MCP payload
var snapshot = new VoxelLodTelemetrySnapshot
{
    Active = true,
    Rings = 5,
    SimulatedChunks = 12,
    Lod0PhysicsBodies = 3,
    Lod1HeightfieldBodies = 4,
    ActiveMeshingWorkers = 2,
    ArchArchetypes = 9,
};
var roundTrip = VoxelLodTelemetrySnapshot.FromJson(snapshot.ToJsonObject());
if (!roundTrip.Active || roundTrip.Rings != 5 ||
    roundTrip.SimulatedChunks != 12 ||
    roundTrip.Lod0PhysicsBodies != 3 ||
    roundTrip.Lod1HeightfieldBodies != 4 ||
    roundTrip.ActiveMeshingWorkers != 2 ||
    roundTrip.ArchArchetypes != 9)
{
    throw new Exception(
        $"Voxel LOD telemetry round-trip mismatch: active={roundTrip.Active}, rings={roundTrip.Rings}, " +
        $"simulated={roundTrip.SimulatedChunks}, lod0={roundTrip.Lod0PhysicsBodies}, " +
        $"lod1={roundTrip.Lod1HeightfieldBodies}, workers={roundTrip.ActiveMeshingWorkers}, " +
        $"archetypes={roundTrip.ArchArchetypes}");
}

var registry = new AstraMcpToolRegistry();
AstraLodMcp.Register(registry);
AstraLodMcp.VoxelLodSource = new FakeVoxelLodTelemetrySource();
try
{
    if (!registry.TryGetOperation("lod_voxel_get_telemetry", out var telemetryOp) || telemetryOp.RichHandler == null)
        throw new Exception("lod_voxel_get_telemetry was not registered");

    AstraMcpToolResult result = telemetryOp.RichHandler(new JsonObject());
    JsonObject payload = result.Payload?.AsObject() ?? throw new Exception("lod_voxel_get_telemetry returned no payload");
    if (payload["simulatedChunks"]?.GetValue<int>() != 12 ||
        payload["lod0PhysicsBodies"]?.GetValue<int>() != 3 ||
        payload["lod1HeightfieldBodies"]?.GetValue<int>() != 4 ||
        payload["activeMeshingWorkers"]?.GetValue<int>() != 2 ||
        payload["archArchetypes"]?.GetValue<int>() != 9)
    {
        throw new Exception(
            $"lod_voxel_get_telemetry payload mismatch: simulated={payload["simulatedChunks"]}, " +
            $"lod0={payload["lod0PhysicsBodies"]}, lod1={payload["lod1HeightfieldBodies"]}, " +
            $"workers={payload["activeMeshingWorkers"]}, archetypes={payload["archArchetypes"]}");
    }
}
finally
{
    AstraLodMcp.VoxelLodSource = null;
}

Console.WriteLine("AstraLodTests: ALL PASSED");

sealed class FakeVoxelLodTelemetrySource : IVoxelLodTelemetrySource
{
    public JsonObject GetVoxelLodTelemetryJson() => new()
    {
        ["ok"] = true,
        ["active"] = true,
        ["rings"] = 5,
        ["simulatedChunks"] = 12,
        ["lod0PhysicsBodies"] = 3,
        ["lod1HeightfieldBodies"] = 4,
        ["activeMeshingWorkers"] = 2,
        ["archArchetypes"] = 9,
    };

    public JsonObject SetVoxelLodDebug(bool? debugColors, bool? voxyMicroDetail, bool flushCache) => new()
    {
        ["ok"] = true,
    };
}
