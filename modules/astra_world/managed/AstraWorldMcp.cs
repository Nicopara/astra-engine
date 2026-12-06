#nullable enable
using System;
using System.Runtime.CompilerServices;
using System.Text.Json.Nodes;
using Astra.Mcp;

namespace Astra.World;

public interface IAstraWorldTelemetrySource
{
    JsonObject GetWorldTelemetryJson();
}

public static class AstraWorldMcp
{
    private static bool _hooked;
    public static IAstraWorldTelemetrySource? TelemetrySource { get; set; }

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
            "world_get_telemetry",
            "Read Astra.World floating-origin & PCG telemetry: native ABI status, render origin sector, camera absolute position, and rebase count.",
            Schema(new JsonObject()),
            _ =>
            {
                JsonObject payload = TelemetrySource?.GetWorldTelemetryJson() ?? new JsonObject
                {
                    ["ok"] = true,
                    ["active"] = false,
                    ["nativeAbiAvailable"] = AstraWorldSystem.IsNativeAvailable,
                };
                return AstraMcpToolResult.Complete(payload);
            },
            category: "world",
            tags: new[] { "world", "floating_origin", "pcg", "telemetry" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "world_scatter_sector",
            "Deterministically generate PCG scatter points for a sector (sectorX, sectorZ, gridDim, worldSeed).",
            Schema(new JsonObject
            {
                ["sectorX"] = new JsonObject { ["type"] = "integer" },
                ["sectorZ"] = new JsonObject { ["type"] = "integer" },
                ["gridDim"] = new JsonObject { ["type"] = "integer", ["minimum"] = 1, ["maximum"] = 32 },
                ["worldSeed"] = new JsonObject { ["type"] = "integer" },
            }, "sectorX", "sectorZ"),
            args =>
            {
                long sx = args?["sectorX"]?.GetValue<long>() ?? 0;
                long sz = args?["sectorZ"]?.GetValue<long>() ?? 0;
                int dim = args?["gridDim"]?.GetValue<int>() ?? 4;
                uint seed = (uint)(args?["worldSeed"]?.GetValue<long>() ?? 1337);
                Span<AstraWorldPcgPoint> pts = stackalloc AstraWorldPcgPoint[Math.Min(1024, dim * dim)];
                int n = AstraWorldSystem.ScatterSector(sx, sz, 128.0, dim, 0.85f, seed, pts);
                return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true, ["pointCount"] = n });
            },
            category: "world",
            tags: new[] { "world", "pcg", "scatter" }
        ));
    }
}
