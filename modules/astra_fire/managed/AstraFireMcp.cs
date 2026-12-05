using System;
using System.Runtime.CompilerServices;
using System.Text.Json.Nodes;
using Astra.Mcp;

namespace Astra.Fire
{
    public static class AstraFireMcp
    {
        private static bool _hooked;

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
            foreach (var r in required) req.Add(r);
            return new JsonObject { ["type"] = "object", ["properties"] = props, ["required"] = req, ["additionalProperties"] = false };
        }

        public static void Register(AstraMcpToolRegistry registry)
        {
            if (registry == null) return;

            registry.RegisterTool(new AstraMcpToolDefinition(
                "fire_get_telemetry",
                "Read Astra.Fire propagation telemetry: total/heating/burning/smoldering/extinguished cells, fluid hits, and ember ignitions.",
                Schema(new JsonObject()),
                _ => AstraMcpToolResult.Complete(BuildTelemetryJson()),
                category: "fire",
                tags: new[] { "fire", "telemetry", "physx", "gravity" }
            ));

            registry.RegisterTool(new AstraMcpToolDefinition(
                "fire_ignite",
                "Ignite flammable cells within a 3D radius.",
                Schema(new JsonObject
                {
                    ["x"] = new JsonObject { ["type"] = "number" },
                    ["y"] = new JsonObject { ["type"] = "number" },
                    ["z"] = new JsonObject { ["type"] = "number" },
                    ["radius"] = new JsonObject { ["type"] = "number", ["minimum"] = 0.1 },
                }, "x", "y", "z"),
                args =>
                {
                    float x = args?["x"]?.GetValue<float>() ?? 0f;
                    float y = args?["y"]?.GetValue<float>() ?? 0f;
                    float z = args?["z"]?.GetValue<float>() ?? 0f;
                    float r = args?["radius"]?.GetValue<float>() ?? 2.0f;
                    uint n = AstraFire.IgniteRadius(x, y, z, r);
                    return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true, ["ignited"] = (int)n });
                },
                category: "fire",
                tags: new[] { "fire", "ignite" }
            ));

            registry.RegisterTool(new AstraMcpToolDefinition(
                "fire_extinguish",
                "Cool and extinguish burning cells within a 3D radius.",
                Schema(new JsonObject
                {
                    ["x"] = new JsonObject { ["type"] = "number" },
                    ["y"] = new JsonObject { ["type"] = "number" },
                    ["z"] = new JsonObject { ["type"] = "number" },
                    ["radius"] = new JsonObject { ["type"] = "number", ["minimum"] = 0.1 },
                }, "x", "y", "z"),
                args =>
                {
                    float x = args?["x"]?.GetValue<float>() ?? 0f;
                    float y = args?["y"]?.GetValue<float>() ?? 0f;
                    float z = args?["z"]?.GetValue<float>() ?? 0f;
                    float r = args?["radius"]?.GetValue<float>() ?? 2.0f;
                    uint n = AstraFire.ExtinguishRadius(x, y, z, r);
                    return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true, ["extinguished"] = (int)n });
                },
                category: "fire",
                tags: new[] { "fire", "extinguish", "fluid" }
            ));

            registry.RegisterResource(new AstraMcpResourceDefinition(
                "astra://fire/telemetry",
                "Astra Fire Propagation Telemetry",
                "Live fire cell states, fluid extinguishing/ignition counts, and step microseconds.",
                "application/json",
                () => BuildTelemetryJson().ToJsonString(),
                threadSafe: true,
                cacheTtlMs: 100
            ));
        }

        private static JsonObject BuildTelemetryJson()
        {
            FireTelemetry t = AstraFire.GetTelemetry();
            return new JsonObject
            {
                ["using_native_abi"] = AstraFire.UsingNativeAbi,
                ["total_cells"] = (int)t.TotalCells,
                ["heating_cells"] = (int)t.HeatingCells,
                ["burning_cells"] = (int)t.BurningCells,
                ["smoldering_cells"] = (int)t.SmolderingCells,
                ["extinguished_cells"] = (int)t.ExtinguishedCells,
                ["fluid_extinguish_hits"] = (int)t.FluidExtinguishHits,
                ["fluid_fuel_ignitions"] = (int)t.FluidFuelIgnitions,
                ["ember_ignitions"] = (int)t.EmberIgnitions,
                ["step_us"] = t.StepUs,
            };
        }
    }
}
