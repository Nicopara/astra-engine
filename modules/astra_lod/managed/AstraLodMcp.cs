#nullable enable
using System;
using System.Runtime.CompilerServices;
using System.Text.Json.Nodes;
using Astra.Mcp;

namespace Astra.Lod;

public interface IAstraLodTelemetrySource
{
    JsonObject GetTelemetryJson();
    void SetManualBias(float? bias);
    bool TrySampleTerrain(float x, float z, out float y, out float nx, out float ny, out float nz);
    float SampleFoliageConcealment(float x, float z, float maxConcealment);
}

public interface IVoxelLodTelemetrySource
{
    JsonObject GetVoxelLodTelemetryJson();
    JsonObject SetVoxelLodDebug(bool? debugColors, bool? voxyMicroDetail, bool flushCache);
}

public static class AstraLodMcp
{
    private static bool _hooked;
    public static IAstraLodTelemetrySource? TelemetrySource { get; set; }
    public static IVoxelLodTelemetrySource? VoxelLodSource { get; set; }

    [ModuleInitializer]
    internal static void AutoHook()
    {
        if (_hooked) return;
        _hooked = true;
        AstraMcpRuntime.OnServerCreated += srv => { if (srv?.Registry != null) Register(srv.Registry); };
        if (AstraMcpRuntime.Server?.Registry != null) Register(AstraMcpRuntime.Server.Registry);
    }

    private static JsonObject Schema(JsonObject props, params string[] required)
    {
        var req = new JsonArray();
        foreach (string r in required) req.Add(r);
        return new JsonObject
        {
            ["type"] = "object",
            ["properties"] = props,
            ["required"] = req,
            ["additionalProperties"] = false,
        };
    }

    public static void Register(AstraMcpToolRegistry registry)
    {
        if (registry == null) return;

        registry.RegisterTool(new AstraMcpToolDefinition(
            "lod_get_telemetry",
            "Read Astra.Lod telemetry: LOD bias scale, smoothed frame ms, tier counts (T0..T4), impostor count, and terrain/foliage cache stats.",
            Schema(new JsonObject()),
            _ =>
            {
                JsonObject payload = TelemetrySource?.GetTelemetryJson() ?? new JsonObject
                {
                    ["ok"] = true,
                    ["active"] = false,
                    ["nativeAbiAvailable"] = AstraLodRuntime.IsNativeAvailable,
                };
                return AstraMcpToolResult.Complete(payload);
            },
            category: "lod",
            tags: new[] { "lod", "impostor", "terrain", "foliage", "telemetry" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "lod_set_bias",
            "Override Astra.Lod bias scale (0.35..2.0) or pass auto=true to resume dynamic frame-time budget scaling.",
            Schema(new JsonObject
            {
                ["bias"] = new JsonObject { ["type"] = "number", ["minimum"] = 0.35, ["maximum"] = 2.0 },
                ["auto"] = new JsonObject { ["type"] = "boolean" },
            }),
            args =>
            {
                bool autoMode = args?["auto"]?.GetValue<bool>() ?? false;
                float? bias = autoMode ? null : (args?["bias"]?.GetValue<float>() ?? 1.0f);
                TelemetrySource?.SetManualBias(bias);
                return AstraMcpToolResult.Complete(new JsonObject
                {
                    ["ok"] = true,
                    ["auto"] = autoMode,
                    ["bias"] = bias ?? 1.0f,
                });
            },
            category: "lod",
            tags: new[] { "lod", "budget", "bias" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "lod_sample_terrain",
            "Sample cached 128m terrain heightfield at world (x, z) returning groundY, normal, and slopeDegrees with zero raycasts.",
            Schema(new JsonObject
            {
                ["x"] = new JsonObject { ["type"] = "number" },
                ["z"] = new JsonObject { ["type"] = "number" },
            }, "x", "z"),
            args =>
            {
                float x = args?["x"]?.GetValue<float>() ?? 0f;
                float z = args?["z"]?.GetValue<float>() ?? 0f;
                float y = 0f, nx = 0f, ny = 1f, nz = 0f;
                bool hit = TelemetrySource != null && TelemetrySource.TrySampleTerrain(x, z, out y, out nx, out ny, out nz);
                if (!hit)
                {
                    return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true, ["hit"] = false, ["x"] = x, ["z"] = z });
                }
                float slopeDeg = MathF.Acos(Math.Clamp(ny, -1f, 1f)) * (180f / MathF.PI);
                return AstraMcpToolResult.Complete(new JsonObject
                {
                    ["ok"] = true,
                    ["hit"] = true,
                    ["x"] = x,
                    ["z"] = z,
                    ["groundY"] = y,
                    ["normal"] = new JsonArray { nx, ny, nz },
                    ["slopeDegrees"] = slopeDeg,
                });
            },
            category: "lod",
            tags: new[] { "lod", "terrain", "heightfield" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "lod_sample_foliage_concealment",
            "Sample octahedral foliage stealth concealment [0..maxConcealment] at world (x, z).",
            Schema(new JsonObject
            {
                ["x"] = new JsonObject { ["type"] = "number" },
                ["z"] = new JsonObject { ["type"] = "number" },
                ["maxConcealment"] = new JsonObject { ["type"] = "number", ["minimum"] = 0, ["maximum"] = 1 },
            }, "x", "z"),
            args =>
            {
                float x = args?["x"]?.GetValue<float>() ?? 0f;
                float z = args?["z"]?.GetValue<float>() ?? 0f;
                float maxC = args?["maxConcealment"]?.GetValue<float>() ?? 1.0f;
                float c = TelemetrySource?.SampleFoliageConcealment(x, z, maxC) ?? 0f;
                return AstraMcpToolResult.Complete(new JsonObject
                {
                    ["ok"] = true,
                    ["x"] = x,
                    ["z"] = z,
                    ["concealment"] = c,
                });
            },
            category: "lod",
            tags: new[] { "lod", "foliage", "stealth" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "lod_voxel_get_telemetry",
            "Read 5-ring Arch ECS Voxel LOD streaming stats, SQLite cache hits/misses, and uploaded triangle counts.",
            Schema(new JsonObject()),
            _ =>
            {
                JsonObject payload = VoxelLodSource?.GetVoxelLodTelemetryJson() ?? new JsonObject
                {
                    ["ok"] = true,
                    ["active"] = false,
                    ["rings"] = 5,
                };
                return AstraMcpToolResult.Complete(payload);
            },
            category: "lod",
            tags: new[] { "lod", "voxel", "sqlite", "telemetry" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "lod_voxel_set_debug",
            "Toggle 5-ring Voxel LOD debug tint (F3), Voxy micro-detail (F4), or flush SQLite WAL cache.",
            Schema(new JsonObject
            {
                ["debugLodColors"] = new JsonObject { ["type"] = "boolean" },
                ["voxyMicroDetail"] = new JsonObject { ["type"] = "boolean" },
                ["flushCache"] = new JsonObject { ["type"] = "boolean" },
            }),
            args =>
            {
                bool? dbg = args?["debugLodColors"]?.GetValue<bool>();
                bool? micro = args?["voxyMicroDetail"]?.GetValue<bool>();
                bool flush = args?["flushCache"]?.GetValue<bool>() ?? false;
                JsonObject payload = VoxelLodSource?.SetVoxelLodDebug(dbg, micro, flush) ?? new JsonObject
                {
                    ["ok"] = true,
                    ["active"] = false,
                };
                return AstraMcpToolResult.Complete(payload);
            },
            category: "lod",
            tags: new[] { "lod", "voxel", "debug", "sqlite" }
        ));

        registry.SaveSnippet(new AstraMcpSavedSnippet
        {
            Name = "lod_voxel_inspect_and_tune",
            Description = "Code Mode pipeline: inspect 5-ring Voxel LOD telemetry, enable Voxy micro-detail, and flush SQLite cache.",
            Tags = new[] { "lod", "voxel", "sqlite" },
            Steps = JsonNode.Parse("[{\"tool\":\"lod_voxel_get_telemetry\",\"args\":{},\"saveAs\":\"before\"},{\"tool\":\"lod_voxel_set_debug\",\"args\":{\"voxyMicroDetail\":true,\"flushCache\":true},\"saveAs\":\"tuned\"}]")!.AsArray(),
            ReturnVars = new[] { "before", "tuned" },
        });
    }
}
