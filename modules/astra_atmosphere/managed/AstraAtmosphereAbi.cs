#nullable enable
using System;
using System.Runtime.InteropServices;

namespace Astra.Atmosphere;

public enum AstraPlanetAtmoPreset
{
    Earth = 0,
    Mars = 1,
    Titan = 2,
    Moon = 3,
    Custom = 4,
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraPlanetAtmoDesc
{
    public float CenterX;
    public float CenterY;
    public float CenterZ;
    public float RadiusM;
    public float AtmoThicknessM;
    public float SurfacePressurePa;
    public float SurfaceTempK;
    public float SurfaceGravityMps2;
    public float MolarMassKgMol;
    public float AdiabaticGamma;
    public float RayleighScale;
    public float MieHaze;
    public float OzoneStrength;
    public float RotAxisX;
    public float RotAxisY;
    public float RotAxisZ;
    public float EquatorialWindMps;
    public int Preset;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraAtmoSample
{
    public long PlanetId;
    public float AltitudeM;
    public float UpX;
    public float UpY;
    public float UpZ;
    public float PressurePa;
    public float DensityKgM3;
    public float TemperatureK;
    public float SpeedOfSoundMps;
    public float WindX;
    public float WindY;
    public float WindZ;
    public float RayleighDensity;
    public float MieDensity;
    public float OzoneDensity;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraAeroInput
{
    public float PosX;
    public float PosY;
    public float PosZ;
    public float VelX;
    public float VelY;
    public float VelZ;
    public float DragCoeff;
    public float AreaM2;
    public float NoseRadiusM;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraAeroOutput
{
    public float DragX;
    public float DragY;
    public float DragZ;
    public float MachNumber;
    public float DynamicPressurePa;
    public float HeatFluxWM2;
    public float PlasmaIntensity01;
    public float AltitudeM;
}

public static unsafe class AstraAtmosphereAbi
{
    public static bool IsAvailable { get; }

    public static readonly delegate* unmanaged[Cdecl]<int> AbiVersionFn;
    public static readonly delegate* unmanaged[Cdecl]<int, AstraPlanetAtmoDesc*, void> DescPresetFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraPlanetAtmoDesc*, long> CreatePlanetFn;
    public static readonly delegate* unmanaged[Cdecl]<long, AstraPlanetAtmoDesc*, void> UpdatePlanetFn;
    public static readonly delegate* unmanaged[Cdecl]<long, void> DestroyPlanetFn;
    public static readonly delegate* unmanaged[Cdecl]<void> ClearPlanetsFn;
    public static readonly delegate* unmanaged[Cdecl]<float, float, float, AstraAtmoSample*, int> SamplePointFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraAeroInput*, AstraAeroOutput*, int, void> ComputeAeroBatchFn;

    static AstraAtmosphereAbi()
    {
        nint lib = 0;
        string? overrideDll = Environment.GetEnvironmentVariable("ASTRA_ATMO_NATIVE_DLL");
        if (!string.IsNullOrWhiteSpace(overrideDll) && NativeLibrary.TryLoad(overrideDll, out nint customLib))
        {
            lib = customLib;
        }
        else
        {
            lib = NativeLibrary.GetMainProgramHandle();
        }

        if (lib == 0 || !NativeLibrary.TryGetExport(lib, "astra_atmo_abi_version", out nint verAddr))
        {
            return;
        }

        var verFn = (delegate* unmanaged[Cdecl]<int>)verAddr;
        if (verFn() != 1)
        {
            return;
        }

        if (!NativeLibrary.TryGetExport(lib, "astra_atmo_desc_preset", out nint presetFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_atmo_create_planet", out nint createFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_atmo_update_planet", out nint updateFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_atmo_destroy_planet", out nint destroyFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_atmo_clear_planets", out nint clearFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_atmo_sample_point", out nint sampleFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_atmo_compute_aero_batch", out nint aeroFn))
        {
            return;
        }

        AbiVersionFn = verFn;
        DescPresetFn = (delegate* unmanaged[Cdecl]<int, AstraPlanetAtmoDesc*, void>)presetFn;
        CreatePlanetFn = (delegate* unmanaged[Cdecl]<AstraPlanetAtmoDesc*, long>)createFn;
        UpdatePlanetFn = (delegate* unmanaged[Cdecl]<long, AstraPlanetAtmoDesc*, void>)updateFn;
        DestroyPlanetFn = (delegate* unmanaged[Cdecl]<long, void>)destroyFn;
        ClearPlanetsFn = (delegate* unmanaged[Cdecl]<void>)clearFn;
        SamplePointFn = (delegate* unmanaged[Cdecl]<float, float, float, AstraAtmoSample*, int>)sampleFn;
        ComputeAeroBatchFn = (delegate* unmanaged[Cdecl]<AstraAeroInput*, AstraAeroOutput*, int, void>)aeroFn;
        IsAvailable = true;
    }
}
