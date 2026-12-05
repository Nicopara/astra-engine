#nullable enable
using System;
using System.Runtime.CompilerServices;
using System.Text.Json.Nodes;
using Astra.Mcp;

namespace Astra.Net;

public interface IAstraNetTelemetrySource
{
    JsonObject GetTelemetryJson();
    void SetSimProfile(NetSimProfile profile);
    JsonObject ListReplicatedEntitiesJson();
    void ForceFullSnapshot();
}

public static class AstraNetMcp
{
    private static bool _hooked;
    public static IAstraNetTelemetrySource? TelemetrySource { get; set; }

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
        return new JsonObject { ["type"] = "object", ["properties"] = props, ["required"] = req, ["additionalProperties"] = false };
    }

    public static void Register(AstraMcpToolRegistry registry)
    {
        if (registry == null) return;

        registry.RegisterTool(new AstraMcpToolDefinition(
            "net_get_telemetry",
            "Read Astra.Net ECS replication telemetry: server/client mode, tick, connected peers, bytes/sec, and network simulator profile.",
            Schema(new JsonObject()),
            _ =>
            {
                JsonObject payload = TelemetrySource?.GetTelemetryJson() ?? new JsonObject
                {
                    ["ok"] = true,
                    ["active"] = false,
                    ["nativeAbiAvailable"] = AstraNetNativeAbi.IsAvailable,
                };
                return AstraMcpToolResult.Complete(payload);
            },
            category: "net",
            tags: new[] { "net", "ecs", "multiplayer", "telemetry" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "net_set_sim_profile",
            "Configure Astra.Net artificial latency (ms), jitter (ms), and packet loss (%) on the live network simulator.",
            Schema(new JsonObject
            {
                ["latencyMs"] = new JsonObject { ["type"] = "number", ["minimum"] = 0, ["maximum"] = 2000 },
                ["jitterMs"] = new JsonObject { ["type"] = "number", ["minimum"] = 0, ["maximum"] = 500 },
                ["lossPercent"] = new JsonObject { ["type"] = "number", ["minimum"] = 0, ["maximum"] = 100 },
            }),
            args =>
            {
                float lat = args?["latencyMs"]?.GetValue<float>() ?? 0f;
                float jit = args?["jitterMs"]?.GetValue<float>() ?? 0f;
                float loss = args?["lossPercent"]?.GetValue<float>() ?? 0f;
                var profile = new NetSimProfile(lat, jit, loss);
                TelemetrySource?.SetSimProfile(profile);
                return AstraMcpToolResult.Complete(new JsonObject
                {
                    ["ok"] = true,
                    ["latencyMs"] = lat,
                    ["jitterMs"] = jit,
                    ["lossPercent"] = loss,
                });
            },
            category: "net",
            tags: new[] { "net", "simulator", "latency", "packet_loss" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "net_list_replicated_entities",
            "List replicated ECS entities (NetId, owner peer, significance tier T0..T4, and interpolation/prediction status).",
            Schema(new JsonObject()),
            _ =>
            {
                JsonObject payload = TelemetrySource?.ListReplicatedEntitiesJson() ?? new JsonObject
                {
                    ["ok"] = true,
                    ["entities"] = new JsonArray(),
                };
                return AstraMcpToolResult.Complete(payload);
            },
            category: "net",
            tags: new[] { "net", "ecs", "entities" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "net_force_full_snapshot",
            "Clear per-peer delta baselines so the next tick transmits a full keyframe snapshot.",
            Schema(new JsonObject()),
            _ =>
            {
                TelemetrySource?.ForceFullSnapshot();
                return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true, ["forced"] = true });
            },
            category: "net",
            tags: new[] { "net", "snapshot", "delta" }
        ));
    }
}
