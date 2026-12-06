#nullable enable
using System;
using System.Runtime.CompilerServices;
using System.Text.Json.Nodes;
using Astra.Mcp;

namespace Astra.Feel;

public interface IAstraFeelTelemetrySource
{
    JsonObject GetFeelTelemetryJson();
}

public static class AstraFeelMcp
{
    private static bool _hooked;
    public static IAstraFeelTelemetrySource? TelemetrySource { get; set; }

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
            "feel_get_telemetry",
            "Read Astra.Feel telemetry: trauma, time_scale, audio_pitch_scale, FOV offset, recoil, hitstop, and haptics.",
            Schema(new JsonObject()),
            _ =>
            {
                if (TelemetrySource != null) return AstraMcpToolResult.Complete(TelemetrySource.GetFeelTelemetryJson());
                var o = AstraFeelSystem.LastOutput;
                return AstraMcpToolResult.Complete(new JsonObject
                {
                    ["ok"] = true,
                    ["nativeAbiAvailable"] = AstraFeelSystem.IsNativeAvailable,
                    ["trauma01"] = o.Trauma01,
                    ["timeScale"] = o.TimeScale,
                    ["audioPitchScale"] = o.AudioPitchScale,
                    ["fovOffsetDeg"] = o.FovOffsetDeg,
                    ["inHitstop"] = o.InHitstop != 0,
                });
            },
            category: "feel",
            tags: new[] { "feel", "camera", "hitstop", "haptics", "telemetry" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "feel_trigger_trauma",
            "Add camera trauma (0..1) to Astra.Feel.",
            Schema(new JsonObject { ["amount01"] = new JsonObject { ["type"] = "number", ["minimum"] = 0.0, ["maximum"] = 1.0 } }, "amount01"),
            args =>
            {
                float a = args?["amount01"]?.GetValue<float>() ?? 0.5f;
                AstraFeelSystem.AddTrauma(a);
                return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true, ["addedTrauma"] = a });
            },
            category: "feel",
            tags: new[] { "feel", "trauma", "shake" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "feel_trigger_hitstop",
            "Trigger prioritized hitstop for durationSec at timeScale.",
            Schema(new JsonObject
            {
                ["durationSec"] = new JsonObject { ["type"] = "number", ["minimum"] = 0.01, ["maximum"] = 1.0 },
                ["timeScale"] = new JsonObject { ["type"] = "number", ["minimum"] = 0.0, ["maximum"] = 1.0 },
            }, "durationSec"),
            args =>
            {
                float d = args?["durationSec"]?.GetValue<float>() ?? 0.08f;
                float ts = args?["timeScale"]?.GetValue<float>() ?? 0.05f;
                AstraFeelSystem.TriggerHitstop(d, ts);
                return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true, ["durationSec"] = d, ["timeScale"] = ts });
            },
            category: "feel",
            tags: new[] { "feel", "hitstop", "timescale" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "feel_play_cue",
            "Play a composite multi-sensory Feel Cue (trauma, hitstop, FOV kick, recoil, DualSense haptics).",
            Schema(new JsonObject
            {
                ["trauma"] = new JsonObject { ["type"] = "number" },
                ["hitstopSec"] = new JsonObject { ["type"] = "number" },
                ["fovKickDeg"] = new JsonObject { ["type"] = "number" },
                ["recoilPitchRad"] = new JsonObject { ["type"] = "number" },
                ["hapticLow"] = new JsonObject { ["type"] = "number" },
                ["hapticHigh"] = new JsonObject { ["type"] = "number" },
                ["hapticDurationSec"] = new JsonObject { ["type"] = "number" },
            }),
            args =>
            {
                AstraFeelSystem.PlayCue(new AstraFeelCue
                {
                    Trauma = args?["trauma"]?.GetValue<float>() ?? 0f,
                    HitstopSec = args?["hitstopSec"]?.GetValue<float>() ?? 0f,
                    FovKickDeg = args?["fovKickDeg"]?.GetValue<float>() ?? 0f,
                    RecoilPitchRad = args?["recoilPitchRad"]?.GetValue<float>() ?? 0f,
                    HapticLow = args?["hapticLow"]?.GetValue<float>() ?? 0f,
                    HapticHigh = args?["hapticHigh"]?.GetValue<float>() ?? 0f,
                    HapticDurationSec = args?["hapticDurationSec"]?.GetValue<float>() ?? 0f,
                });
                return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true });
            },
            category: "feel",
            tags: new[] { "feel", "cue", "haptics", "recoil" }
        ));
    }
}
