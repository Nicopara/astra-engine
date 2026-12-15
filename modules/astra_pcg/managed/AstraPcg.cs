#nullable enable
using System;

namespace Astra.Pcg;

public static unsafe class AstraPcgSystem
{
    public static bool IsNativeAvailable => AstraPcgAbi.IsAvailable;

    public static int ExecuteLayer(
        ReadOnlySpan<AstraPcgSurfaceSample> samples,
        in AstraPcgLayerRule rule,
        ulong planetSeed,
        ReadOnlySpan<AstraPcgOutputPoint> exclusionPoints,
        float exclusionRadiusM,
        Span<AstraPcgOutputPoint> outPoints)
    {
        if (samples.IsEmpty || outPoints.IsEmpty) return 0;
        if (AstraPcgAbi.IsAvailable)
        {
            fixed (AstraPcgSurfaceSample* ps = samples)
            fixed (AstraPcgLayerRule* pr = &rule)
            fixed (AstraPcgOutputPoint* pe = exclusionPoints)
            fixed (AstraPcgOutputPoint* po = outPoints)
            {
                return AstraPcgAbi.ExecuteLayerFn(ps, samples.Length, pr, planetSeed, pe, exclusionPoints.Length, exclusionRadiusM, po, outPoints.Length);
            }
        }

        // Managed fallback for standalone tests outside Godot host
        int count = 0;
        float exclR2 = exclusionRadiusM * exclusionRadiusM;
        float selfR2 = rule.SelfPruneRadiusM * rule.SelfPruneRadiusM;
        for (int i = 0; i < samples.Length && count < outPoints.Length; i++)
        {
            ref readonly var s = ref samples[i];
            if (rule.MaterialMask != 0 && (rule.MaterialMask & (1 << Math.Clamp(s.MaterialId, 0, 30))) == 0) continue;
            if (s.AltitudeM < rule.MinAltM || s.AltitudeM > rule.MaxAltM) continue;
            float nlen = MathF.Sqrt(s.Nx * s.Nx + s.Ny * s.Ny + s.Nz * s.Nz);
            if (nlen <= 1e-5f || s.Ny / nlen < rule.MinUpDot) continue;
            ulong h = SplitMix64(planetSeed ^ ((ulong)rule.SeedSalt * 0x517cc1b727220a95UL) ^ (ulong)i);
            if (((h & 0xFFFFFFUL) / (float)0x1000000UL) > Math.Clamp(rule.Density01, 0f, 1f)) continue;

            if (exclusionRadiusM > 0.01f)
            {
                bool blocked = false;
                for (int e = 0; e < exclusionPoints.Length; e++)
                {
                    float dx = exclusionPoints[e].Px - s.Px, dy = exclusionPoints[e].Py - s.Py, dz = exclusionPoints[e].Pz - s.Pz;
                    if (dx * dx + dy * dy + dz * dz <= exclR2) { blocked = true; break; }
                }
                if (blocked) continue;
            }
            if (rule.SelfPruneRadiusM > 0.01f)
            {
                bool blocked = false;
                for (int p = 0; p < count; p++)
                {
                    float dx = outPoints[p].Px - s.Px, dy = outPoints[p].Py - s.Py, dz = outPoints[p].Pz - s.Pz;
                    if (dx * dx + dy * dy + dz * dz <= selfR2) { blocked = true; break; }
                }
                if (blocked) continue;
            }

            float lo = MathF.Max(0.05f, rule.MinScale), hi = MathF.Max(lo, rule.MaxScale);
            outPoints[count++] = new AstraPcgOutputPoint
            {
                Px = s.Px, Py = s.Py, Pz = s.Pz,
                Nx = rule.AlignToNormal != 0 ? s.Nx / nlen : 0f,
                Ny = rule.AlignToNormal != 0 ? s.Ny / nlen : 1f,
                Nz = rule.AlignToNormal != 0 ? s.Nz / nlen : 0f,
                YawRad = ((h >> 8) & 0xFFFFUL) / 65535f * (MathF.PI * 2f),
                Scale = lo + (((h >> 24) & 0xFFFFUL) / 65535f) * (hi - lo),
                Tint01 = ((h >> 40) & 0xFFFFUL) / 65535f,
                Variant = (uint)(h & 7UL),
                Seed = (uint)(h & 0xFFFFFFFFUL),
                LayerId = rule.LayerId,
            };
        }
        return count;
    }

    public static int SubScatter(
        ReadOnlySpan<AstraPcgOutputPoint> parentPoints,
        float minRadiusM,
        float maxRadiusM,
        int childrenPerParent,
        in AstraPcgLayerRule childRule,
        ulong planetSeed,
        Span<AstraPcgOutputPoint> outChildren)
    {
        if (parentPoints.IsEmpty || outChildren.IsEmpty || childrenPerParent <= 0) return 0;
        if (AstraPcgAbi.IsAvailable)
        {
            fixed (AstraPcgOutputPoint* pp = parentPoints)
            fixed (AstraPcgLayerRule* cr = &childRule)
            fixed (AstraPcgOutputPoint* oc = outChildren)
            {
                return AstraPcgAbi.SubScatterFn(pp, parentPoints.Length, minRadiusM, maxRadiusM, childrenPerParent, cr, planetSeed, oc, outChildren.Length);
            }
        }

        int count = 0;
        float rMin = MathF.Max(0.05f, minRadiusM), rMax = MathF.Max(rMin + 0.05f, maxRadiusM);
        for (int p = 0; p < parentPoints.Length && count < outChildren.Length; p++)
        {
            ref readonly var par = ref parentPoints[p];
            for (int c = 0; c < childrenPerParent && count < outChildren.Length; c++)
            {
                ulong h = SplitMix64(planetSeed ^ ((ulong)par.Seed * 0xbf58476d1ce4e5b9UL) ^ (ulong)c);
                float ang = ((h & 0xFFFFUL) / 65535f) * (MathF.PI * 2f);
                float dist = rMin + (((h >> 16) & 0xFFFFUL) / 65535f) * (rMax - rMin);
                float lo = MathF.Max(0.05f, childRule.MinScale), hi = MathF.Max(lo, childRule.MaxScale);
                outChildren[count++] = new AstraPcgOutputPoint
                {
                    Px = par.Px + MathF.Cos(ang) * dist,
                    Py = par.Py,
                    Pz = par.Pz + MathF.Sin(ang) * dist,
                    Nx = par.Nx, Ny = par.Ny, Nz = par.Nz,
                    YawRad = ((h >> 32) & 0xFFFFUL) / 65535f * (MathF.PI * 2f),
                    Scale = lo + (((h >> 48) & 0xFFFFUL) / 65535f) * (hi - lo),
                    Tint01 = 0.5f,
                    Variant = (uint)(h & 7UL),
                    Seed = (uint)(h & 0xFFFFFFFFUL),
                    LayerId = childRule.LayerId,
                };
            }
        }
        return count;
    }

    private static ulong SplitMix64(ulong x)
    {
        x += 0x9e3779b97f4a7c15UL;
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9UL;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebUL;
        return x ^ (x >> 31);
    }
}
