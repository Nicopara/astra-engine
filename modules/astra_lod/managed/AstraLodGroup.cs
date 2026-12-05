#nullable enable
using System;
using System.Numerics;

namespace Astra.Lod;

public enum AstraLodFadeMode
{
    None = 0,
    CrossFade = 1,
    SpeedTree = 2,
}

public readonly struct AstraLodLevel
{
    public readonly float ScreenRelativeTransitionHeight;
    public readonly float FadeTransitionWidth;

    public AstraLodLevel(float screenRelativeTransitionHeight, float fadeTransitionWidth = 0.1f)
    {
        ScreenRelativeTransitionHeight = Math.Clamp(screenRelativeTransitionHeight, 0.001f, 1.0f);
        FadeTransitionWidth = Math.Clamp(fadeTransitionWidth, 0.0f, 0.5f);
    }
}

/// <summary>
/// Unity-style LODGroup state & evaluator backed by AstraLodRuntime.
/// Supports up to 4 LOD levels + Culled, screen-relative height thresholds, hysteresis, and ForceLOD.
/// </summary>
public sealed class AstraLodGroup
{
    private AstraLodLevel[] _levels =
    {
        new(0.10f, 0.10f),
        new(0.05f, 0.10f),
        new(0.02f, 0.10f),
        new(0.008f, 0.08f),
    };

    public Vector3 LocalReferencePoint { get; set; } = Vector3.Zero;
    public float Size { get; set; } = 2.0f;
    public AstraLodFadeMode FadeMode { get; set; } = AstraLodFadeMode.CrossFade;
    public bool Enabled { get; set; } = true;
    public int ForcedLod { get; private set; } = -1;
    public int CurrentLod { get; private set; } = 0;
    public float LastScreenRelativeHeight { get; private set; } = 1.0f;
    public int LodCount => _levels.Length;

    public void SetLODs(params AstraLodLevel[] levels)
    {
        if (levels == null || levels.Length == 0) return;
        _levels = (AstraLodLevel[])levels.Clone();
        Array.Sort(_levels, (a, b) => b.ScreenRelativeTransitionHeight.CompareTo(a.ScreenRelativeTransitionHeight));
    }

    public ReadOnlySpan<AstraLodLevel> GetLODs() => _levels;

    public void ForceLOD(int index) => ForcedLod = index;

    public int Evaluate(Vector3 worldOrigin, Vector3 cameraPos, float tanHalfFov, float lodBias = 1.0f, float hysteresisRatio = 0.12f)
    {
        if (!Enabled) return CurrentLod;
        if (ForcedLod >= 0)
        {
            CurrentLod = Math.Clamp(ForcedLod, 0, _levels.Length);
            return CurrentLod;
        }

        Vector3 center = worldOrigin + LocalReferencePoint;
        float dist = MathF.Max(0.25f, Vector3.Distance(center, cameraPos));
        float relHeight = (MathF.Max(0.05f, Size) * Math.Clamp(lodBias, 0.25f, 3.0f)) / (2.0f * MathF.Max(0.05f, tanHalfFov) * dist);
        LastScreenRelativeHeight = relHeight;

        int next = _levels.Length; // Culled
        for (int i = 0; i < _levels.Length; i++)
        {
            if (relHeight >= _levels[i].ScreenRelativeTransitionHeight)
            {
                next = i;
                break;
            }
        }

        if (next != CurrentLod && hysteresisRatio > 0.001f)
        {
            if (next < CurrentLod && next < _levels.Length)
            {
                if (relHeight < _levels[next].ScreenRelativeTransitionHeight * (1.0f + hysteresisRatio))
                    next = CurrentLod;
            }
            else if (next > CurrentLod && CurrentLod < _levels.Length)
            {
                if (relHeight > _levels[CurrentLod].ScreenRelativeTransitionHeight * (1.0f - hysteresisRatio))
                    next = CurrentLod;
            }
        }

        CurrentLod = next;
        return CurrentLod;
    }
}
