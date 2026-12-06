#nullable enable
using System;
using System.Runtime.CompilerServices;
using System.Text.Json.Nodes;
using Astra.Mcp;

namespace Astra.Voxel;

public interface IAstraVoxelTelemetrySource
{
    JsonObject GetTelemetryJson();
    bool TryCarveSphere(double wx, double wy, double wz, float radiusM);
    int SaveRegion(string directory);
    int LoadRegion(string directory);
}

public static class AstraVoxelMcp
{
    private static bool _hooked;
    public static IAstraVoxelTelemetrySource? TelemetrySource { get; set; }

#pragma warning disable CA2255
    [ModuleInitializer]
#pragma warning restore CA2255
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
            "voxel_get_telemetry",
            "Read 3D spherical voxel engine telemetry: native ABI status, edited chunk count, active mesh count, triangles, and edit count.",
            Schema(new JsonObject()),
            _ =>
            {
                JsonObject payload = TelemetrySource?.GetTelemetryJson() ?? new JsonObject
                {
                    ["ok"] = true,
                    ["active"] = false,
                    ["nativeAbiAvailable"] = AstraVoxelSystem.IsNativeAvailable,
                };
                return AstraMcpToolResult.Complete(payload);
            },
            category: "voxel",
            tags: new[] { "voxel", "planet", "sdf", "telemetry" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "voxel_carve_sphere",
            "Carve a 3D spherical crater into the active voxel planet at world coordinates (x, y, z) with radiusM.",
            Schema(new JsonObject
            {
                ["x"] = new JsonObject { ["type"] = "number" },
                ["y"] = new JsonObject { ["type"] = "number" },
                ["z"] = new JsonObject { ["type"] = "number" },
                ["radiusM"] = new JsonObject { ["type"] = "number", ["minimum"] = 0.5, ["maximum"] = 250.0 },
            }, "x", "y", "z", "radiusM"),
            args =>
            {
                double x = args?["x"]?.GetValue<double>() ?? 0;
                double y = args?["y"]?.GetValue<double>() ?? 0;
                double z = args?["z"]?.GetValue<double>() ?? 0;
                float r = args?["radiusM"]?.GetValue<float>() ?? 5f;
                bool ok = TelemetrySource?.TryCarveSphere(x, y, z, r) ?? false;
                return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = ok, ["radiusM"] = r });
            },
            category: "voxel",
            tags: new[] { "voxel", "carve", "crater", "destruction" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "voxel_save_region",
            "Persist all active voxel edits to .avox region files on disk.",
            Schema(new JsonObject
            {
                ["directory"] = new JsonObject { ["type"] = "string" },
            }, "directory"),
            args =>
            {
                string dir = args?["directory"]?.GetValue<string>() ?? "user://voxel_regions";
                int saved = TelemetrySource?.SaveRegion(dir) ?? 0;
                return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true, ["savedEdits"] = saved, ["directory"] = dir });
            },
            category: "voxel",
            tags: new[] { "voxel", "save", "persistence", "avox" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "voxel_load_region",
            "Load persisted .avox voxel region files from disk and remesh affected chunks.",
            Schema(new JsonObject
            {
                ["directory"] = new JsonObject { ["type"] = "string" },
            }, "directory"),
            args =>
            {
                string dir = args?["directory"]?.GetValue<string>() ?? "user://voxel_regions";
                int loaded = TelemetrySource?.LoadRegion(dir) ?? 0;
                return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true, ["loadedEdits"] = loaded, ["directory"] = dir });
            },
            category: "voxel",
            tags: new[] { "voxel", "load", "persistence", "avox" }
        ));
        registry.SaveSnippet(new AstraMcpSavedSnippet
        {
            Name = "voxel_biome_grass_probe",
            Description = "Code Mode pipeline: inspect voxel telemetry and verify native/managed SDF status.",
            Tags = new[] { "voxel", "biome", "grass" },
            Steps = JsonNode.Parse("[{\"tool\":\"voxel_get_telemetry\",\"args\":{},\"saveAs\":\"vox\"}]")!.AsArray(),
            ReturnVars = new[] { "vox" },
        });
    }
}
