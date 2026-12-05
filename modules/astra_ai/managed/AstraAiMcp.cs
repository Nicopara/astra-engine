#nullable enable
using System;
using System.Runtime.CompilerServices;
using System.Text.Json.Nodes;
using Astra.Mcp;

namespace Astra.Ai;

public interface IAstraAiTelemetrySource
{
    JsonObject GetAiTelemetryJson();
}

public static class AstraAiMcp
{
    private static bool _hooked;
    public static IAstraAiTelemetrySource? TelemetrySource { get; set; }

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
            "ai_get_telemetry",
            "Read Astra.Ai modular framework telemetry: native ABI status and active scene perception/collective stats.",
            Schema(new JsonObject()),
            _ =>
            {
                JsonObject payload = TelemetrySource?.GetAiTelemetryJson() ?? new JsonObject
                {
                    ["ok"] = true,
                    ["active"] = false,
                    ["nativeAbiAvailable"] = AstraAiSystem.IsNativeAvailable,
                };
                return AstraMcpToolResult.Complete(payload);
            },
            category: "ai",
            tags: new[] { "ai", "utility", "bt", "eqs", "perception", "telemetry" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "ai_evaluate_utility",
            "Evaluate a Utility AI drive score from normalized considerations (value01, weight, curveType).",
            Schema(new JsonObject
            {
                ["value01"] = new JsonObject { ["type"] = "number", ["minimum"] = 0.0, ["maximum"] = 1.0 },
                ["weight"] = new JsonObject { ["type"] = "number", ["minimum"] = 0.0 },
                ["curveType"] = new JsonObject { ["type"] = "integer", ["minimum"] = 0, ["maximum"] = 3 },
                ["slope"] = new JsonObject { ["type"] = "number" },
                ["offset"] = new JsonObject { ["type"] = "number" },
            }, "value01"),
            args =>
            {
                Span<AstraAiUtilityInput> inputs = stackalloc AstraAiUtilityInput[1]
                {
                    new AstraAiUtilityInput
                    {
                        Value01 = args?["value01"]?.GetValue<float>() ?? 0.5f,
                        Weight = args?["weight"]?.GetValue<float>() ?? 1.0f,
                        CurveType = args?["curveType"]?.GetValue<int>() ?? 0,
                        Slope = args?["slope"]?.GetValue<float>() ?? 1.0f,
                        Offset = args?["offset"]?.GetValue<float>() ?? 0.0f,
                    }
                };
                float score = AstraAiSystem.EvaluateUtility(inputs);
                return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true, ["score"] = score });
            },
            category: "ai",
            tags: new[] { "ai", "utility", "scoring" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "ai_query_eqs",
            "Run a 2D or 3D hazard-aware EQS-lite spatial query around origin relative to threat and hazard positions.",
            Schema(new JsonObject
            {
                ["originX"] = new JsonObject { ["type"] = "number" },
                ["originY"] = new JsonObject { ["type"] = "number" },
                ["originZ"] = new JsonObject { ["type"] = "number" },
                ["threatX"] = new JsonObject { ["type"] = "number" },
                ["threatY"] = new JsonObject { ["type"] = "number" },
                ["threatZ"] = new JsonObject { ["type"] = "number" },
                ["hazardX"] = new JsonObject { ["type"] = "number" },
                ["hazardY"] = new JsonObject { ["type"] = "number" },
                ["hazardZ"] = new JsonObject { ["type"] = "number" },
                ["preferredDistM"] = new JsonObject { ["type"] = "number" },
                ["is3dSpherical"] = new JsonObject { ["type"] = "boolean" },
            }, "originX", "originY", "originZ", "threatX", "threatY", "threatZ"),
            args =>
            {
                var q = new AstraAiEqsQuery
                {
                    OriginX = args?["originX"]?.GetValue<float>() ?? 0f,
                    OriginY = args?["originY"]?.GetValue<float>() ?? 0f,
                    OriginZ = args?["originZ"]?.GetValue<float>() ?? 0f,
                    ThreatX = args?["threatX"]?.GetValue<float>() ?? 0f,
                    ThreatY = args?["threatY"]?.GetValue<float>() ?? 0f,
                    ThreatZ = args?["threatZ"]?.GetValue<float>() ?? 10f,
                    HazardX = args?["hazardX"]?.GetValue<float>() ?? 9999f,
                    HazardY = args?["hazardY"]?.GetValue<float>() ?? 0f,
                    HazardZ = args?["hazardZ"]?.GetValue<float>() ?? 9999f,
                    MinRadiusM = 3f,
                    MaxRadiusM = 12f,
                    PreferredDistM = args?["preferredDistM"]?.GetValue<float>() ?? 8f,
                    FlankWeight = 1.0f,
                    CoverAwayWeight = 0.5f,
                    HazardAvoidWeight = 1.5f,
                    Is3dSpherical = (args?["is3dSpherical"]?.GetValue<bool>() ?? false) ? 1 : 0,
                    RingSamples = 16,
                };
                Span<AstraAiEqsCandidate> cands = stackalloc AstraAiEqsCandidate[4];
                int n = AstraAiSystem.QueryEqs(in q, cands);
                return AstraMcpToolResult.Complete(new JsonObject
                {
                    ["ok"] = n > 0,
                    ["best"] = n > 0 ? new JsonObject { ["x"] = cands[0].X, ["y"] = cands[0].Y, ["z"] = cands[0].Z, ["score"] = cands[0].Score } : null,
                });
            },
            category: "ai",
            tags: new[] { "ai", "eqs", "spatial", "flank", "hazard" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "ai_inspect_collective",
            "Inspect a Collective Coordinator (TacticalSquad, PackOrHerd, or HiveSuperorganism split-merge state) by collectiveId.",
            Schema(new JsonObject
            {
                ["collectiveId"] = new JsonObject { ["type"] = "integer", ["minimum"] = 1 },
            }, "collectiveId"),
            args =>
            {
                long id = args?["collectiveId"]?.GetValue<long>() ?? 0;
                bool found = AstraAiSystem.TryGetCollectiveState(id, out var st);
                if (!found)
                    return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = false, ["error"] = "Collective not found." });

                return AstraMcpToolResult.Complete(new JsonObject
                {
                    ["ok"] = true,
                    ["collectiveId"] = st.CollectiveId,
                    ["archetype"] = ((AstraAiCollectiveArchetype)st.Archetype).ToString(),
                    ["memberCount"] = st.MemberCount,
                    ["activeAttackTokens"] = st.ActiveAttackTokens,
                    ["maxAttackTokens"] = st.MaxAttackTokens,
                    ["alertLevel01"] = st.AlertLevel01,
                    ["fearContagion01"] = st.FearContagion01,
                    ["totalBiomass"] = st.TotalBiomass,
                    ["subEntityCount"] = st.SubEntityCount,
                });
            },
            category: "ai",
            tags: new[] { "ai", "squad", "pack", "hive", "blob" }
        ));
    }
}
