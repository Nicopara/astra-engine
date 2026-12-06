#nullable enable
using System;
using System.Runtime.CompilerServices;
using System.Text.Json.Nodes;
using Astra.Mcp;

namespace Astra.Pcg;

public interface IAstraPcgTelemetrySource
{
    JsonObject GetPcgTelemetryJson();
}

public static class AstraPcgMcp
{
    private static bool _hooked;
    public static IAstraPcgTelemetrySource? TelemetrySource { get; set; }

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
            "pcg_get_telemetry",
            "Read Astra.Pcg native ABI availability and active scatter assembly telemetry.",
            Schema(new JsonObject()),
            _ =>
            {
                JsonObject payload = TelemetrySource?.GetPcgTelemetryJson() ?? new JsonObject
                {
                    ["ok"] = true,
                    ["active"] = false,
                    ["nativeAbiAvailable"] = AstraPcgSystem.IsNativeAvailable,
                };
                return AstraMcpToolResult.Complete(payload);
            },
            category: "pcg",
            tags: new[] { "pcg", "scatter", "assembly", "telemetry" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "pcg_execute_layer",
            "Execute an Astra.Pcg assembly layer over a grid of surface samples with slope, material, noise, and spatial-hash self-pruning.",
            Schema(new JsonObject
            {
                ["gridDim"] = new JsonObject { ["type"] = "integer", ["minimum"] = 2, ["maximum"] = 32 },
                ["spacingM"] = new JsonObject { ["type"] = "number", ["minimum"] = 0.25, ["maximum"] = 32.0 },
                ["density01"] = new JsonObject { ["type"] = "number", ["minimum"] = 0.0, ["maximum"] = 1.0 },
                ["selfPruneRadiusM"] = new JsonObject { ["type"] = "number", ["minimum"] = 0.0, ["maximum"] = 50.0 },
                ["planetSeed"] = new JsonObject { ["type"] = "integer" },
            }, "gridDim", "planetSeed"),
            args =>
            {
                int dim = Math.Clamp(args?["gridDim"]?.GetValue<int>() ?? 8, 2, 32);
                float spacing = args?["spacingM"]?.GetValue<float>() ?? 2.0f;
                float density = args?["density01"]?.GetValue<float>() ?? 0.65f;
                float prune = args?["selfPruneRadiusM"]?.GetValue<float>() ?? 2.5f;
                ulong seed = (ulong)(args?["planetSeed"]?.GetValue<long>() ?? 133742);

                int n = dim * dim;
                Span<AstraPcgSurfaceSample> samples = stackalloc AstraPcgSurfaceSample[Math.Min(1024, n)];
                for (int i = 0; i < samples.Length; i++)
                {
                    samples[i] = new AstraPcgSurfaceSample
                    {
                        Px = (i % dim) * spacing,
                        Py = 0f,
                        Pz = (i / dim) * spacing,
                        Nx = 0f, Ny = 1f, Nz = 0f,
                        AltitudeM = 10f,
                        MaterialId = 1,
                    };
                }
                var rule = new AstraPcgLayerRule
                {
                    LayerId = 1,
                    Kind = (int)AstraPcgLayerKind.Prop,
                    SeedSalt = 101,
                    Density01 = density,
                    MinUpDot = 0.7f,
                    MinAltM = -50f,
                    MaxAltM = 5000f,
                    MaterialMask = 1 << 1,
                    SelfPruneRadiusM = prune,
                    MinScale = 0.85f,
                    MaxScale = 1.45f,
                    AlignToNormal = 1,
                };
                Span<AstraPcgOutputPoint> outPts = stackalloc AstraPcgOutputPoint[samples.Length];
                int outCount = AstraPcgSystem.ExecuteLayer(samples, rule, seed, ReadOnlySpan<AstraPcgOutputPoint>.Empty, 0f, outPts);
                return AstraMcpToolResult.Complete(new JsonObject
                {
                    ["ok"] = true,
                    ["inputSamples"] = samples.Length,
                    ["outputPoints"] = outCount,
                });
            },
            category: "pcg",
            tags: new[] { "pcg", "scatter", "prune", "assembly" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "pcg_subscatter_preview",
            "Preview parent-child annular sub-scatter around generated hero points using Astra.Pcg.",
            Schema(new JsonObject
            {
                ["parentCount"] = new JsonObject { ["type"] = "integer", ["minimum"] = 1, ["maximum"] = 32 },
                ["childrenPerParent"] = new JsonObject { ["type"] = "integer", ["minimum"] = 1, ["maximum"] = 16 },
                ["minRadiusM"] = new JsonObject { ["type"] = "number", ["minimum"] = 0.1, ["maximum"] = 20.0 },
                ["maxRadiusM"] = new JsonObject { ["type"] = "number", ["minimum"] = 0.2, ["maximum"] = 40.0 },
                ["planetSeed"] = new JsonObject { ["type"] = "integer" },
            }, "parentCount", "childrenPerParent", "planetSeed"),
            args =>
            {
                int pc = Math.Clamp(args?["parentCount"]?.GetValue<int>() ?? 4, 1, 32);
                int cpp = Math.Clamp(args?["childrenPerParent"]?.GetValue<int>() ?? 3, 1, 16);
                float rMin = args?["minRadiusM"]?.GetValue<float>() ?? 0.8f;
                float rMax = args?["maxRadiusM"]?.GetValue<float>() ?? 2.4f;
                ulong seed = (ulong)(args?["planetSeed"]?.GetValue<long>() ?? 133742);

                Span<AstraPcgOutputPoint> parents = stackalloc AstraPcgOutputPoint[pc];
                for (int i = 0; i < pc; i++)
                    parents[i] = new AstraPcgOutputPoint { Px = i * 8f, Ny = 1f, Seed = (uint)(i + 1) };

                var childRule = new AstraPcgLayerRule { LayerId = 2, Kind = (int)AstraPcgLayerKind.SubScatter, SeedSalt = 202, Density01 = 1f, MinScale = 0.5f, MaxScale = 0.9f, AlignToNormal = 1 };
                Span<AstraPcgOutputPoint> children = stackalloc AstraPcgOutputPoint[Math.Min(512, pc * cpp)];
                int outCount = AstraPcgSystem.SubScatter(parents, rMin, rMax, cpp, childRule, seed, children);
                return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true, ["parentCount"] = pc, ["childCount"] = outCount });
            },
            category: "pcg",
            tags: new[] { "pcg", "subscatter", "assembly" }
        ));

        // Pre-seeded Cloudflare Code Mode composite snippet
        registry.SaveSnippet(new AstraMcpSavedSnippet
        {
            Name = "pcg_assemble_chunk",
            Description = "Code Mode pipeline: inspect PCG telemetry, execute a pruned Hero prop layer, and preview child sub-scatter.",
            Tags = new[] { "pcg", "scatter", "assembly" },
            Steps = JsonNode.Parse("[{\"tool\":\"pcg_get_telemetry\",\"args\":{},\"saveAs\":\"tel\"},{\"tool\":\"pcg_execute_layer\",\"args\":{\"gridDim\":8,\"spacingM\":2.0,\"density01\":0.5,\"selfPruneRadiusM\":4.0,\"planetSeed\":133742},\"saveAs\":\"hero\"},{\"tool\":\"pcg_subscatter_preview\",\"args\":{\"parentCount\":4,\"childrenPerParent\":3,\"minRadiusM\":0.8,\"maxRadiusM\":2.4,\"planetSeed\":133742},\"saveAs\":\"sub\"}]")!.AsArray(),
            ReturnVars = new[] { "tel", "hero", "sub" },
        });
    }
}
