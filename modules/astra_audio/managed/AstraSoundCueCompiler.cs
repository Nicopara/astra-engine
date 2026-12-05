#nullable disable
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json;
using System.Text.Json.Nodes;
using Astra.Dsp;
using Godot;

namespace Astra.Audio;

public readonly record struct AstraCueAttenuationData(
    bool Active,
    int Mode,
    float MinDistance,
    float MaxDistance,
    bool Occlusion,
    bool AirAbsorption,
    bool ReverbSend);

public readonly record struct AstraCompiledCue(
    AudioStream Stream,
    float VolumeDb,
    float PitchScale,
    float DelaySeconds = 0f,
    AstraCueAttenuationData Attenuation = default);

/// <summary>
/// Engine-level SoundCue node-graph compiler supporting WavePlayer, Random, Mixer, Switch, Branch,
/// Modulator, ContinuousModulator, Crossfade, Sequence, Delay, Looping, Attenuation, and procedural DspSynth.
/// </summary>
public static class AstraSoundCueCompiler
{
    private sealed class GraphNodeData
    {
        public string Id = "";
        public string Type = "";
        public JsonElement Data;
    }

    private sealed class GraphConnection
    {
        public string FromNode = "";
        public string ToNode = "";
        public string ToPin = "";
    }

    public static AstraCompiledCue CompileFromJson(
        string graphJson,
        float baseVolumeDb = 0f,
        float basePitchScale = 1f,
        Godot.Collections.Dictionary parameters = null,
        string startNodeId = null)
    {
        if (string.IsNullOrWhiteSpace(graphJson))
            return new AstraCompiledCue(null, baseVolumeDb, basePitchScale);

        try
        {
            using var doc = JsonDocument.Parse(graphJson);
            var root = doc.RootElement;
            if (!root.TryGetProperty("nodes", out var nodesEl) || nodesEl.ValueKind != JsonValueKind.Array)
                return new AstraCompiledCue(null, baseVolumeDb, basePitchScale);

            var nodes = new Dictionary<string, GraphNodeData>(StringComparer.Ordinal);
            GraphNodeData targetRoot = null;
            foreach (var n in nodesEl.EnumerateArray())
            {
                string id = GetString(n, "id");
                string type = GetString(n, "type");
                if (string.IsNullOrEmpty(id)) continue;
                var data = n.TryGetProperty("data", out var d) ? d.Clone() : default;
                var item = new GraphNodeData { Id = id, Type = type, Data = data };
                nodes[id] = item;
                if (!string.IsNullOrEmpty(startNodeId) && id == startNodeId) targetRoot = item;
                else if (string.IsNullOrEmpty(startNodeId) && type == "Output") targetRoot = item;
            }

            if (targetRoot == null)
                return new AstraCompiledCue(null, baseVolumeDb, basePitchScale);

            var connections = new List<GraphConnection>();
            if (root.TryGetProperty("connections", out var connsEl) && connsEl.ValueKind == JsonValueKind.Array)
            {
                foreach (var c in connsEl.EnumerateArray())
                {
                    string fromNode = GetString(c, "fromNode");
                    string toNode = GetString(c, "toNode");
                    string toPin = GetString(c, "toPin");
                    if (!string.IsNullOrEmpty(fromNode) && !string.IsNullOrEmpty(toNode))
                        connections.Add(new GraphConnection { FromNode = fromNode, ToNode = toNode, ToPin = toPin });
                }
            }

            var visited = new HashSet<string>(StringComparer.Ordinal);
            var result = CompileNode(targetRoot.Id, nodes, connections, parameters, visited);
            return new AstraCompiledCue(
                result.Stream,
                baseVolumeDb + result.VolumeDb,
                Mathf.Clamp(basePitchScale * result.PitchScale, 0.01f, 8.0f),
                result.DelaySeconds,
                result.Attenuation);
        }
        catch
        {
            return new AstraCompiledCue(null, baseVolumeDb, basePitchScale);
        }
    }

    public static JsonObject InspectGraph(string graphJson)
    {
        var summary = new JsonObject();
        if (string.IsNullOrWhiteSpace(graphJson))
        {
            summary["nodeCount"] = 0;
            summary["connectionCount"] = 0;
            summary["nodes"] = new JsonArray();
            summary["connections"] = new JsonArray();
            return summary;
        }

        try
        {
            var root = JsonNode.Parse(graphJson) as JsonObject;
            var nodes = root?["nodes"] as JsonArray ?? new JsonArray();
            var conns = root?["connections"] as JsonArray ?? new JsonArray();
            summary["nodeCount"] = nodes.Count;
            summary["connectionCount"] = conns.Count;
            summary["nodes"] = nodes.DeepClone();
            summary["connections"] = conns.DeepClone();
            return summary;
        }
        catch (Exception ex)
        {
            summary["error"] = ex.Message;
            return summary;
        }
    }

    private static AstraCompiledCue CompileNode(
        string nodeId,
        Dictionary<string, GraphNodeData> nodes,
        List<GraphConnection> connections,
        Godot.Collections.Dictionary parameters,
        HashSet<string> visited)
    {
        if (!visited.Add(nodeId) || !nodes.TryGetValue(nodeId, out var node))
            return new AstraCompiledCue(null, 0f, 1f);

        try
        {
            var inputs = connections
                .Where(c => c.ToNode == nodeId)
                .OrderBy(c => ParsePinIndex(c.ToPin))
                .ToList();

            AstraCompiledCue FirstInput() => inputs.Count > 0
                ? CompileNode(inputs[0].FromNode, nodes, connections, parameters, visited)
                : new AstraCompiledCue(null, 0f, 1f);

            AstraCompiledCue InputAtPin(int pinIdx)
            {
                var match = inputs.FirstOrDefault(c => ParsePinIndex(c.ToPin) == pinIdx);
                return match != null
                    ? CompileNode(match.FromNode, nodes, connections, parameters, visited)
                    : new AstraCompiledCue(null, 0f, 1f);
            }

            switch (node.Type)
            {
                case "Output":
                    return FirstInput();

                case "WavePlayer":
                {
                    string path = GetString(node.Data, "streamPath");
                    AudioStream stream = !string.IsNullOrWhiteSpace(path) && ResourceLoader.Exists(path)
                        ? ResourceLoader.Load<AudioStream>(path)
                        : null;
                    return new AstraCompiledCue(stream, GetFloat(node.Data, "volumeDb", 0f), GetFloat(node.Data, "pitchScale", 1f));
                }

                case "DspSynth":
                {
                    var gun = AstraBubbleGunParams.Default;
                    gun.WeaponClass = Math.Clamp(GetInt(node.Data, "weaponClass", 1), 0, 3);
                    gun.Scale = Math.Clamp(GetInt(node.Data, "scale", 1), 0, 4);
                    gun.RootMidiNote = Math.Clamp(GetInt(node.Data, "rootMidi", 60), 24, 96);

                    var doom = AstraDoomRigParams.Default;
                    doom.InputDrive = MathF.Max(1f, GetFloat(node.Data, "doomDrive", doom.InputDrive));
                    var tone = AstraToneFilterParams.Default;

                    float morphX = Math.Clamp(GetFloat(node.Data, "morphX", 0.35f), 0f, 1f);
                    float morphY = Math.Clamp(GetFloat(node.Data, "morphY", 0.15f), 0f, 1f);
                    float dur = Math.Clamp(GetFloat(node.Data, "durationSec", 0.45f), 0.15f, 4.0f);
                    int sampleRate = 44100;

                    short[] pcm16 = AstraDsp.BakeShotPcm16(in gun, in doom, in tone, morphX, morphY, sampleRate, dur, channels: 2);
                    byte[] rawBytes = new byte[pcm16.Length * sizeof(short)];
                    Buffer.BlockCopy(pcm16, 0, rawBytes, 0, rawBytes.Length);

                    var wav = new AudioStreamWav
                    {
                        Format = AudioStreamWav.FormatEnum.Format16Bits,
                        MixRate = sampleRate,
                        Stereo = true,
                        Data = rawBytes,
                    };
                    return new AstraCompiledCue(wav, GetFloat(node.Data, "volumeDb", 0f), GetFloat(node.Data, "pitchScale", 1f));
                }

                case "Gain":
                {
                    var child = FirstInput();
                    return child with
                    {
                        VolumeDb = child.VolumeDb + GetFloat(node.Data, "volumeDb", 0f),
                        PitchScale = child.PitchScale * GetFloat(node.Data, "pitchScale", 1f),
                    };
                }

                case "Delay":
                {
                    var child = FirstInput();
                    float minD = Mathf.Max(0f, GetFloat(node.Data, "minDelay", 0f));
                    float maxD = Mathf.Max(minD, GetFloat(node.Data, "maxDelay", 0.5f));
                    return child with { DelaySeconds = child.DelaySeconds + (float)GD.RandRange(minD, maxD) };
                }

                case "Looping":
                {
                    var child = FirstInput();
                    if (child.Stream == null) return child;
                    int loopCount = Mathf.Max(0, GetInt(node.Data, "loopCount", 0));
                    var playlist = new AudioStreamPlaylist { Loop = loopCount == 0 };
                    int repeatCount = loopCount == 0 ? 1 : Math.Min(loopCount, 16);
                    playlist.StreamCount = repeatCount;
                    for (int i = 0; i < repeatCount; i++) playlist.SetListStream(i, child.Stream);
                    return child with { Stream = playlist };
                }

                case "Random":
                {
                    var randomizer = new AudioStreamRandomizer
                    {
                        PlaybackMode = GetBool(node.Data, "avoidRepeats", true)
                            ? AudioStreamRandomizer.PlaybackModeEnum.RandomNoRepeats
                            : AudioStreamRandomizer.PlaybackModeEnum.Random,
                    };
                    float[] weights = GetFloatArray(node.Data, "weights");
                    int added = 0;
                    for (int i = 0; i < inputs.Count; i++)
                    {
                        var child = CompileNode(inputs[i].FromNode, nodes, connections, parameters, visited);
                        if (child.Stream == null) continue;
                        float w = i < weights.Length ? Mathf.Max(0.001f, weights[i]) : 1.0f;
                        randomizer.AddStream(added++, child.Stream, w);
                    }
                    return new AstraCompiledCue(added > 0 ? randomizer : null, 0f, 1f);
                }

                case "Modulator":
                {
                    var child = FirstInput();
                    if (child.Stream == null) return new AstraCompiledCue(null, 0f, 1f);
                    float minPitch = Mathf.Max(0.05f, GetFloat(node.Data, "minPitch", 0.92f));
                    float maxPitch = Mathf.Max(minPitch, GetFloat(node.Data, "maxPitch", 1.08f));
                    float minVol = GetFloat(node.Data, "minVolumeDb", -2.0f);
                    float maxVol = Mathf.Max(minVol, GetFloat(node.Data, "maxVolumeDb", 1.0f));
                    var randomizer = child.Stream as AudioStreamRandomizer ?? new AudioStreamRandomizer();
                    if (randomizer.StreamsCount == 0) randomizer.AddStream(0, child.Stream, 1.0f);
                    float midPitch = Mathf.Sqrt(minPitch * maxPitch);
                    randomizer.RandomPitch = Mathf.Max(1.0f, maxPitch / Mathf.Max(0.05f, midPitch));
                    float midVol = (minVol + maxVol) * 0.5f;
                    randomizer.RandomVolumeOffsetDb = Mathf.Max(0.0f, (maxVol - minVol) * 0.5f);
                    return child with { Stream = randomizer, VolumeDb = child.VolumeDb + midVol, PitchScale = child.PitchScale * midPitch };
                }

                case "ContinuousModulator":
                {
                    var child = FirstInput();
                    if (child.Stream == null) return child;
                    string pName = GetString(node.Data, "paramName", "Speed");
                    float pMin = GetFloat(node.Data, "paramMin", 0f);
                    float pMax = Mathf.Max(pMin + 0.001f, GetFloat(node.Data, "paramMax", 1f));
                    float raw = ReadParamFloat(parameters, pName, GetFloat(node.Data, "defaultParam", 0.5f));
                    float t = Mathf.Clamp((raw - pMin) / (pMax - pMin), 0f, 1f);
                    float pitch = Mathf.Lerp(GetFloat(node.Data, "minPitch", 0.85f), GetFloat(node.Data, "maxPitch", 1.25f), t);
                    float vol = Mathf.Lerp(GetFloat(node.Data, "minVolumeDb", -6f), GetFloat(node.Data, "maxVolumeDb", 2f), t);
                    return child with { VolumeDb = child.VolumeDb + vol, PitchScale = child.PitchScale * pitch };
                }

                case "Switch":
                {
                    int idx = ReadParamInt(parameters, GetString(node.Data, "paramName", "SurfaceType"), GetInt(node.Data, "defaultIndex", 0));
                    var chosen = InputAtPin(idx);
                    return chosen.Stream != null ? chosen : FirstInput();
                }

                case "Branch":
                {
                    bool cond = ReadParamBool(parameters, GetString(node.Data, "paramName", "Condition"), GetBool(node.Data, "defaultValue", true));
                    var chosen = InputAtPin(cond ? 0 : 1);
                    return chosen.Stream != null ? chosen : FirstInput();
                }

                case "Mixer":
                {
                    var sync = new AudioStreamSynchronized();
                    float[] gains = GetFloatArray(node.Data, "gainsDb");
                    var valid = new List<(AudioStream stream, float gain)>();
                    for (int i = 0; i < inputs.Count; i++)
                    {
                        var child = CompileNode(inputs[i].FromNode, nodes, connections, parameters, visited);
                        if (child.Stream == null) continue;
                        valid.Add((child.Stream, (i < gains.Length ? gains[i] : 0f) + child.VolumeDb));
                    }
                    sync.StreamCount = valid.Count;
                    for (int i = 0; i < valid.Count; i++)
                    {
                        sync.SetSyncStream(i, valid[i].stream);
                        sync.SetSyncStreamVolume(i, valid[i].gain);
                    }
                    return new AstraCompiledCue(valid.Count > 0 ? sync : null, 0f, 1f);
                }

                case "CrossfadeByDistance":
                case "CrossfadeByParam":
                {
                    bool byDist = node.Type == "CrossfadeByDistance";
                    string pName = byDist ? "distance" : GetString(node.Data, "paramName", "Intensity");
                    float defVal = byDist ? GetFloat(node.Data, "defaultDistance", 10f) : GetFloat(node.Data, "defaultParam", 0.5f);
                    float val = ReadParamFloat(parameters, pName, defVal);
                    float[] fiS = GetFloatArray(node.Data, "fadeInStart");
                    float[] fiE = GetFloatArray(node.Data, "fadeInEnd");
                    float[] foS = GetFloatArray(node.Data, "fadeOutStart");
                    float[] foE = GetFloatArray(node.Data, "fadeOutEnd");
                    var sync = new AudioStreamSynchronized();
                    var valid = new List<(AudioStream stream, float gainDb)>();
                    for (int i = 0; i < inputs.Count; i++)
                    {
                        var child = CompileNode(inputs[i].FromNode, nodes, connections, parameters, visited);
                        if (child.Stream == null) continue;
                        float fi0 = i < fiS.Length ? fiS[i] : (i == 0 ? -1e6f : i * 0.4f);
                        float fi1 = i < fiE.Length ? fiE[i] : (i == 0 ? 0f : i * 0.6f);
                        float fo0 = i < foS.Length ? foS[i] : (i + 1) * 0.6f;
                        float fo1 = i < foE.Length ? foE[i] : (i == inputs.Count - 1 ? 1e6f : (i + 1) * 0.9f);
                        float wIn = fi1 > fi0 ? Mathf.Clamp((val - fi0) / (fi1 - fi0), 0f, 1f) : (val >= fi0 ? 1f : 0f);
                        float wOut = fo1 > fo0 ? Mathf.Clamp(1f - (val - fo0) / (fo1 - fo0), 0f, 1f) : (val <= fo1 ? 1f : 0f);
                        float w = Mathf.Clamp(wIn * wOut, 0f, 1f);
                        valid.Add((child.Stream, (w <= 0.001f ? -80f : Mathf.LinearToDb(w)) + child.VolumeDb));
                    }
                    sync.StreamCount = valid.Count;
                    for (int i = 0; i < valid.Count; i++)
                    {
                        sync.SetSyncStream(i, valid[i].stream);
                        sync.SetSyncStreamVolume(i, valid[i].gainDb);
                    }
                    return new AstraCompiledCue(valid.Count > 0 ? sync : null, 0f, 1f);
                }

                case "Sequence":
                case "Concatenator":
                {
                    var playlist = new AudioStreamPlaylist
                    {
                        FadeTime = Mathf.Max(0f, GetFloat(node.Data, "fadeTime", 0f)),
                        Loop = GetBool(node.Data, "loop", false),
                        Shuffle = GetBool(node.Data, "shuffle", false),
                    };
                    var valid = new List<AudioStream>();
                    foreach (var input in inputs)
                    {
                        var child = CompileNode(input.FromNode, nodes, connections, parameters, visited);
                        if (child.Stream != null) valid.Add(child.Stream);
                    }
                    playlist.StreamCount = valid.Count;
                    for (int i = 0; i < valid.Count; i++) playlist.SetListStream(i, valid[i]);
                    return new AstraCompiledCue(valid.Count > 0 ? playlist : null, 0f, 1f);
                }

                case "Attenuation":
                {
                    var child = FirstInput();
                    return child with
                    {
                        Attenuation = new AstraCueAttenuationData(
                            true,
                            GetInt(node.Data, "attenuationMode", 1),
                            GetFloat(node.Data, "minDistance", 1.5f),
                            GetFloat(node.Data, "maxDistance", 40f),
                            GetBool(node.Data, "occlusion", true),
                            GetBool(node.Data, "airAbsorption", true),
                            GetBool(node.Data, "reverbSend", true)),
                    };
                }

                default:
                    return new AstraCompiledCue(null, 0f, 1f);
            }
        }
        finally
        {
            visited.Remove(nodeId);
        }
    }

    private static float ReadParamFloat(Godot.Collections.Dictionary p, string key, float fallback)
        => p != null && p.TryGetValue(key, out var v) ? v.AsSingle() : fallback;
    private static int ReadParamInt(Godot.Collections.Dictionary p, string key, int fallback)
        => p != null && p.TryGetValue(key, out var v) ? v.AsInt32() : fallback;
    private static bool ReadParamBool(Godot.Collections.Dictionary p, string key, bool fallback)
        => p != null && p.TryGetValue(key, out var v) ? v.AsBool() : fallback;

    private static int ParsePinIndex(string pin)
        => pin.StartsWith("in", StringComparison.Ordinal) && int.TryParse(pin.AsSpan(2), out int idx) ? idx : 0;

    private static string GetString(JsonElement el, string prop, string fallback = "")
        => el.ValueKind == JsonValueKind.Object && el.TryGetProperty(prop, out var v) && v.ValueKind == JsonValueKind.String
            ? v.GetString() ?? fallback : fallback;
    private static int GetInt(JsonElement el, string prop, int fallback = 0)
        => el.ValueKind == JsonValueKind.Object && el.TryGetProperty(prop, out var v) && v.TryGetInt32(out int iv) ? iv : fallback;
    private static float GetFloat(JsonElement el, string prop, float fallback = 0f)
        => el.ValueKind == JsonValueKind.Object && el.TryGetProperty(prop, out var v) && v.TryGetSingle(out float f) ? f : fallback;
    private static bool GetBool(JsonElement el, string prop, bool fallback = false)
        => el.ValueKind == JsonValueKind.Object && el.TryGetProperty(prop, out var v) && v.ValueKind is JsonValueKind.True or JsonValueKind.False
            ? v.GetBoolean() : fallback;

    private static float[] GetFloatArray(JsonElement el, string prop)
    {
        if (el.ValueKind != JsonValueKind.Object || !el.TryGetProperty(prop, out var v) || v.ValueKind != JsonValueKind.Array)
            return Array.Empty<float>();
        var list = new List<float>();
        foreach (var item in v.EnumerateArray())
            if (item.TryGetSingle(out float f)) list.Add(f);
        return list.ToArray();
    }
}
