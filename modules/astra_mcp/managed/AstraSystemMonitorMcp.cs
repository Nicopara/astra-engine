#nullable enable
using System;
using System.Text.Json.Nodes;
using Godot;

namespace Astra.Mcp;

/// <summary>
/// Engine-level MCP 2.0 (2026-07-28) &amp; Code Mode 2.0 provider for AstraSystemMonitor:
/// live CPU/GPU/RAM/VRAM hardware &amp; per-process telemetry and sample interval control.
/// </summary>
public static class AstraSystemMonitorMcp
{
    public static void Register(AstraMcpToolRegistry registry)
    {
        if (registry == null) return;

        registry.RegisterResource(new AstraMcpResourceDefinition(
            "arch://telemetry/system_monitor",
            "AstraSystemMonitor Live Telemetry",
            "Live CPU, GPU, RAM, and VRAM hardware + per-process telemetry from AstraSystemMonitor.",
            "application/json",
            () => BuildSnapshotJson(force: false).ToJsonString(),
            cacheTtlMs: 100,
            threadSafe: false));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "sysmon_get_snapshot",
            "Sample live CPU, GPU, RAM, and VRAM hardware and per-process Game-vs-Others telemetry from AstraSystemMonitor.",
            new JsonObject
            {
                ["type"] = "object",
                ["properties"] = new JsonObject
                {
                    ["force"] = new JsonObject
                    {
                        ["type"] = "boolean",
                        ["description"] = "Force an immediate platform sample bypassing the throttle interval (default false)."
                    }
                }
            },
            args =>
            {
                bool force = args != null && args["force"]?.GetValue<bool>() == true;
                return AstraMcpToolResult.Complete(BuildSnapshotJson(force));
            },
            category: "telemetry",
            tags: new[] { "telemetry", "performance", "sysmon", "cpu", "gpu", "ram", "vram" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "sysmon_set_interval",
            "Configure the minimum sampling interval (50-5000 ms) on AstraSystemMonitor.",
            new JsonObject
            {
                ["type"] = "object",
                ["properties"] = new JsonObject
                {
                    ["interval_ms"] = new JsonObject
                    {
                        ["type"] = "integer",
                        ["description"] = "Sampling interval in milliseconds (clamped to 50..5000)."
                    }
                },
                ["required"] = new JsonArray("interval_ms")
            },
            args =>
            {
                int ms = args?["interval_ms"]?.GetValue<int>() ?? 250;
                if (Engine.HasSingleton("AstraSystemMonitor"))
                {
                    GodotObject mon = Engine.GetSingleton("AstraSystemMonitor");
                    mon.Call("set_sample_interval_ms", ms);
                    int actual = mon.Call("get_sample_interval_ms").AsInt32();
                    return AstraMcpToolResult.Complete(new JsonObject
                    {
                        ["ok"] = true,
                        ["interval_ms"] = actual,
                    });
                }
                return AstraMcpToolResult.Complete(new JsonObject
                {
                    ["ok"] = false,
                    ["error"] = "AstraSystemMonitor singleton is not available in this runtime.",
                });
            },
            category: "telemetry",
            tags: new[] { "telemetry", "performance", "sysmon", "interval" }
        ));
    }

    private static JsonObject BuildSnapshotJson(bool force)
    {
        if (Engine.HasSingleton("AstraSystemMonitor"))
        {
            GodotObject mon = Engine.GetSingleton("AstraSystemMonitor");
            if (force)
            {
                mon.Call("sample", true);
            }
            Variant res = mon.Call("get_snapshot");
            if (res.VariantType == Variant.Type.Dictionary)
            {
                var d = res.AsGodotDictionary();
                var obj = new JsonObject { ["ok"] = true, ["source"] = "AstraSystemMonitor" };
                foreach (var kv in d)
                {
                    string key = kv.Key.AsString();
                    switch (kv.Value.VariantType)
                    {
                        case Variant.Type.Float:
                            obj[key] = kv.Value.AsDouble();
                            break;
                        case Variant.Type.Int:
                            obj[key] = kv.Value.AsInt64();
                            break;
                        case Variant.Type.String:
                            obj[key] = kv.Value.AsString();
                            break;
                        default:
                            obj[key] = kv.Value.ToString();
                            break;
                    }
                }
                return obj;
            }
        }

        JsonObject fallback = AstraMcp.Telemetry.ToJson();
        fallback["source"] = "AstraMcp.Telemetry";
        return fallback;
    }
}
