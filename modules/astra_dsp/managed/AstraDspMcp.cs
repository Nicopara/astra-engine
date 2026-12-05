using System;
using System.IO;
using System.Text.Json.Nodes;
using Astra.Dsp;
using Astra.Mcp;
using Godot;

namespace Astra.Dsp;

public interface IAstraDspRigController
{
    float MorphX { get; set; }
    float MorphY { get; set; }
    float PeakL { get; }
    float PeakR { get; }
    float TransientPeak { get; }
    float FeedbackBloom { get; }
    double RenderMicroseconds { get; }
    void GetBandEnergies(Span<float> dst48);
    void SetDoomDrive(float drive);
    void ApplyThemePreset(string themeName);
    float TriggerShot(float velocity, int weaponClass, int scale, int rootMidi);
}

/// <summary>
/// Engine-level MCP 2.0 (2026-07-28) & Code Mode 2.0 provider for Aero DOOM DSP:
/// live morphing, procedural shot triggering (with optional Astra.Audio 3D spatialization),
/// 48-band spectrum telemetry, and async WAV bake tasks.
/// </summary>
public static class AstraDspMcp
{
    public static void Register(
        AstraMcpToolRegistry registry,
        AstraMcpTaskManager? tasks = null,
        Func<IAstraDspRigController?>? controllerProvider = null)
    {
        if (registry == null) return;

        registry.RegisterTool(new AstraMcpToolDefinition(
            "dsp_get_telemetry",
            "Read Astra.Dsp ABI mode, live Aero-DOOM morph coordinates, peak meters, CPU microseconds, and 48-band resonant spectrum.",
            Schema(new JsonObject()),
            _ => AstraMcpToolResult.Complete(BuildTelemetryJson(controllerProvider?.Invoke())),
            category: "dsp",
            tags: new[] { "dsp", "audio", "aero_doom", "telemetry" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "dsp_list_presets",
            "List built-in Aero-DOOM theme anchors and any .tres AeroDoomPreset assets.",
            Schema(new JsonObject()),
            _ =>
            {
                var builtIn = new JsonArray("FrutigerAero", "FrutevilAero", "Chip8Bit", "GlitchDoom");
                return AstraMcpToolResult.Complete(Ok(o =>
                {
                    o["abiMode"] = AstraDsp.AbiMode;
                    o["builtInThemes"] = builtIn;
                }));
            },
            category: "dsp",
            tags: new[] { "dsp", "presets" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "dsp_set_morph",
            "Live-tune Aero-DOOM XY morph coordinates (X=DOOM drive, Y=8-bit 48-band resonance) and optional input drive.",
            Schema(new JsonObject
            {
                ["morphX"] = Prop("number", "DOOM saturation morph X (0..1)"),
                ["morphY"] = Prop("number", "48-band chiptune morph Y (0..1)"),
                ["doomDrive"] = Prop("number", "Optional DOOM Bus input drive (1..20)"),
            }),
            args =>
            {
                var ctrl = controllerProvider?.Invoke();
                if (ctrl == null)
                    return AstraMcpToolResult.Complete(Err("No active AeroDoomRig controller is bound."));

                if (args.TryGetPropertyValue("morphX", out var mx) && mx != null)
                    ctrl.MorphX = Math.Clamp(mx.GetValue<float>(), 0f, 1f);
                if (args.TryGetPropertyValue("morphY", out var my) && my != null)
                    ctrl.MorphY = Math.Clamp(my.GetValue<float>(), 0f, 1f);
                if (args.TryGetPropertyValue("doomDrive", out var drv) && drv != null)
                    ctrl.SetDoomDrive(Math.Clamp(drv.GetValue<float>(), 1f, 20f));

                return AstraMcpToolResult.Complete(Ok(o =>
                {
                    o["morphX"] = Math.Round(ctrl.MorphX, 3);
                    o["morphY"] = Math.Round(ctrl.MorphY, 3);
                }));
            },
            category: "dsp",
            tags: new[] { "dsp", "morph", "live" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "dsp_apply_preset",
            "Apply one of the built-in Aero-DOOM anchor themes (FrutigerAero, FrutevilAero, Chip8Bit, GlitchDoom).",
            Schema(new JsonObject
            {
                ["theme"] = Prop("string", "Theme anchor name"),
            }, "theme"),
            args =>
            {
                var ctrl = controllerProvider?.Invoke();
                if (ctrl == null)
                    return AstraMcpToolResult.Complete(Err("No active AeroDoomRig controller is bound."));

                string theme = args["theme"]?.GetValue<string>() ?? "FrutigerAero";
                ctrl.ApplyThemePreset(theme);
                return AstraMcpToolResult.Complete(Ok(o =>
                {
                    o["theme"] = theme;
                    o["morphX"] = Math.Round(ctrl.MorphX, 3);
                    o["morphY"] = Math.Round(ctrl.MorphY, 3);
                }));
            },
            category: "dsp",
            tags: new[] { "dsp", "preset" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "dsp_trigger_shot",
            "Trigger a procedural BubbleGunSynth shot on the active rig or spatialized in 3D via Astra.Audio when world coordinates are given.",
            Schema(new JsonObject
            {
                ["weaponClass"] = Prop("integer", "0=Pistol, 1=Smg, 2=Shotgun, 3=HydroLauncher (default 1)"),
                ["scale"] = Prop("integer", "0=Major7, 1=Major9, 2=Pentatonic, 3=Lydian, 4=Minor7 (default 1)"),
                ["rootMidi"] = Prop("integer", "Root MIDI note (default 60)"),
                ["velocity"] = Prop("number", "Shot velocity 0.1..1.5 (default 1.0)"),
                ["x"] = Prop("number", "Optional 3D world X (routes through Astra.Audio 3D)"),
                ["y"] = Prop("number", "Optional 3D world Y"),
                ["z"] = Prop("number", "Optional 3D world Z"),
            }),
            args =>
            {
                int weapon = Math.Clamp(args["weaponClass"]?.GetValue<int>() ?? 1, 0, 3);
                int scale = Math.Clamp(args["scale"]?.GetValue<int>() ?? 1, 0, 4);
                int rootMidi = Math.Clamp(args["rootMidi"]?.GetValue<int>() ?? 60, 24, 96);
                float vel = Math.Clamp(args["velocity"]?.GetValue<float>() ?? 1.0f, 0.1f, 1.5f);

                bool hasPos = args.ContainsKey("x") || args.ContainsKey("y") || args.ContainsKey("z");
                if (hasPos && AstraAudioServer.IsPlaybackActive())
                {
                    var gun = AstraBubbleGunParams.Default;
                    gun.WeaponClass = weapon;
                    gun.Scale = scale;
                    gun.RootMidiNote = rootMidi;
                    var doom = AstraDoomRigParams.Default;
                    var tone = AstraToneFilterParams.Default;
                    var ctrl = controllerProvider?.Invoke();
                    float mx = ctrl?.MorphX ?? 0.35f;
                    float my = ctrl?.MorphY ?? 0.15f;
                    short[] mono = AstraDsp.BakeShotPcm16(in gun, in doom, in tone, mx, my, 44100f, 0.55f, channels: 1);
                    byte[] pcmBytes = new byte[mono.Length * sizeof(short)];
                    Buffer.BlockCopy(mono, 0, pcmBytes, 0, pcmBytes.Length);
                    var pos = new Vector3(args["x"]?.GetValue<float>() ?? 0f, args["y"]?.GetValue<float>() ?? 0f, args["z"]?.GetValue<float>() ?? 0f);
                    bool played3d = AstraAudioServer.PlayOneShotPcm(pcmBytes, 1, 44100, pos);
                    return AstraMcpToolResult.Complete(Ok(o => { o["mode"] = "astra_audio_3d"; o["played"] = played3d; o["weaponClass"] = weapon; }));
                }

                var activeCtrl = controllerProvider?.Invoke();
                if (activeCtrl != null)
                {
                    float midi = activeCtrl.TriggerShot(vel, weapon, scale, rootMidi);
                    return AstraMcpToolResult.Complete(Ok(o => { o["mode"] = "rig_live"; o["midiNote"] = midi; o["weaponClass"] = weapon; }));
                }

                return AstraMcpToolResult.Complete(Err("No active AeroDoomRig controller and no 3D position for Astra.Audio synthesis."));
            },
            category: "dsp",
            tags: new[] { "dsp", "synth", "trigger", "audio" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "dsp_export_wav_task",
            "Asynchronously synthesize and export a 16-bit stereo PCM .wav file via Astra.Dsp (MRTR-approved disk write, io.modelcontextprotocol/tasks).",
            Schema(new JsonObject
            {
                ["outputPath"] = Prop("string", "res:// or user:// or absolute path for .wav output"),
                ["weaponClass"] = Prop("integer", "0=Pistol, 1=Smg, 2=Shotgun, 3=HydroLauncher"),
                ["morphX"] = Prop("number", "DOOM morph X (0..1)"),
                ["morphY"] = Prop("number", "8-bit resonance morph Y (0..1)"),
                ["durationSec"] = Prop("number", "Duration in seconds (0.15..4.0, default 1.25)"),
            }, "outputPath"),
            args =>
            {
                string rawPath = args["outputPath"]?.GetValue<string>() ?? "";
                string absPath = rawPath.StartsWith("res://", StringComparison.OrdinalIgnoreCase) || rawPath.StartsWith("user://", StringComparison.OrdinalIgnoreCase)
                    ? ProjectSettings.GlobalizePath(rawPath)
                    : Path.GetFullPath(rawPath);

                var gun = AstraBubbleGunParams.Default;
                gun.WeaponClass = Math.Clamp(args["weaponClass"]?.GetValue<int>() ?? 1, 0, 3);
                var doom = AstraDoomRigParams.Default;
                var tone = AstraToneFilterParams.Default;
                float mx = Math.Clamp(args["morphX"]?.GetValue<float>() ?? 0.5f, 0f, 1f);
                float my = Math.Clamp(args["morphY"]?.GetValue<float>() ?? 0.25f, 0f, 1f);
                float dur = Math.Clamp(args["durationSec"]?.GetValue<float>() ?? 1.25f, 0.15f, 4.0f);

                if (tasks != null)
                {
                    var rec = tasks.StartTask("dsp_export_wav", new WavExportTaskJob(absPath, gun, doom, tone, mx, my, dur));
                    return AstraMcpToolResult.Task(rec);
                }

                AstraDsp.BakeShotToWav(absPath, in gun, in doom, in tone, mx, my, 44100f, dur);
                return AstraMcpToolResult.Complete(Ok(o => { o["outputPath"] = absPath; o["exported"] = true; }));
            },
            category: "dsp",
            requiresApproval: true,
            tags: new[] { "dsp", "wav", "export", "task" }
        ));

        registry.RegisterResource(new AstraMcpResourceDefinition(
            "arch://dsp/telemetry",
            "Aero DOOM DSP Telemetry",
            "Live Astra.Dsp ABI mode, peak meters, CPU render microseconds, and 48-band spectrum snapshot.",
            "application/json",
            () => BuildTelemetryJson(controllerProvider?.Invoke()).ToJsonString(),
            cacheTtlMs: 100
        ));

        registry.SaveSnippet(new AstraMcpSavedSnippet
        {
            Name = "dsp_morph_sweep_and_telemetry",
            Description = "Apply FrutevilAero morph preset, trigger a shot, and read back DSP telemetry in one Code Mode step.",
            Tags = new[] { "dsp", "aero_doom", "qa" },
            Steps = new JsonArray(
                new JsonObject { ["op"] = "dsp_apply_preset", ["args"] = new JsonObject { ["theme"] = "FrutevilAero" }, ["saveAs"] = "preset" },
                new JsonObject { ["op"] = "dsp_get_telemetry", ["saveAs"] = "telemetry" }),
            ReturnVars = new[] { "preset", "telemetry" },
        });
    }

    private sealed class WavExportTaskJob(
        string absPath,
        AstraBubbleGunParams gun,
        AstraDoomRigParams doom,
        AstraToneFilterParams tone,
        float mx,
        float my,
        float dur) : IAstraAsyncJob
    {
        private bool _done;
        private bool _cancelled;
        public string JobName => "dsp_export_wav";
        public float Progress01 => _done ? 1f : 0f;
        public string StatusMessage => _done ? "Exported " + Path.GetFileName(absPath) : "Synthesizing WAV";

        public bool Step(float dt)
        {
            if (_cancelled) return true;
            AstraDsp.BakeShotToWav(absPath, in gun, in doom, in tone, mx, my, 44100f, dur);
            _done = true;
            return true;
        }

        public JsonNode BuildResult() => new JsonObject
        {
            ["ok"] = !_cancelled,
            ["outputPath"] = absPath,
            ["bytes"] = File.Exists(absPath) ? new FileInfo(absPath).Length : 0L,
        };

        public void OnCancel() => _cancelled = true;
    }

    private static JsonObject BuildTelemetryJson(IAstraDspRigController? ctrl)
    {
        var o = new JsonObject
        {
            ["ok"] = true,
            ["abiMode"] = AstraDsp.AbiMode,
            ["nativeAbiVersion"] = AstraDsp.NativeAbiVersion,
            ["rigBound"] = ctrl != null,
        };
        if (ctrl != null)
        {
            o["morphX"] = Math.Round(ctrl.MorphX, 3);
            o["morphY"] = Math.Round(ctrl.MorphY, 3);
            o["peakL"] = Math.Round(ctrl.PeakL, 4);
            o["peakR"] = Math.Round(ctrl.PeakR, 4);
            o["transientPeak"] = Math.Round(ctrl.TransientPeak, 4);
            o["feedbackBloom"] = Math.Round(ctrl.FeedbackBloom, 4);
            o["renderMicroseconds"] = Math.Round(ctrl.RenderMicroseconds, 2);

            Span<float> bands = stackalloc float[AstraToneFilterBank.BandCount];
            ctrl.GetBandEnergies(bands);
            var arr = new JsonArray();
            for (int i = 0; i < bands.Length; i++) arr.Add(Math.Round(bands[i], 4));
            o["spectrum48"] = arr;
        }
        return o;
    }

    private static JsonObject Schema(JsonObject props, params string[] required)
    {
        var req = new JsonArray();
        foreach (string r in required) req.Add(r);
        return new JsonObject { ["type"] = "object", ["properties"] = props, ["required"] = req };
    }

    private static JsonObject Prop(string type, string desc) => new() { ["type"] = type, ["description"] = desc };
    private static JsonObject Ok(Action<JsonObject> fill) { var o = new JsonObject { ["ok"] = true }; fill(o); return o; }
    private static JsonObject Err(string msg) => new() { ["ok"] = false, ["error"] = msg };
}
