using Godot;

namespace Astra.Audio;

/// <summary>
/// Unreal-style Sound Cue resource compiled from a node graph into native Godot AudioStreams,
/// supporting SoundClass inheritance, runtime parameters, procedural DspSynth nodes, and Astra.Audio 3D attenuation.
/// </summary>
[Tool]
public partial class AstraSoundCue : Resource
{
    public const string DefaultGraphJson = """
        {
          "nodes": [
            { "id": "n_out", "type": "Output", "x": 620, "y": 210, "data": {} },
            { "id": "n_wave1", "type": "WavePlayer", "x": 180, "y": 210, "data": { "streamPath": "", "volumeDb": 0.0, "pitchScale": 1.0, "loop": false } }
          ],
          "connections": [
            { "fromNode": "n_wave1", "fromPin": "out", "toNode": "n_out", "toPin": "in0" }
          ]
        }
        """;

    [Export(PropertyHint.MultilineText)]
    public string GraphJson { get; set; } = DefaultGraphJson;

    [Export]
    public AstraSoundClass? SoundClass { get; set; }

    [Export]
    public string Bus { get; set; } = string.Empty;

    [Export]
    public float VolumeDb { get; set; } = 0.0f;

    [Export]
    public float PitchScale { get; set; } = 1.0f;

    [ExportGroup("Astra Audio Attenuation")]
    [Export] public bool OverrideAttenuation { get; set; }
    [Export] public bool UseSpatialAttenuation { get; set; }
    [Export] public bool DistanceAttenuation { get; set; } = true;
    [Export(PropertyHint.Enum, "Inverse:0,Linear:1,Curve:2,Disabled:3")] public int AttenuationMode { get; set; }
    [Export] public float MinDistance { get; set; } = 1.0f;
    [Export] public float MaxDistance { get; set; } = 500.0f;
    [Export] public bool AirAbsorptionEnabled { get; set; } = true;
    [Export] public bool OcclusionEnabled { get; set; } = true;
    [Export] public float OcclusionRadius { get; set; } = 1.0f;
    [Export] public bool TransmissionEnabled { get; set; } = true;
    [Export] public bool DirectivityEnabled { get; set; }
    [Export(PropertyHint.Range, "0,1,0.01")] public float DirectivityWeight { get; set; }
    [Export(PropertyHint.Range, "0,4,0.05")] public float DirectivityPower { get; set; } = 1.0f;
    [Export] public bool ReflectionsEnabled { get; set; }
    [Export] public bool ReverbSend { get; set; } = true;

    public readonly record struct AttenOverrideData(
        bool Active,
        int Mode,
        float MinDistance,
        float MaxDistance,
        bool Occlusion,
        bool AirAbsorption,
        bool ReverbSend);

    public readonly record struct CompiledCue(
        AudioStream? Stream,
        float VolumeDb,
        float PitchScale,
        float DelaySeconds = 0f,
        AttenOverrideData Attenuation = default);

    public AstraSoundClass.ResolvedSoundClass ResolveEffective()
    {
        var sc = SoundClass is not null
            ? SoundClass.Resolve()
            : new AstraSoundClass.ResolvedSoundClass("Master", 0f, 1f, false, true, 0, 1f, 500f, true, true, 1f, true, true);

        var bus = !string.IsNullOrWhiteSpace(Bus) ? Bus : sc.Bus;
        var vol = VolumeDb + sc.VolumeDb;
        var pitch = Mathf.Clamp(PitchScale * sc.PitchScale, 0.01f, 8.0f);

        if (OverrideAttenuation || SoundClass is null)
        {
            return new AstraSoundClass.ResolvedSoundClass(
                bus, vol, pitch,
                UseSpatialAttenuation, DistanceAttenuation, AttenuationMode,
                MinDistance, MaxDistance, AirAbsorptionEnabled, OcclusionEnabled,
                OcclusionRadius, TransmissionEnabled, ReverbSend);
        }

        return sc with { Bus = bus, VolumeDb = vol, PitchScale = pitch };
    }

    public AudioStream? CompileStream() => CompileWithModifiers().Stream;

    public CompiledCue CompileWithModifiers(Godot.Collections.Dictionary? parameters = null, string? startNodeId = null)
    {
        var eff = ResolveEffective();
        return CompileFromJson(GraphJson, eff.VolumeDb, eff.PitchScale, parameters, startNodeId);
    }

    public bool PlayOneShot3D(
        Vector3 worldPosition,
        float volumeOffsetDb = 0f,
        float pitchScale = 1f,
        float referenceDistance = 1.5f,
        float maxDistance = 32f,
        Godot.Collections.Dictionary? parameters = null)
    {
        if (!AstraAudioServer.IsPlaybackActive())
            return false;

        var eff = ResolveEffective();
        var compiled = CompileFromJson(GraphJson, eff.VolumeDb, eff.PitchScale, parameters);
        if (compiled.Stream is null)
            return false;

        float refDist = compiled.Attenuation.Active
            ? Mathf.Max(0.05f, compiled.Attenuation.MinDistance)
            : (eff.UseSpatialAttenuation ? Mathf.Max(0.05f, eff.MinDistance) : referenceDistance);
        float maxDist = compiled.Attenuation.Active
            ? Mathf.Max(refDist, compiled.Attenuation.MaxDistance)
            : (eff.UseSpatialAttenuation ? Mathf.Max(refDist, eff.MaxDistance) : maxDistance);

        return AstraAudioServer.PlayOneShot(
            compiled.Stream,
            worldPosition,
            compiled.VolumeDb + volumeOffsetDb,
            Mathf.Max(0.01f, compiled.PitchScale * pitchScale),
            refDist,
            maxDist);
    }

    public void ApplyTo(AudioStreamPlayer player) => ApplyToWithParams(player, null);

    public void ApplyToWithParams(AudioStreamPlayer player, Godot.Collections.Dictionary? parameters)
    {
        var eff = ResolveEffective();
        var compiled = CompileFromJson(GraphJson, eff.VolumeDb, eff.PitchScale, parameters);
        player.Stream = compiled.Stream;
        player.Bus = string.IsNullOrWhiteSpace(eff.Bus) ? "Master" : eff.Bus;
        player.VolumeDb = compiled.VolumeDb;
        player.PitchScale = compiled.PitchScale;
    }

    public void ApplyTo3D(AudioStreamPlayer3D player) => ApplyTo3DWithParams(player, null);

    public void ApplyTo3DWithParams(AudioStreamPlayer3D player, Godot.Collections.Dictionary? parameters)
    {
        var eff = ResolveEffective();
        var compiled = CompileFromJson(GraphJson, eff.VolumeDb, eff.PitchScale, parameters);
        player.Stream = compiled.Stream;
        player.Bus = string.IsNullOrWhiteSpace(eff.Bus) ? "Master" : eff.Bus;
        player.VolumeDb = compiled.VolumeDb;
        player.PitchScale = compiled.PitchScale;

        var atten = compiled.Attenuation.Active
            ? eff with
            {
                UseSpatialAttenuation = true,
                AttenuationMode = compiled.Attenuation.Mode,
                MinDistance = compiled.Attenuation.MinDistance,
                MaxDistance = compiled.Attenuation.MaxDistance,
                OcclusionEnabled = compiled.Attenuation.Occlusion,
                AirAbsorptionEnabled = compiled.Attenuation.AirAbsorption,
                ReverbSend = compiled.Attenuation.ReverbSend,
            }
            : eff;

        if (atten.UseSpatialAttenuation && atten.DistanceAttenuation && atten.AttenuationMode != 3)
        {
            player.UnitSize = Mathf.Max(0.05f, atten.MinDistance);
            player.MaxDistance = atten.AttenuationMode == 1 ? Mathf.Max(atten.MinDistance, atten.MaxDistance) : 0f;
        }
    }

    public AudioStreamPlayer3D CreatePlayer3D()
    {
        var player = new AudioStreamPlayer3D();
        ApplyTo3D(player);
        return player;
    }

    public static CompiledCue CompileFromJson(
        string? graphJson,
        float baseVolumeDb = 0f,
        float basePitchScale = 1f,
        Godot.Collections.Dictionary? parameters = null,
        string? startNodeId = null)
    {
        var c = Astra.Audio.AstraSoundCueCompiler.CompileFromJson(graphJson, baseVolumeDb, basePitchScale, parameters, startNodeId);
        return new CompiledCue(
            c.Stream,
            c.VolumeDb,
            c.PitchScale,
            c.DelaySeconds,
            new AttenOverrideData(
                c.Attenuation.Active,
                c.Attenuation.Mode,
                c.Attenuation.MinDistance,
                c.Attenuation.MaxDistance,
                c.Attenuation.Occlusion,
                c.Attenuation.AirAbsorption,
                c.Attenuation.ReverbSend));
    }
}
