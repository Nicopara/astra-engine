using System;
using System.Collections.Generic;
using Astra.Pcg;

static void Assert(bool cond, string msg)
{
    if (!cond) throw new InvalidOperationException("ASSERT FAILED: " + msg);
}

Span<AstraPcgSurfaceSample> samples = stackalloc AstraPcgSurfaceSample[64];
for (int i = 0; i < 64; i++)
{
    samples[i] = new AstraPcgSurfaceSample
    {
        Px = (i % 8) * 2.0f,
        Py = 0f,
        Pz = (i / 8) * 2.0f,
        Nx = 0f,
        Ny = 1f,
        Nz = 0f,
        AltitudeM = 10f,
        MaterialId = (i % 4 == 0) ? 2 : 1,
        BiomeId = 0,
        Temp01 = 0.6f,
        Humidity01 = 0.6f,
        Continentalness01 = 0.5f,
    };
}

var heroRule = new AstraPcgLayerRule
{
    LayerId = 1,
    Kind = (int)AstraPcgLayerKind.Hero,
    SeedSalt = 101,
    Density01 = 0.45f,
    MinUpDot = 0.7f,
    MinAltM = -50f,
    MaxAltM = 500f,
    MaterialMask = 1 << 1,
    SelfPruneRadiusM = 5.0f,
    MinScale = 0.9f,
    MaxScale = 1.4f,
    MaxTiltRad = 0.05f,
    AlignToNormal = 1,
};

var slopeRule = heroRule;
slopeRule.Density01 = 1f;
slopeRule.SelfPruneRadiusM = 0f;
slopeRule.MinUpDot = 0.8f;
Span<AstraPcgSurfaceSample> slopes = stackalloc AstraPcgSurfaceSample[]
{
    new() { Px = 1f, Nx = 4f, Ny = 3f, MaterialId = 1 },
    new() { Px = 2f, Nx = 3f, Ny = 4f, MaterialId = 1 },
};
Span<AstraPcgOutputPoint> slopePoints = stackalloc AstraPcgOutputPoint[2];
int slopeCount = AstraPcgSystem.ExecuteLayer(slopes, slopeRule, 133742UL, ReadOnlySpan<AstraPcgOutputPoint>.Empty, 0f, slopePoints);
Assert(slopeCount == 1 && slopePoints[0].Px == 2f, "MinUpDot should reject the steep slope and include the threshold");

Span<AstraPcgOutputPoint> heroes = stackalloc AstraPcgOutputPoint[32];
int heroCount = AstraPcgSystem.ExecuteLayer(samples, heroRule, 133742UL, ReadOnlySpan<AstraPcgOutputPoint>.Empty, 0f, heroes);
Assert(heroCount > 0 && heroCount < 20, $"Expected pruned hero count in (0,20), got {heroCount}");

// Verify self-pruning distance
for (int i = 0; i < heroCount; i++)
{
    for (int j = i + 1; j < heroCount; j++)
    {
        float dx = heroes[i].Px - heroes[j].Px, dz = heroes[i].Pz - heroes[j].Pz;
        Assert(dx * dx + dz * dz >= 4.9f * 4.9f, "Self-pruning violated");
    }
}

// Sub-scatter around hero points
var subRule = new AstraPcgLayerRule
{
    LayerId = 2,
    Kind = (int)AstraPcgLayerKind.SubScatter,
    SeedSalt = 202,
    Density01 = 1.0f,
    MinScale = 0.5f,
    MaxScale = 0.9f,
    AlignToNormal = 1,
};
Span<AstraPcgOutputPoint> children = stackalloc AstraPcgOutputPoint[128];
int childCount = AstraPcgSystem.SubScatter(heroes[..heroCount], 0.8f, 2.2f, 3, subRule, 133742UL, children);
Assert(childCount == heroCount * 3, $"Expected {heroCount * 3} sub-scatter children, got {childCount}");

Console.WriteLine($"AstraPcg AbiMode={(AstraPcgSystem.IsNativeAvailable ? "native_v1" : "managed_fallback")}");

// ============================================================================
// Native ABI coverage (deterministic native-only golden).
// The managed fallback in this module is a coarser standalone approximation,
// not an output-equivalent implementation, so native output is validated
// against an in-test port of astra_pcg_abi.cpp instead.
// ============================================================================
if (AstraPcgAbi.IsAvailable)
{
    // Determinism: identical input -> bit-identical output.
    Span<AstraPcgOutputPoint> heroRun2 = stackalloc AstraPcgOutputPoint[32];
    int heroCount2 = AstraPcgSystem.ExecuteLayer(samples, heroRule, 133742UL, ReadOnlySpan<AstraPcgOutputPoint>.Empty, 0f, heroRun2);
    Assert(heroCount2 == heroCount, "ExecuteLayer must be deterministic");
    for (int i = 0; i < heroCount; i++)
        Assert(SamePoint(heroRun2[i], heroes[i]), $"ExecuteLayer not deterministic at point {i}");

    Span<AstraPcgOutputPoint> childRun2 = stackalloc AstraPcgOutputPoint[128];
    int childRun2Count = AstraPcgSystem.SubScatter(heroes[..heroCount], 0.8f, 2.2f, 3, subRule, 133742UL, childRun2);
    Assert(childRun2Count == childCount, "SubScatter must be deterministic");
    for (int i = 0; i < childCount; i++)
        Assert(SamePoint(childRun2[i], children[i]), $"SubScatter not deterministic at point {i}");

    // Golden: native ExecuteLayer must match the C++ reference port.
    for (int caseIdx = 0; caseIdx < 4; caseIdx++)
    {
        var rule = new AstraPcgLayerRule
        {
            LayerId = caseIdx + 1,
            Kind = (int)AstraPcgLayerKind.Hero,
            SeedSalt = (uint)(101 + caseIdx),
            Density01 = caseIdx switch { 0 => 0.45f, 1 => 0.7f, 2 => 1.0f, _ => 0.3f },
            MinAltM = -50f,
            MaxAltM = 500f,
            MaterialMask = caseIdx == 1 ? (1 << 2) : 0,
            SelfPruneRadiusM = caseIdx switch { 0 => 5.0f, 1 => 0f, _ => 2.5f },
            MinScale = 0.9f,
            MaxScale = 1.4f,
            MaxTiltRad = 0.05f,
            AlignToNormal = 1,
            NoiseFreq = caseIdx >= 2 ? 2.5f : 0f,
            NoiseThresh = caseIdx >= 2 ? 0.4f : 0f,
        };
        ReadOnlySpan<AstraPcgOutputPoint> exclusion = caseIdx == 3 ? heroes[..heroCount] : ReadOnlySpan<AstraPcgOutputPoint>.Empty;
        float exclusionRadius = caseIdx == 3 ? 3.0f : 0f;

        AstraPcgOutputPoint[] nativeOut = new AstraPcgOutputPoint[64];
        int nativeCount = AstraPcgSystem.ExecuteLayer(samples, rule, 133742UL, exclusion, exclusionRadius, nativeOut);
        (int Count, List<AstraPcgOutputPoint> Points) refResult = ReferenceExecuteLayer(samples, rule, 133742UL, exclusion, exclusionRadius);
        Assert(nativeCount == refResult.Count, $"ExecuteLayer golden case {caseIdx}: native {nativeCount} != reference {refResult.Count}");
        for (int i = 0; i < nativeCount; i++)
        {
            AstraPcgOutputPoint a = nativeOut[i];
            AstraPcgOutputPoint b = refResult.Points[i];
            Assert(Math.Abs(a.Px - b.Px) < 1e-6f && Math.Abs(a.Py - b.Py) < 1e-6f && Math.Abs(a.Pz - b.Pz) < 1e-6f, $"ExecuteLayer golden case {caseIdx} pos {i}");
            Assert(Math.Abs(a.Nx - b.Nx) < 1e-6f && Math.Abs(a.Ny - b.Ny) < 1e-6f && Math.Abs(a.Nz - b.Nz) < 1e-6f, $"ExecuteLayer golden case {caseIdx} normal {i}");
            Assert(Math.Abs(a.YawRad - b.YawRad) < 1e-5f, $"ExecuteLayer golden case {caseIdx} yaw {i}");
            Assert(Math.Abs(a.TiltXRad - b.TiltXRad) < 1e-6f && Math.Abs(a.TiltZRad - b.TiltZRad) < 1e-6f, $"ExecuteLayer golden case {caseIdx} tilt {i}");
            Assert(Math.Abs(a.Scale - b.Scale) < 1e-6f && Math.Abs(a.Tint01 - b.Tint01) < 1e-6f, $"ExecuteLayer golden case {caseIdx} scale/tint {i}");
            Assert(a.Variant == b.Variant && a.Seed == b.Seed && a.LayerId == b.LayerId, $"ExecuteLayer golden case {caseIdx} id {i}");
        }
    }

    // Golden: native SubScatter must match the C++ reference port.
    for (int caseIdx = 0; caseIdx < 3; caseIdx++)
    {
        var rule = new AstraPcgLayerRule
        {
            LayerId = 2,
            Kind = (int)AstraPcgLayerKind.SubScatter,
            SeedSalt = (uint)(202 + caseIdx),
            Density01 = caseIdx == 2 ? 0.7f : 1.0f,
            MinScale = 0.5f,
            MaxScale = 0.9f,
            MaxTiltRad = 0.04f,
            AlignToNormal = 1,
        };
        AstraPcgOutputPoint[] nativeOut = new AstraPcgOutputPoint[128];
        int nativeCount = AstraPcgSystem.SubScatter(heroes[..heroCount], 0.8f, 2.2f, 3, rule, 133742UL, nativeOut);
        (int Count, List<AstraPcgOutputPoint> Points) refResult = ReferenceSubScatter(heroes[..heroCount], 0.8f, 2.2f, 3, rule, 133742UL);
        Assert(nativeCount == refResult.Count, $"SubScatter golden case {caseIdx}: native {nativeCount} != reference {refResult.Count}");
        for (int i = 0; i < nativeCount; i++)
        {
            AstraPcgOutputPoint a = nativeOut[i];
            AstraPcgOutputPoint b = refResult.Points[i];
            Assert(Math.Abs(a.Px - b.Px) < 1e-5f && Math.Abs(a.Py - b.Py) < 1e-5f && Math.Abs(a.Pz - b.Pz) < 1e-5f, $"SubScatter golden case {caseIdx} pos {i}");
            Assert(Math.Abs(a.Nx - b.Nx) < 1e-6f && Math.Abs(a.Ny - b.Ny) < 1e-6f && Math.Abs(a.Nz - b.Nz) < 1e-6f, $"SubScatter golden case {caseIdx} normal {i}");
            Assert(Math.Abs(a.YawRad - b.YawRad) < 1e-5f, $"SubScatter golden case {caseIdx} yaw {i}");
            Assert(Math.Abs(a.Scale - b.Scale) < 1e-6f && Math.Abs(a.Tint01 - b.Tint01) < 1e-6f, $"SubScatter golden case {caseIdx} scale/tint {i}");
            Assert(a.Variant == b.Variant && a.Seed == b.Seed && a.LayerId == b.LayerId, $"SubScatter golden case {caseIdx} id {i}");
        }
    }

    Console.WriteLine("AstraPcgNative: golden OK (ExecuteLayer x4 cases, SubScatter x3 cases, determinism)");
}

Console.WriteLine("PASS: AstraPcgTests (Filter, Spatial-Hash Self-Pruning, Parent-Child Sub-Scatter" +
    (AstraPcgAbi.IsAvailable ? ", Native Golden)" : ")"));

// ============================================================================
// Reference port of astra_pcg_abi.cpp (native golden, test-local only).
// ============================================================================
static ulong SplitMix64(ulong x)
{
    x += 0x9e3779b97f4a7c15UL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9UL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebUL;
    return x ^ (x >> 31);
}

static uint HashPointRef(float x, float y, float z, ulong seed)
{
    long qx = (long)Math.Round((double)x * 100.0, MidpointRounding.AwayFromZero);
    long qy = (long)Math.Round((double)y * 100.0, MidpointRounding.AwayFromZero);
    long qz = (long)Math.Round((double)z * 100.0, MidpointRounding.AwayFromZero);
    ulong h = SplitMix64(seed ^ ((ulong)qx * 73856093UL) ^ ((ulong)qy * 19349663UL) ^ ((ulong)qz * 83492791UL));
    return (uint)(h & 0xFFFFFFFFU);
}

static float U01(uint h) => (h & 0x00FFFFFFU) / (float)0x01000000U;

static float ValueNoise3DRef(float x, float y, float z, ulong seed)
{
    long ix = (long)MathF.Floor(x);
    long iy = (long)MathF.Floor(y);
    long iz = (long)MathF.Floor(z);
    float fx = x - (float)ix;
    float fy = y - (float)iy;
    float fz = z - (float)iz;
    float ux = fx * fx * (3.0f - 2.0f * fx);
    float uy = fy * fy * (3.0f - 2.0f * fy);
    float uz = fz * fz * (3.0f - 2.0f * fz);
    float Corner(long cx, long cy, long cz)
    {
        ulong h = SplitMix64(seed ^ ((ulong)cx * 374761393UL) ^ ((ulong)cy * 668265263UL) ^ ((ulong)cz * 2147483647UL));
        return (float)(h & 0x00FFFFFFU) / (float)0x01000000U;
    }
    float c000 = Corner(ix, iy, iz), c100 = Corner(ix + 1, iy, iz);
    float c010 = Corner(ix, iy + 1, iz), c110 = Corner(ix + 1, iy + 1, iz);
    float c001 = Corner(ix, iy, iz + 1), c101 = Corner(ix + 1, iy, iz + 1);
    float c011 = Corner(ix, iy + 1, iz + 1), c111 = Corner(ix + 1, iy + 1, iz + 1);
    float x00 = c000 + (c100 - c000) * ux;
    float x10 = c010 + (c110 - c010) * ux;
    float x01 = c001 + (c101 - c001) * ux;
    float x11 = c011 + (c111 - c011) * ux;
    float y0 = x00 + (x10 - x00) * uy;
    float y1 = x01 + (x11 - x01) * uy;
    return y0 + (y1 - y0) * uz;
}

const float TwoPiRef = 6.28318530717958647692f; // identical to astra_pcg_abi.cpp

static bool SamePoint(AstraPcgOutputPoint a, AstraPcgOutputPoint b)
{
    return a.Px == b.Px && a.Py == b.Py && a.Pz == b.Pz
        && a.Nx == b.Nx && a.Ny == b.Ny && a.Nz == b.Nz
        && a.YawRad == b.YawRad && a.TiltXRad == b.TiltXRad && a.TiltZRad == b.TiltZRad
        && a.Scale == b.Scale && a.Tint01 == b.Tint01
        && a.Variant == b.Variant && a.Seed == b.Seed && a.LayerId == b.LayerId;
}

static (int Count, List<AstraPcgOutputPoint> Points) ReferenceExecuteLayer(
    ReadOnlySpan<AstraPcgSurfaceSample> samples,
    in AstraPcgLayerRule rule,
    ulong planetSeed,
    ReadOnlySpan<AstraPcgOutputPoint> exclusionPoints,
    float exclusionRadiusM)
{
    var points = new List<AstraPcgOutputPoint>(64);
    ulong layerSeed = SplitMix64(planetSeed ^ ((ulong)rule.SeedSalt * 0x517cc1b727220a95UL) ^ (ulong)rule.LayerId);
    bool useExcl = exclusionPoints.Length > 0 && exclusionRadiusM > 0.01f;
    var exclGrid = new SpatialGridRef(useExcl ? exclusionRadiusM : 1.0f);
    if (useExcl)
    {
        for (int i = 0; i < exclusionPoints.Length; i++)
            exclGrid.Insert(exclusionPoints[i].Px, exclusionPoints[i].Py, exclusionPoints[i].Pz);
    }

    bool useSelfPrune = rule.SelfPruneRadiusM > 0.01f;
    var selfGrid = new SpatialGridRef(useSelfPrune ? rule.SelfPruneRadiusM : 1.0f);

    for (int i = 0; i < samples.Length && points.Count < 64; i++)
    {
        AstraPcgSurfaceSample s = samples[i];
        if (rule.MaterialMask != 0 && ((rule.MaterialMask & (1 << Math.Clamp(s.MaterialId, 0, 30))) == 0)) continue;
        if (s.AltitudeM < rule.MinAltM || s.AltitudeM > rule.MaxAltM) continue;
        float nlen = MathF.Sqrt(s.Nx * s.Nx + s.Ny * s.Ny + s.Nz * s.Nz);
        if (nlen <= 1e-5f) continue;
        if (rule.NoiseFreq > 0.0f && rule.NoiseThresh > 0.0f)
        {
            float n = ValueNoise3DRef(s.Px * rule.NoiseFreq, s.Py * rule.NoiseFreq, s.Pz * rule.NoiseFreq, layerSeed ^ 0x13579BDFUL);
            if (n < rule.NoiseThresh) continue;
        }
        uint h0 = HashPointRef(s.Px, s.Py, s.Pz, layerSeed);
        if (U01(h0) > Math.Clamp(rule.Density01, 0f, 1f)) continue;
        if (useExcl && exclGrid.HasWithin(s.Px, s.Py, s.Pz, exclusionRadiusM)) continue;
        if (useSelfPrune && selfGrid.HasWithin(s.Px, s.Py, s.Pz, rule.SelfPruneRadiusM)) continue;
        uint h1 = (uint)(SplitMix64(h0 ^ layerSeed) & 0xFFFFFFFFU);
        uint h2 = (uint)(SplitMix64(h1 ^ 0xA5A5A5A5UL) & 0xFFFFFFFFU);
        float lo = MathF.Max(0.05f, rule.MinScale);
        float hi = MathF.Max(lo, rule.MaxScale);
        points.Add(new AstraPcgOutputPoint
        {
            Px = s.Px, Py = s.Py, Pz = s.Pz,
            Nx = rule.AlignToNormal != 0 ? s.Nx / nlen : 0f,
            Ny = rule.AlignToNormal != 0 ? s.Ny / nlen : 1f,
            Nz = rule.AlignToNormal != 0 ? s.Nz / nlen : 0f,
            YawRad = U01(h0) * TwoPiRef,
            TiltXRad = (U01(h1) * 2.0f - 1.0f) * rule.MaxTiltRad,
            TiltZRad = (U01(h2) * 2.0f - 1.0f) * rule.MaxTiltRad,
            Scale = lo + U01(h1 >> 4) * (hi - lo),
            Tint01 = U01(h2 >> 3),
            Variant = h1 & 7U,
            Seed = h0,
            LayerId = rule.LayerId,
        });
        if (useSelfPrune) selfGrid.Insert(s.Px, s.Py, s.Pz);
    }
    return (points.Count, points);
}

static (int Count, List<AstraPcgOutputPoint> Points) ReferenceSubScatter(
    ReadOnlySpan<AstraPcgOutputPoint> parentPoints,
    float minRadiusM,
    float maxRadiusM,
    int childrenPerParent,
    in AstraPcgLayerRule childRule,
    ulong planetSeed)
{
    var points = new List<AstraPcgOutputPoint>(128);
    ulong subSeed = SplitMix64(planetSeed ^ ((ulong)childRule.SeedSalt * 0x9e3779b97f4a7c15UL) ^ (ulong)childRule.LayerId);
    float rMin = MathF.Max(0.05f, minRadiusM);
    float rMax = MathF.Max(rMin + 0.05f, maxRadiusM);

    for (int p = 0; p < parentPoints.Length && points.Count < 128; p++)
    {
        AstraPcgOutputPoint par = parentPoints[p];
        // Build tangent frame around parent normal (identical to C++).
        float nx = par.Nx, ny = par.Ny, nz = par.Nz;
        float nlen = MathF.Sqrt(nx * nx + ny * ny + nz * nz);
        if (nlen < 1e-5f) { nx = 0; ny = 1; nz = 0; }
        else { nx /= nlen; ny /= nlen; nz /= nlen; }
        float rx = Math.Abs(ny) > 0.9f ? 1.0f : 0.0f;
        float ry = 0.0f;
        float rz = Math.Abs(ny) > 0.9f ? 0.0f : 1.0f;
        float tx = ry * nz - rz * ny;
        float ty = rz * nx - rx * nz;
        float tz = rx * ny - ry * nx;
        float tlen = MathF.Max(1e-5f, MathF.Sqrt(tx * tx + ty * ty + tz * tz));
        tx /= tlen; ty /= tlen; tz /= tlen;
        float bx = ny * tz - nz * ty;
        float by = nz * tx - nx * tz;
        float bz = nx * ty - ny * tx;

        for (int c = 0; c < childrenPerParent && points.Count < 128; c++)
        {
            ulong h = SplitMix64(subSeed ^ ((ulong)par.Seed * 0xbf58476d1ce4e5b9UL) ^ (ulong)c);
            uint h0 = (uint)(h & 0xFFFFFFFFU);
            uint h1 = (uint)((h >> 32) & 0xFFFFFFFFU);
            if (U01(h0) > Math.Clamp(childRule.Density01, 0f, 1f)) continue;
            float ang = U01(h0 >> 2) * TwoPiRef;
            float dist = rMin + U01(h1) * (rMax - rMin);
            float ca = MathF.Cos(ang) * dist;
            float sa = MathF.Sin(ang) * dist;
            float lo = MathF.Max(0.05f, childRule.MinScale);
            float hi = MathF.Max(lo, childRule.MaxScale);
            points.Add(new AstraPcgOutputPoint
            {
                Px = par.Px + tx * ca + bx * sa,
                Py = par.Py + ty * ca + by * sa,
                Pz = par.Pz + tz * ca + bz * sa,
                Nx = nx, Ny = ny, Nz = nz,
                YawRad = U01(h1 >> 3) * TwoPiRef,
                TiltXRad = (U01(h0 >> 5) * 2.0f - 1.0f) * childRule.MaxTiltRad,
                TiltZRad = (U01(h1 >> 7) * 2.0f - 1.0f) * childRule.MaxTiltRad,
                Scale = lo + U01(h0 >> 8) * (hi - lo),
                Tint01 = U01(h1 >> 8),
                Variant = h1 & 7U,
                Seed = h0,
                LayerId = childRule.LayerId,
            });
        }
    }
    return (points.Count, points);
}

sealed class SpatialGridRef
{
    public float CellSize;
    readonly Dictionary<(long, long, long), List<int>> _cells = new();
    readonly List<float> _px = new(), _py = new(), _pz = new();

    public SpatialGridRef(float radius) { CellSize = MathF.Max(0.25f, radius); }

    public void Insert(float x, float y, float z)
    {
        int idx = _px.Count;
        _px.Add(x); _py.Add(y); _pz.Add(z);
        (long, long, long) key = ((long)MathF.Floor(x / CellSize), (long)MathF.Floor(y / CellSize), (long)MathF.Floor(z / CellSize));
        if (!_cells.TryGetValue(key, out List<int>? list)) { list = new List<int>(); _cells[key] = list; }
        list.Add(idx);
    }

    public bool HasWithin(float x, float y, float z, float radius)
    {
        float r2 = radius * radius;
        long cx = (long)MathF.Floor(x / CellSize);
        long cy = (long)MathF.Floor(y / CellSize);
        long cz = (long)MathF.Floor(z / CellSize);
        int radCells = (int)MathF.Ceiling(radius / CellSize);
        for (long dz = -radCells; dz <= radCells; dz++)
        {
            for (long dy = -radCells; dy <= radCells; dy++)
            {
                for (long dx = -radCells; dx <= radCells; dx++)
                {
                    if (!_cells.TryGetValue((cx + dx, cy + dy, cz + dz), out List<int>? list)) continue;
                    foreach (int idx in list)
                    {
                        float ddx = _px[idx] - x, ddy = _py[idx] - y, ddz = _pz[idx] - z;
                        if (ddx * ddx + ddy * ddy + ddz * ddz <= r2) return true;
                    }
                }
            }
        }
        return false;
    }
}
