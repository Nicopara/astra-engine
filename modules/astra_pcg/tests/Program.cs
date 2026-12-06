using System;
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

Console.WriteLine("PASS: AstraPcgTests (Filter, Spatial-Hash Self-Pruning, Parent-Child Sub-Scatter)");
