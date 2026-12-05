#nullable enable
using System;
using System.Collections.Generic;
using System.Numerics;

namespace Astra.Atmosphere;

/// <summary>
/// Unity-style planet atmosphere configuration and native registry handle.
/// Mirrors <see cref="AstraPlanetAtmoDesc"/> with preset factories (Earth, Mars, Titan, Moon).
/// </summary>
public sealed class AstraPlanetAtmosphere : IDisposable
{
    private AstraPlanetAtmoDesc _desc;
    private long _planetId;
    private bool _disposed;

    public long PlanetId => _planetId;
    public AstraPlanetAtmoDesc Desc => _desc;

    public Vector3 Center
    {
        get => new(_desc.CenterX, _desc.CenterY, _desc.CenterZ);
        set { _desc.CenterX = value.X; _desc.CenterY = value.Y; _desc.CenterZ = value.Z; SyncNative(); }
    }

    public float RadiusM
    {
        get => _desc.RadiusM;
        set { _desc.RadiusM = MathF.Max(100.0f, value); SyncNative(); }
    }

    public float AtmoThicknessM
    {
        get => _desc.AtmoThicknessM;
        set { _desc.AtmoThicknessM = MathF.Max(0.0f, value); SyncNative(); }
    }

    public AstraPlanetAtmoPreset Preset => (AstraPlanetAtmoPreset)_desc.Preset;

    private AstraPlanetAtmosphere(AstraPlanetAtmoDesc desc)
    {
        _desc = desc;
        _planetId = AstraAtmosphereSystem.RegisterPlanet(ref _desc);
    }

    public static AstraPlanetAtmosphere Earth(Vector3 center = default, float radiusM = 6_371_000f)
        => FromPreset(AstraPlanetAtmoPreset.Earth, center, radiusM);

    public static AstraPlanetAtmosphere Mars(Vector3 center = default, float radiusM = 3_389_500f)
        => FromPreset(AstraPlanetAtmoPreset.Mars, center, radiusM);

    public static AstraPlanetAtmosphere Titan(Vector3 center = default, float radiusM = 2_574_730f)
        => FromPreset(AstraPlanetAtmoPreset.Titan, center, radiusM);

    public static AstraPlanetAtmosphere Moon(Vector3 center = default, float radiusM = 1_737_400f)
        => FromPreset(AstraPlanetAtmoPreset.Moon, center, radiusM);

    public static AstraPlanetAtmosphere FromPreset(AstraPlanetAtmoPreset preset, Vector3 center = default, float? overrideRadiusM = null)
    {
        AstraPlanetAtmoDesc desc = AstraAtmosphereSystem.GetPresetDesc(preset);
        desc.CenterX = center.X;
        desc.CenterY = center.Y;
        desc.CenterZ = center.Z;
        if (overrideRadiusM.HasValue && overrideRadiusM.Value > 0f)
        {
            desc.RadiusM = overrideRadiusM.Value;
        }
        return new AstraPlanetAtmosphere(desc);
    }

    public static AstraPlanetAtmosphere Custom(AstraPlanetAtmoDesc desc)
        => new(desc);

    public void UpdateDesc(AstraPlanetAtmoDesc desc)
    {
        _desc = desc;
        SyncNative();
    }

    private void SyncNative()
    {
        if (_disposed) return;
        AstraAtmosphereSystem.UpdatePlanet(_planetId, ref _desc);
    }

    public void Dispose()
    {
        if (_disposed) return;
        _disposed = true;
        AstraAtmosphereSystem.UnregisterPlanet(_planetId);
        _planetId = 0;
    }
}

public static unsafe class AstraAtmosphereSystem
{
    private const float UniversalGasConstant = 8.3144626f;
    private static readonly object LockObj = new();
    private static readonly Dictionary<long, AstraPlanetAtmoDesc> ManagedPlanets = new();
    private static long _nextManagedId = 1;

    public static bool IsNativeAvailable => AstraAtmosphereAbi.IsAvailable;

    public static AstraPlanetAtmoDesc GetPresetDesc(AstraPlanetAtmoPreset preset)
    {
        if (AstraAtmosphereAbi.IsAvailable)
        {
            AstraPlanetAtmoDesc d = default;
            AstraAtmosphereAbi.DescPresetFn((int)preset, &d);
            return d;
        }

        return preset switch
        {
            AstraPlanetAtmoPreset.Mars => new AstraPlanetAtmoDesc
            {
                RadiusM = 3_389_500f,
                AtmoThicknessM = 120_000f,
                SurfacePressurePa = 610f,
                SurfaceTempK = 210f,
                SurfaceGravityMps2 = 3.72076f,
                MolarMassKgMol = 0.04334f,
                AdiabaticGamma = 1.29f,
                RayleighScale = 0.25f,
                MieHaze = 2.4f,
                OzoneStrength = 0.0f,
                RotAxisY = 1.0f,
                EquatorialWindMps = 25.0f,
                Preset = (int)AstraPlanetAtmoPreset.Mars,
            },
            AstraPlanetAtmoPreset.Titan => new AstraPlanetAtmoDesc
            {
                RadiusM = 2_574_730f,
                AtmoThicknessM = 450_000f,
                SurfacePressurePa = 146_700f,
                SurfaceTempK = 93.7f,
                SurfaceGravityMps2 = 1.352f,
                MolarMassKgMol = 0.0286f,
                AdiabaticGamma = 1.38f,
                RayleighScale = 1.6f,
                MieHaze = 4.5f,
                OzoneStrength = 0.1f,
                RotAxisY = 1.0f,
                EquatorialWindMps = 80.0f,
                Preset = (int)AstraPlanetAtmoPreset.Titan,
            },
            AstraPlanetAtmoPreset.Moon => new AstraPlanetAtmoDesc
            {
                RadiusM = 1_737_400f,
                AtmoThicknessM = 0f,
                SurfacePressurePa = 0f,
                SurfaceTempK = 250f,
                SurfaceGravityMps2 = 1.622f,
                MolarMassKgMol = 0.0289644f,
                AdiabaticGamma = 1.4f,
                RayleighScale = 0f,
                MieHaze = 0f,
                OzoneStrength = 0f,
                RotAxisY = 1.0f,
                EquatorialWindMps = 0f,
                Preset = (int)AstraPlanetAtmoPreset.Moon,
            },
            _ => new AstraPlanetAtmoDesc
            {
                RadiusM = 6_371_000f,
                AtmoThicknessM = 100_000f,
                SurfacePressurePa = 101_325f,
                SurfaceTempK = 288.15f,
                SurfaceGravityMps2 = 9.80665f,
                MolarMassKgMol = 0.0289644f,
                AdiabaticGamma = 1.4f,
                RayleighScale = 1.0f,
                MieHaze = 1.0f,
                OzoneStrength = 1.0f,
                RotAxisY = 1.0f,
                EquatorialWindMps = 45.0f,
                Preset = (int)AstraPlanetAtmoPreset.Earth,
            },
        };
    }

    internal static long RegisterPlanet(ref AstraPlanetAtmoDesc desc)
    {
        lock (LockObj)
        {
            long id;
            if (AstraAtmosphereAbi.IsAvailable)
            {
                fixed (AstraPlanetAtmoDesc* p = &desc)
                {
                    id = AstraAtmosphereAbi.CreatePlanetFn(p);
                }
            }
            else
            {
                id = _nextManagedId++;
            }
            ManagedPlanets[id] = desc;
            return id;
        }
    }

    internal static void UpdatePlanet(long id, ref AstraPlanetAtmoDesc desc)
    {
        if (id <= 0) return;
        lock (LockObj)
        {
            if (AstraAtmosphereAbi.IsAvailable)
            {
                fixed (AstraPlanetAtmoDesc* p = &desc)
                {
                    AstraAtmosphereAbi.UpdatePlanetFn(id, p);
                }
            }
            ManagedPlanets[id] = desc;
        }
    }

    internal static void UnregisterPlanet(long id)
    {
        if (id <= 0) return;
        lock (LockObj)
        {
            if (AstraAtmosphereAbi.IsAvailable)
            {
                AstraAtmosphereAbi.DestroyPlanetFn(id);
            }
            ManagedPlanets.Remove(id);
        }
    }

    public static void ClearPlanets()
    {
        lock (LockObj)
        {
            if (AstraAtmosphereAbi.IsAvailable)
            {
                AstraAtmosphereAbi.ClearPlanetsFn();
            }
            ManagedPlanets.Clear();
        }
    }

    public static int PlanetCount
    {
        get { lock (LockObj) { return ManagedPlanets.Count; } }
    }

    public static bool TryGetFirstPlanet(out long id, out AstraPlanetAtmoDesc desc)
    {
        lock (LockObj)
        {
            foreach (var kv in ManagedPlanets)
            {
                id = kv.Key;
                desc = kv.Value;
                return true;
            }
        }
        id = 0;
        desc = default;
        return false;
    }

    public static bool Sample(Vector3 worldPos, out AstraAtmoSample sample)
    {
        if (AstraAtmosphereAbi.IsAvailable)
        {
            AstraAtmoSample s = default;
            int ok = AstraAtmosphereAbi.SamplePointFn(worldPos.X, worldPos.Y, worldPos.Z, &s);
            sample = s;
            return ok != 0;
        }

        return SampleManaged(worldPos, out sample);
    }

    public static void ComputeAero(ReadOnlySpan<AstraAeroInput> inputs, Span<AstraAeroOutput> outputs)
    {
        int count = Math.Min(inputs.Length, outputs.Length);
        if (count <= 0) return;

        if (AstraAtmosphereAbi.IsAvailable)
        {
            fixed (AstraAeroInput* pIn = inputs)
            fixed (AstraAeroOutput* pOut = outputs)
            {
                AstraAtmosphereAbi.ComputeAeroBatchFn(pIn, pOut, count);
            }
            return;
        }

        for (int i = 0; i < count; i++)
        {
            ref readonly var inp = ref inputs[i];
            var pos = new Vector3(inp.PosX, inp.PosY, inp.PosZ);
            if (!SampleManaged(pos, out AstraAtmoSample s) || s.DensityKgM3 <= 1e-7f)
            {
                outputs[i] = new AstraAeroOutput { AltitudeM = s.AltitudeM };
                continue;
            }

            var relVel = new Vector3(inp.VelX - s.WindX, inp.VelY - s.WindY, inp.VelZ - s.WindZ);
            float speed = relVel.Length();
            float q = 0.5f * s.DensityKgM3 * speed * speed;
            float dragMag = q * MathF.Max(0f, inp.DragCoeff) * MathF.Max(0f, inp.AreaM2);
            Vector3 drag = speed > 1e-4f ? (-relVel / speed) * dragMag : Vector3.Zero;

            float mach = s.SpeedOfSoundMps > 1f ? speed / s.SpeedOfSoundMps : 0f;
            float noseR = MathF.Max(0.05f, inp.NoseRadiusM);
            // Sutton-Graves convective heating: q_dot = k * sqrt(rho / R_n) * V^3
            float heatFlux = 1.7415e-4f * MathF.Sqrt(s.DensityKgM3 / noseR) * speed * speed * speed;
            float plasma = Math.Clamp((heatFlux - 50_000f) / 1_500_000f, 0f, 1f);

            outputs[i] = new AstraAeroOutput
            {
                DragX = drag.X,
                DragY = drag.Y,
                DragZ = drag.Z,
                MachNumber = mach,
                DynamicPressurePa = q,
                HeatFluxWM2 = heatFlux,
                PlasmaIntensity01 = plasma,
                AltitudeM = s.AltitudeM,
            };
        }
    }

    private static bool SampleManaged(Vector3 worldPos, out AstraAtmoSample sample)
    {
        long bestId = 0;
        AstraPlanetAtmoDesc bestDesc = default;
        float bestAlt = float.MaxValue;
        Vector3 bestUp = Vector3.UnitY;

        lock (LockObj)
        {
            if (ManagedPlanets.Count == 0)
            {
                sample = default;
                return false;
            }

            foreach (var kv in ManagedPlanets)
            {
                var d = kv.Value;
                var delta = worldPos - new Vector3(d.CenterX, d.CenterY, d.CenterZ);
                float dist = delta.Length();
                float alt = dist - d.RadiusM;
                if (alt < bestAlt)
                {
                    bestAlt = alt;
                    bestId = kv.Key;
                    bestDesc = d;
                    bestUp = dist > 1e-3f ? delta / dist : Vector3.UnitY;
                }
            }
        }

        if (bestDesc.AtmoThicknessM <= 0f || bestDesc.SurfacePressurePa <= 0f || bestAlt > bestDesc.AtmoThicknessM)
        {
            sample = new AstraAtmoSample
            {
                PlanetId = bestId,
                AltitudeM = bestAlt,
                UpX = bestUp.X,
                UpY = bestUp.Y,
                UpZ = bestUp.Z,
            };
            return true;
        }

        float clampedAlt = MathF.Max(0f, bestAlt);
        ComputeIsa(in bestDesc, clampedAlt, out float tempK, out float pressPa);

        float specR = UniversalGasConstant / MathF.Max(1e-4f, bestDesc.MolarMassKgMol);
        float density = pressPa / MathF.Max(1f, specR * tempK);
        float soundSpeed = MathF.Sqrt(MathF.Max(1.0f, bestDesc.AdiabaticGamma) * specR * tempK);

        // Tangent Coriolis jet-stream wind along cross(rotAxis, up)
        var rotAxis = new Vector3(bestDesc.RotAxisX, bestDesc.RotAxisY, bestDesc.RotAxisZ);
        if (rotAxis.LengthSquared() < 1e-6f) rotAxis = Vector3.UnitY;
        else rotAxis = Vector3.Normalize(rotAxis);

        var east = Vector3.Cross(rotAxis, bestUp);
        float eastLen = east.Length();
        Vector3 wind = Vector3.Zero;
        if (eastLen > 1e-4f)
        {
            east /= eastLen;
            float jetBell = MathF.Exp(-MathF.Pow((clampedAlt - 11_000f) / 8_000f, 2f));
            float latFactor = eastLen;
            float windMag = bestDesc.EquatorialWindMps * (0.25f + 0.75f * jetBell) * latFactor;
            wind = east * windMag;
        }

        float rayleigh = MathF.Exp(-clampedAlt / 8_000f) * bestDesc.RayleighScale;
        float mie = MathF.Exp(-clampedAlt / 1_200f) * bestDesc.MieHaze;
        float ozone = MathF.Max(0f, 1f - MathF.Abs(clampedAlt - 25_000f) / 15_000f) * bestDesc.OzoneStrength;

        sample = new AstraAtmoSample
        {
            PlanetId = bestId,
            AltitudeM = bestAlt,
            UpX = bestUp.X,
            UpY = bestUp.Y,
            UpZ = bestUp.Z,
            PressurePa = pressPa,
            DensityKgM3 = density,
            TemperatureK = tempK,
            SpeedOfSoundMps = soundSpeed,
            WindX = wind.X,
            WindY = wind.Y,
            WindZ = wind.Z,
            RayleighDensity = rayleigh,
            MieDensity = mie,
            OzoneDensity = ozone,
        };
        return true;
    }

    private static void ComputeIsa(in AstraPlanetAtmoDesc d, float altM, out float tempK, out float pressPa)
    {
        float specR = UniversalGasConstant / MathF.Max(1e-4f, d.MolarMassKgMol);
        if ((AstraPlanetAtmoPreset)d.Preset != AstraPlanetAtmoPreset.Earth)
        {
            float scaleH = (specR * d.SurfaceTempK) / MathF.Max(0.1f, d.SurfaceGravityMps2);
            tempK = MathF.Max(40f, d.SurfaceTempK - 0.002f * MathF.Min(altM, 40_000f));
            pressPa = d.SurfacePressurePa * MathF.Exp(-altM / MathF.Max(100f, scaleH));
            return;
        }

        // Earth US Standard Atmosphere 1976 (Troposphere, Tropopause, Stratosphere)
        float g = d.SurfaceGravityMps2;
        float t0 = d.SurfaceTempK;
        float p0 = d.SurfacePressurePa;
        if (altM <= 11_000f)
        {
            const float lapse = -0.0065f;
            tempK = t0 + lapse * altM;
            pressPa = p0 * MathF.Pow(tempK / t0, -g / (specR * lapse));
        }
        else if (altM <= 20_000f)
        {
            float t11 = t0 - 0.0065f * 11_000f;
            float p11 = p0 * MathF.Pow(t11 / t0, -g / (specR * -0.0065f));
            tempK = t11;
            pressPa = p11 * MathF.Exp(-g * (altM - 11_000f) / (specR * t11));
        }
        else
        {
            float t11 = t0 - 0.0065f * 11_000f;
            float p11 = p0 * MathF.Pow(t11 / t0, -g / (specR * -0.0065f));
            float p20 = p11 * MathF.Exp(-g * (20_000f - 11_000f) / (specR * t11));
            const float lapse2 = 0.001f;
            tempK = MathF.Min(270.65f, t11 + lapse2 * (altM - 20_000f));
            pressPa = p20 * MathF.Pow(t11 / tempK, g / (specR * lapse2));
        }
    }
}
