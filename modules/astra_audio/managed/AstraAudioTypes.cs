using System;

namespace Astra.Audio;

/// <summary>
/// Acoustic surface materials supported by <see cref="AstraAudioEngine"/>.
/// Mapped internally to Vercidium Audio material properties.
/// </summary>
public enum AstraAudioMaterial
{
    Air = 0,
    Stone,
    Concrete,
    ConcretePolished,
    Brick,
    WoodIndoor,
    WoodOutdoor,
    Dirt,
    Grass,
    Gravel,
    Sand,
    Mud,
    Snow,
    Ice,
    Metal,
    Glass,
    Water,
    Cloth,
    Gyprock,
    Tile,
    Marble,
    Foliage,
}

/// <summary>
/// Configuration for initializing an <see cref="AstraAudioEngine"/> world.
/// </summary>
public sealed class AstraAudioWorldConfig
{
    public string WorldName { get; set; } = "AstraAudioWorld";
    public Godot.Vector3 WorldSize { get; set; } = new(512f, 256f, 512f);
    public Godot.Vector3 WorldCenter { get; set; } = Godot.Vector3.Zero;
    public float MetersPerUnit { get; set; } = 1.0f;
    public float SpeedOfSound { get; set; } = 343.0f;
    public float Epsilon { get; set; } = 0.001f;

    /// <summary>
    /// 0 uses <see cref="vaudio.ThreadStatistics.BackgroundThreadCount"/> (CPU count - 1).
    /// </summary>
    public int MaxConcurrency { get; set; } = 0;

    public int MaxGroupedReverbSlots { get; set; } = 4;
    public bool EnableHrtf { get; set; } = true;
    public bool EnablePlayback { get; set; } = true;
    public float MasterVolume { get; set; } = 1.0f;
    public string? OutputDeviceName { get; set; } = null;
}

/// <summary>
/// Opaque handle referencing a geometry primitive (or subtree) registered with <see cref="AstraAudioEngine"/>.
/// </summary>
public readonly record struct AstraAudioGeometryHandle(ulong Id)
{
    public bool IsValid => Id != 0;
    public static AstraAudioGeometryHandle Invalid => default;
}

/// <summary>
/// Opaque handle referencing a persistent/looping spatial voice managed by <see cref="AstraAudioEngine"/>.
/// </summary>
public readonly record struct AstraAudioVoiceHandle(ulong Id)
{
    public bool IsValid => Id != 0;
    public static AstraAudioVoiceHandle Invalid => default;
}

/// <summary>
/// Real-time raytraced muffling result between the listener and a source position.
/// Gains are in [0, 1] where 1 means unmuffled.
/// </summary>
public readonly record struct AstraAudioMuffling(float GainLF, float GainHF, bool Raytraced);

/// <summary>
/// Runtime diagnostics and counters for <see cref="AstraAudioEngine"/>.
/// </summary>
public readonly record struct AstraAudioStats(
    bool IsInitialized,
    bool IsPlaybackActive,
    bool HrtfEnabled,
    int ActiveGeometryCount,
    int ActiveSourceCount,
    long TotalPlays,
    double LastRaytraceUpdateUs,
    double LastRaytraceTimeMs);

internal static class AstraAudioMaterialMap
{
    public static vaudio.MaterialType ToVaudio(AstraAudioMaterial material) => material switch
    {
        AstraAudioMaterial.Air => vaudio.MaterialType.Air,
        AstraAudioMaterial.Stone => vaudio.MaterialType.Rock,
        AstraAudioMaterial.Concrete => vaudio.MaterialType.Concrete,
        AstraAudioMaterial.ConcretePolished => vaudio.MaterialType.ConcretePolished,
        AstraAudioMaterial.Brick => vaudio.MaterialType.Brick,
        AstraAudioMaterial.WoodIndoor => vaudio.MaterialType.WoodIndoor,
        AstraAudioMaterial.WoodOutdoor => vaudio.MaterialType.WoodOutdoor,
        AstraAudioMaterial.Dirt => vaudio.MaterialType.Dirt,
        AstraAudioMaterial.Grass => vaudio.MaterialType.Grass,
        AstraAudioMaterial.Gravel => vaudio.MaterialType.Gravel,
        AstraAudioMaterial.Sand => vaudio.MaterialType.Sand,
        AstraAudioMaterial.Mud => vaudio.MaterialType.Mud,
        AstraAudioMaterial.Snow => vaudio.MaterialType.Snow,
        AstraAudioMaterial.Ice => vaudio.MaterialType.Ice,
        AstraAudioMaterial.Metal => vaudio.MaterialType.Metal,
        AstraAudioMaterial.Glass => vaudio.MaterialType.Glass,
        AstraAudioMaterial.Water => vaudio.MaterialType.Water,
        AstraAudioMaterial.Cloth => vaudio.MaterialType.Cloth,
        AstraAudioMaterial.Gyprock => vaudio.MaterialType.Gyprock,
        AstraAudioMaterial.Tile => vaudio.MaterialType.Tile,
        AstraAudioMaterial.Marble => vaudio.MaterialType.Marble,
        AstraAudioMaterial.Foliage => vaudio.MaterialType.Leaf,
        _ => vaudio.MaterialType.Rock,
    };
}
