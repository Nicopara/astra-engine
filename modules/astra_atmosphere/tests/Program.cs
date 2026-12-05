using System;
using System.Numerics;
using Astra.Atmosphere;

static void Assert(bool cond, string msg)
{
    if (!cond) throw new InvalidOperationException("ASSERT FAILED: " + msg);
}

AstraAtmosphereSystem.ClearPlanets();

// 1. Earth sea-level ISA at +Y surface
using (var earth = AstraPlanetAtmosphere.Earth(center: Vector3.Zero, radiusM: 6_371_000f))
{
    Assert(AstraAtmosphereSystem.Sample(new Vector3(0f, 6_371_000f, 0f), out var sea), "Sample sea level");
    Assert(MathF.Abs(sea.AltitudeM) < 1f, $"Sea level alt expected ~0, got {sea.AltitudeM}");
    Assert(MathF.Abs(sea.PressurePa - 101_325f) < 50f, $"Sea level pressure expected ~101325 Pa, got {sea.PressurePa}");
    Assert(MathF.Abs(sea.DensityKgM3 - 1.225f) < 0.02f, $"Sea level density expected ~1.225, got {sea.DensityKgM3}");
    Assert(MathF.Abs(sea.TemperatureK - 288.15f) < 0.5f, $"Sea level temp expected 288.15 K, got {sea.TemperatureK}");
    Assert(MathF.Abs(sea.SpeedOfSoundMps - 340.29f) < 1.5f, $"Speed of sound expected ~340.3 m/s, got {sea.SpeedOfSoundMps}");

    // 2. 25 km Stratosphere
    Assert(AstraAtmosphereSystem.Sample(new Vector3(0f, 6_396_000f, 0f), out var strat), "Sample 25 km");
    Assert(strat.PressurePa > 2_000f && strat.PressurePa < 3_500f, $"25 km pressure expected ~2549 Pa, got {strat.PressurePa}");
    Assert(strat.OzoneDensity > 0.2f, $"25 km ozone expected > 0.2, got {strat.OzoneDensity}");

    // 3. Mach 15 Re-entry heating at 50 km
    Span<AstraAeroInput> aeroIn = stackalloc AstraAeroInput[1]
    {
        new AstraAeroInput
        {
            PosX = 0f,
            PosY = 6_421_000f,
            PosZ = 0f,
            VelX = 0f,
            VelY = -4900f,
            VelZ = 0f,
            DragCoeff = 1.1f,
            AreaM2 = 4.0f,
            NoseRadiusM = 0.5f,
        }
    };
    Span<AstraAeroOutput> aeroOut = stackalloc AstraAeroOutput[1];
    AstraAtmosphereSystem.ComputeAero(aeroIn, aeroOut);
    Assert(aeroOut[0].MachNumber > 13.0f, $"Expected hypersonic Mach > 13, got {aeroOut[0].MachNumber}");
    Assert(aeroOut[0].HeatFluxWM2 > 100_000f, $"Expected re-entry heat flux > 100 kW/m2, got {aeroOut[0].HeatFluxWM2}");
    Assert(aeroOut[0].PlasmaIntensity01 > 0.05f, $"Expected plasma intensity > 0.05, got {aeroOut[0].PlasmaIntensity01}");
}

// 4. Off-axis 3D spherical planet center (non-origin, +X equatorial probe)
AstraAtmosphereSystem.ClearPlanets();
var offCenter = new Vector3(12_000_000f, -4_000_000f, 3_000_000f);
using (var mars = AstraPlanetAtmosphere.Mars(center: offCenter, radiusM: 3_389_500f))
{
    var probe = offCenter + new Vector3(3_389_500f + 5_000f, 0f, 0f);
    Assert(AstraAtmosphereSystem.Sample(probe, out var mSample), "Sample off-axis Mars");
    Assert(MathF.Abs(mSample.AltitudeM - 5_000f) < 5f, $"Mars alt expected 5000 m, got {mSample.AltitudeM}");
    Assert(mSample.UpX > 0.999f && MathF.Abs(mSample.UpY) < 0.01f, $"Expected +X radial up normal, got ({mSample.UpX},{mSample.UpY},{mSample.UpZ})");
    Assert(mSample.PressurePa > 300f && mSample.PressurePa < 610f, $"Mars 5 km pressure expected 300..610 Pa, got {mSample.PressurePa}");
    // Equatorial jet stream wind should be tangent to +X (along -Z for Y-up rotation axis)
    Assert(MathF.Abs(mSample.WindX) < 1e-3f && MathF.Abs(mSample.WindZ) > 5f, $"Expected tangent wind on Z, got ({mSample.WindX},{mSample.WindY},{mSample.WindZ})");
}

Console.WriteLine("PASS: AstraAtmosphereTests (Earth ISA, 25km stratosphere, Mach 15 re-entry, off-axis 3D spherical Mars)");
