using System.Collections.Generic;
using Godot;

namespace Astra.Audio;

/// <summary>
/// Hierarchical Unreal-style Sound Class resource defining shared Bus, Volume, Pitch,
/// and Astra.Audio spatialization defaults inherited by SoundCues.
/// </summary>
[Tool]
public partial class AstraSoundClass : Resource
{
    [Export] public AstraSoundClass? ParentClass { get; set; }
    [Export] public string Bus { get; set; } = string.Empty;
    [Export] public float VolumeDb { get; set; } = 0.0f;
    [Export] public float PitchScale { get; set; } = 1.0f;

    [ExportGroup("Astra Audio Defaults")]
    [Export] public bool InheritSpatialFromParent { get; set; } = true;
    [Export] public bool UseSpatialAttenuation { get; set; }
    [Export] public bool DistanceAttenuation { get; set; } = true;
    [Export(PropertyHint.Enum, "Inverse:0,Linear:1,Curve:2,Disabled:3")] public int AttenuationMode { get; set; }
    [Export] public float MinDistance { get; set; } = 1.0f;
    [Export] public float MaxDistance { get; set; } = 500.0f;
    [Export] public bool AirAbsorptionEnabled { get; set; } = true;
    [Export] public bool OcclusionEnabled { get; set; } = true;
    [Export] public float OcclusionRadius { get; set; } = 1.0f;
    [Export] public bool TransmissionEnabled { get; set; } = true;
    [Export] public bool ReverbSend { get; set; } = true;

    public readonly record struct ResolvedSoundClass(
        string Bus,
        float VolumeDb,
        float PitchScale,
        bool UseSpatialAttenuation,
        bool DistanceAttenuation,
        int AttenuationMode,
        float MinDistance,
        float MaxDistance,
        bool AirAbsorptionEnabled,
        bool OcclusionEnabled,
        float OcclusionRadius,
        bool TransmissionEnabled,
        bool ReverbSend);

    public ResolvedSoundClass Resolve()
    {
        var chain = new List<AstraSoundClass>();
        var visited = new HashSet<AstraSoundClass>();
        AstraSoundClass? cur = this;
        while (cur is not null && visited.Add(cur))
        {
            chain.Add(cur);
            cur = cur.ParentClass;
        }
        chain.Reverse();

        string bus = "Master";
        float volDb = 0f;
        float pitch = 1f;
        bool useSpatial = false, distAtten = true, air = true, occ = true, trans = true, reverb = true;
        int attenMode = 0;
        float minD = 1f, maxD = 500f, occRad = 1f;

        foreach (var sc in chain)
        {
            if (!string.IsNullOrWhiteSpace(sc.Bus)) bus = sc.Bus;
            volDb += sc.VolumeDb;
            pitch *= Mathf.Clamp(sc.PitchScale, 0.01f, 8.0f);
            if (!sc.InheritSpatialFromParent || sc == chain[0])
            {
                useSpatial = sc.UseSpatialAttenuation;
                distAtten = sc.DistanceAttenuation;
                attenMode = sc.AttenuationMode;
                minD = sc.MinDistance;
                maxD = sc.MaxDistance;
                air = sc.AirAbsorptionEnabled;
                occ = sc.OcclusionEnabled;
                occRad = sc.OcclusionRadius;
                trans = sc.TransmissionEnabled;
                reverb = sc.ReverbSend;
            }
        }

        return new ResolvedSoundClass(bus, volDb, pitch, useSpatial, distAtten, attenMode, minD, maxD, air, occ, occRad, trans, reverb);
    }
}
