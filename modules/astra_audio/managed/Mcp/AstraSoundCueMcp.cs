#nullable disable
using System;
using System.Collections.Generic;
using System.IO;
using System.Text.Json.Nodes;
using Astra.Mcp;
using Godot;

namespace Astra.Audio;

/// <summary>
/// Engine-level MCP 2.0 (2026-07-28) & Code Mode 2.0 provider for SoundCue / SoundClass inspection,
/// procedural DspSynth graph authoring, live compilation preview, 3D auditioning, and MRTR-gated saves.
/// </summary>
public static class AstraSoundCueMcp
{
    public static void Register(AstraMcpToolRegistry registry, Func<Node> sceneRootProvider = null)
    {
        if (registry == null) return;

        registry.RegisterTool(new AstraMcpToolDefinition(
            "soundcue_list",
            "List SoundCue and SoundClass .tres resources under a res:// directory (default res://Game/Audio).",
            Schema(new JsonObject
            {
                ["rootPath"] = Prop("string", "res:// directory to scan (default res://Game/Audio)"),
            }),
            args =>
            {
                string root = args["rootPath"]?.GetValue<string>();
                if (string.IsNullOrWhiteSpace(root)) root = "res://Game/Audio";
                var cues = new JsonArray();
                var classes = new JsonArray();
                ScanDir(root, cues, classes);
                return AstraMcpToolResult.Complete(Ok(o =>
                {
                    o["rootPath"] = root;
                    o["soundCueCount"] = cues.Count;
                    o["soundClassCount"] = classes.Count;
                    o["soundCues"] = cues;
                    o["soundClasses"] = classes;
                }));
            },
            category: "audio",
            tags: new[] { "audio", "soundcue", "soundclass", "assets" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "soundcue_inspect",
            "Inspect a SoundCue .tres resource or GraphJson string, returning nodes, connections, and audio settings.",
            Schema(new JsonObject
            {
                ["resPath"] = Prop("string", "res:// path to a SoundCue .tres resource"),
                ["graphJson"] = Prop("string", "Optional inline GraphJson if resPath is omitted"),
            }),
            args =>
            {
                string resPath = args["resPath"]?.GetValue<string>() ?? "";
                string graphJson = args["graphJson"]?.GetValue<string>() ?? "";

                if (!string.IsNullOrWhiteSpace(resPath))
                {
                    if (!ResourceLoader.Exists(resPath))
                        return AstraMcpToolResult.Complete(Err("Resource not found: " + resPath));
                    var res = ResourceLoader.Load<Resource>(resPath);
                    if (res == null)
                        return AstraMcpToolResult.Complete(Err("Failed to load resource: " + resPath));

                    string loadedJson = res.Get("GraphJson").AsString();
                    var graph = AstraSoundCueCompiler.InspectGraph(loadedJson);
                    return AstraMcpToolResult.Complete(Ok(o =>
                    {
                        o["resPath"] = resPath;
                        o["bus"] = res.Get("Bus").AsString();
                        o["volumeDb"] = res.Get("VolumeDb").AsSingle();
                        o["pitchScale"] = res.Get("PitchScale").AsSingle();
                        o["useSpatialAttenuation"] = res.Get("UseSpatialAttenuation").AsBool();
                        o["graph"] = graph;
                    }));
                }

                if (string.IsNullOrWhiteSpace(graphJson))
                    return AstraMcpToolResult.Complete(Err("Provide either resPath or graphJson."));

                return AstraMcpToolResult.Complete(Ok(o =>
                {
                    o["graph"] = AstraSoundCueCompiler.InspectGraph(graphJson);
                }));
            },
            category: "audio",
            tags: new[] { "audio", "soundcue", "graph", "inspect" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "soundcue_compile_preview",
            "Compile a SoundCue .tres or GraphJson (including procedural DspSynth nodes) and report resolved AudioStream properties.",
            Schema(new JsonObject
            {
                ["resPath"] = Prop("string", "res:// path to SoundCue .tres"),
                ["graphJson"] = Prop("string", "Optional inline GraphJson override"),
            }),
            args =>
            {
                string resPath = args["resPath"]?.GetValue<string>() ?? "";
                string graphJson = args["graphJson"]?.GetValue<string>() ?? "";
                float baseVol = 0f, basePitch = 1f;

                if (!string.IsNullOrWhiteSpace(resPath))
                {
                    if (!ResourceLoader.Exists(resPath))
                        return AstraMcpToolResult.Complete(Err("Resource not found: " + resPath));
                    var res = ResourceLoader.Load<Resource>(resPath);
                    if (res == null)
                        return AstraMcpToolResult.Complete(Err("Failed to load resource: " + resPath));
                    if (string.IsNullOrWhiteSpace(graphJson))
                        graphJson = res.Get("GraphJson").AsString();
                    baseVol = res.Get("VolumeDb").AsSingle();
                    basePitch = res.Get("PitchScale").AsSingle();
                }

                var compiled = AstraSoundCueCompiler.CompileFromJson(graphJson, baseVol, basePitch);
                return AstraMcpToolResult.Complete(Ok(o =>
                {
                    o["compiled"] = compiled.Stream != null;
                    o["streamClass"] = compiled.Stream != null ? compiled.Stream.GetClass() : "";
                    o["lengthSec"] = compiled.Stream != null ? Math.Round(compiled.Stream.GetLength(), 4) : 0.0;
                    o["volumeDb"] = Math.Round(compiled.VolumeDb, 3);
                    o["pitchScale"] = Math.Round(compiled.PitchScale, 4);
                    o["delaySeconds"] = Math.Round(compiled.DelaySeconds, 4);
                    o["attenuationActive"] = compiled.Attenuation.Active;
                }));
            },
            category: "audio",
            tags: new[] { "audio", "soundcue", "compile", "dspsynth" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "soundcue_edit_graph",
            "Add or update a node/connection in a SoundCue GraphJson (supports WavePlayer, DspSynth, Gain, Random, Mixer, Attenuation, etc.).",
            Schema(new JsonObject
            {
                ["resPath"] = Prop("string", "Optional res:// SoundCue .tres to modify in memory"),
                ["graphJson"] = Prop("string", "Optional inline GraphJson if resPath is omitted"),
                ["nodeId"] = Prop("string", "Node ID to add or update"),
                ["nodeType"] = Prop("string", "Node type (e.g. DspSynth, WavePlayer, Gain, Random, Mixer, Attenuation)"),
                ["nodeData"] = new JsonObject { ["type"] = "object", ["description"] = "Node data fields (e.g. weaponClass, rootMidi, morphX, morphY, streamPath, volumeDb)" },
                ["connectToNode"] = Prop("string", "Optional target node ID to connect from nodeId"),
                ["connectToPin"] = Prop("string", "Target input pin (default in0)"),
                ["x"] = Prop("number", "Graph X position (default 200)"),
                ["y"] = Prop("number", "Graph Y position (default 200)"),
            }, "nodeId"),
            args =>
            {
                string resPath = args["resPath"]?.GetValue<string>() ?? "";
                string graphJson = args["graphJson"]?.GetValue<string>() ?? "";
                Resource targetRes = null;

                if (!string.IsNullOrWhiteSpace(resPath))
                {
                    if (!ResourceLoader.Exists(resPath))
                        return AstraMcpToolResult.Complete(Err("Resource not found: " + resPath));
                    targetRes = ResourceLoader.Load<Resource>(resPath);
                    if (targetRes != null && string.IsNullOrWhiteSpace(graphJson))
                        graphJson = targetRes.Get("GraphJson").AsString();
                }

                if (string.IsNullOrWhiteSpace(graphJson))
                    graphJson = "{\"nodes\":[{\"id\":\"n_out\",\"type\":\"Output\",\"x\":620,\"y\":210,\"data\":{}}],\"connections\":[]}";

                var root = JsonNode.Parse(graphJson) as JsonObject ?? new JsonObject();
                var nodes = root["nodes"] as JsonArray ?? new JsonArray();
                var conns = root["connections"] as JsonArray ?? new JsonArray();
                root["nodes"] = nodes;
                root["connections"] = conns;

                string nodeId = args["nodeId"]?.GetValue<string>() ?? "";
                string nodeType = args["nodeType"]?.GetValue<string>() ?? "";
                JsonObject nodeData = args["nodeData"] as JsonObject;
                float gx = args["x"]?.GetValue<float>() ?? 200f;
                float gy = args["y"]?.GetValue<float>() ?? 200f;

                JsonObject existing = null;
                foreach (var item in nodes)
                {
                    if (item is JsonObject jo && jo["id"]?.GetValue<string>() == nodeId) { existing = jo; break; }
                }

                if (existing == null)
                {
                    if (string.IsNullOrWhiteSpace(nodeType))
                        return AstraMcpToolResult.Complete(Err("nodeType is required when creating a new node."));
                    existing = new JsonObject
                    {
                        ["id"] = nodeId,
                        ["type"] = nodeType,
                        ["x"] = gx,
                        ["y"] = gy,
                        ["data"] = nodeData?.DeepClone() ?? new JsonObject(),
                    };
                    nodes.Add(existing);
                }
                else
                {
                    if (!string.IsNullOrWhiteSpace(nodeType)) existing["type"] = nodeType;
                    if (nodeData != null)
                    {
                        var curData = existing["data"] as JsonObject ?? new JsonObject();
                        foreach (var kv in nodeData) curData[kv.Key] = kv.Value?.DeepClone();
                        existing["data"] = curData;
                    }
                }

                string connectTo = args["connectToNode"]?.GetValue<string>() ?? "";
                string connectPin = args["connectToPin"]?.GetValue<string>() ?? "in0";
                if (!string.IsNullOrWhiteSpace(connectTo))
                {
                    for (int i = conns.Count - 1; i >= 0; i--)
                    {
                        if (conns[i] is JsonObject co && co["toNode"]?.GetValue<string>() == connectTo && co["toPin"]?.GetValue<string>() == connectPin)
                            conns.RemoveAt(i);
                    }
                    conns.Add(new JsonObject
                    {
                        ["fromNode"] = nodeId,
                        ["fromPin"] = "out",
                        ["toNode"] = connectTo,
                        ["toPin"] = connectPin,
                    });
                }

                string updatedJson = root.ToJsonString();
                if (targetRes != null)
                    targetRes.Set("GraphJson", updatedJson);

                return AstraMcpToolResult.Complete(Ok(o =>
                {
                    o["nodeId"] = nodeId;
                    o["nodeCount"] = nodes.Count;
                    o["connectionCount"] = conns.Count;
                    o["graphJson"] = updatedJson;
                }));
            },
            category: "audio",
            requiresApproval: false,
            tags: new[] { "audio", "soundcue", "graph", "edit" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "soundcue_play_preview",
            "Compile and audition a SoundCue .tres or GraphJson in 3D via Astra.Audio (if spatial & available) or Godot AudioStreamPlayer.",
            Schema(new JsonObject
            {
                ["resPath"] = Prop("string", "res:// path to SoundCue .tres"),
                ["graphJson"] = Prop("string", "Optional inline GraphJson"),
                ["x"] = Prop("number", "Optional 3D world X"),
                ["y"] = Prop("number", "Optional 3D world Y"),
                ["z"] = Prop("number", "Optional 3D world Z"),
            }),
            args =>
            {
                string resPath = args["resPath"]?.GetValue<string>() ?? "";
                string graphJson = args["graphJson"]?.GetValue<string>() ?? "";
                float baseVol = 0f, basePitch = 1f;
                if (!string.IsNullOrWhiteSpace(resPath) && ResourceLoader.Exists(resPath))
                {
                    var res = ResourceLoader.Load<Resource>(resPath);
                    if (res != null)
                    {
                        if (string.IsNullOrWhiteSpace(graphJson)) graphJson = res.Get("GraphJson").AsString();
                        baseVol = res.Get("VolumeDb").AsSingle();
                        basePitch = res.Get("PitchScale").AsSingle();
                    }
                }
                var compiled = AstraSoundCueCompiler.CompileFromJson(graphJson, baseVol, basePitch);
                if (compiled.Stream == null)
                    return AstraMcpToolResult.Complete(Err("SoundCue compiled to a null AudioStream."));

                bool hasPos = args.ContainsKey("x") || args.ContainsKey("y") || args.ContainsKey("z");
                Vector3 pos = new(args["x"]?.GetValue<float>() ?? 0f, args["y"]?.GetValue<float>() ?? 0f, args["z"]?.GetValue<float>() ?? 0f);
                bool playedAstra = false;
                if (hasPos && AstraAudioRuntime.IsPlaybackAvailable && AstraAudioRuntime.Engine != null)
                    playedAstra = AstraAudioRuntime.Engine.PlayOneShot(compiled.Stream, pos, compiled.VolumeDb, compiled.PitchScale);

                if (!playedAstra && sceneRootProvider?.Invoke() is Node root)
                {
                    var p = new AudioStreamPlayer { Stream = compiled.Stream, VolumeDb = compiled.VolumeDb, PitchScale = compiled.PitchScale };
                    p.Finished += () => { if (GodotObject.IsInstanceValid(p)) p.QueueFree(); };
                    root.AddChild(p);
                    p.Play();
                }

                return AstraMcpToolResult.Complete(Ok(o =>
                {
                    o["played"] = true;
                    o["mode"] = playedAstra ? "astra_audio_3d" : "godot_2d";
                    o["streamClass"] = compiled.Stream.GetClass();
                }));
            },
            category: "audio",
            tags: new[] { "audio", "soundcue", "preview", "play" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "soundcue_save",
            "Persist an in-memory or edited SoundCue .tres resource back to disk (requires MRTR approval).",
            Schema(new JsonObject
            {
                ["resPath"] = Prop("string", "Target res:// path to save"),
                ["graphJson"] = Prop("string", "Optional GraphJson to assign before saving"),
            }, "resPath"),
            args =>
            {
                string resPath = args["resPath"]?.GetValue<string>() ?? "";
                if (!resPath.StartsWith("res://", StringComparison.OrdinalIgnoreCase))
                    return AstraMcpToolResult.Complete(Err("resPath must start with res://"));
                if (!ResourceLoader.Exists(resPath))
                    return AstraMcpToolResult.Complete(Err("SoundCue resource does not exist: " + resPath));

                var res = ResourceLoader.Load<Resource>(resPath);
                if (res == null)
                    return AstraMcpToolResult.Complete(Err("Failed to load resource: " + resPath));

                string graphJson = args["graphJson"]?.GetValue<string>();
                if (!string.IsNullOrWhiteSpace(graphJson))
                    res.Set("GraphJson", graphJson);

                Error err = ResourceSaver.Save(res, resPath);
                return AstraMcpToolResult.Complete(err == Error.Ok
                    ? Ok(o => { o["resPath"] = resPath; o["saved"] = true; })
                    : Err("ResourceSaver.Save failed: " + err));
            },
            category: "audio",
            requiresApproval: true,
            tags: new[] { "audio", "soundcue", "save", "disk" }
        ));

        registry.RegisterResource(new AstraMcpResourceDefinition(
            "arch://audio/soundcues",
            "SoundCue & SoundClass Catalog",
            "Lists all SoundCue and SoundClass .tres resources under res://Game/Audio.",
            "application/json",
            () =>
            {
                var cues = new JsonArray();
                var classes = new JsonArray();
                ScanDir("res://Game/Audio", cues, classes);
                return new JsonObject { ["soundCues"] = cues, ["soundClasses"] = classes }.ToJsonString();
            },
            cacheTtlMs: 2000
        ));

        registry.SaveSnippet(new AstraMcpSavedSnippet
        {
            Name = "soundcue_inspect_and_audition",
            Description = "Inspect a SoundCue graph and run a compilation preview in one Code Mode pipeline.",
            Tags = new[] { "audio", "soundcue", "qa" },
            Steps = new JsonArray(
                new JsonObject { ["op"] = "soundcue_list", ["saveAs"] = "catalog" },
                new JsonObject { ["op"] = "soundcue_compile_preview", ["args"] = new JsonObject { ["resPath"] = "res://Game/Audio/Cues/Footsteps/Cue_Footstep_Default.tres" }, ["saveAs"] = "preview" }),
            ReturnVars = new[] { "catalog", "preview" },
        });
    }

    private static void ScanDir(string dirPath, JsonArray cues, JsonArray classes)
    {
        using var dir = DirAccess.Open(dirPath);
        if (dir == null) return;
        dir.ListDirBegin();
        while (true)
        {
            string entry = dir.GetNext();
            if (string.IsNullOrEmpty(entry)) break;
            if (entry.StartsWith(".")) continue;
            string full = dirPath.TrimEnd('/') + "/" + entry;
            if (dir.CurrentIsDir())
                ScanDir(full, cues, classes);
            else if (entry.EndsWith(".tres", StringComparison.OrdinalIgnoreCase))
            {
                if (entry.StartsWith("SC_", StringComparison.OrdinalIgnoreCase)) classes.Add(full);
                else cues.Add(full);
            }
        }
        dir.ListDirEnd();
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
