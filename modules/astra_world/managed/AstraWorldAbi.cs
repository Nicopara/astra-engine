#nullable enable
using System;
using System.Runtime.InteropServices;

namespace Astra.World;

[StructLayout(LayoutKind.Sequential)]
public struct AstraWorldSectorCoord
{
    public long Sx;
    public long Sy;
    public long Sz;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraWorldRebaseResult
{
    public int Rebased;
    public AstraWorldSectorCoord NewOrigin;
    public float ShiftX;
    public float ShiftY;
    public float ShiftZ;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraWorldPcgPoint
{
    public double AbsX;
    public double AbsY;
    public double AbsZ;
    public float YawRad;
    public float Scale;
    public uint Variant;
    public uint Seed;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraWorldPlanetAddress
{
    public ulong UniverseSeed;
    public uint GalaxyId;
    public int SysX;
    public int SysY;
    public int SysZ;
    public uint PlanetIndex;
}

public enum AstraWorldScaleBand : int
{
    Auto = 0,
    MicroPlanetoid = 1,
    Satellite = 2,
    Planet = 3,
    GasGiant = 4,
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraWorldPlanetGenProfile
{
    public double MinRadiusM;
    public double MaxRadiusM;
    public float AmplitudeRatio;
    public float GravityOverrideMps2;
    public int ArchetypeOverride;
    public int ScaleBand;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraWorldPlanetDna
{
    public ulong PlanetSeed;
    public uint TerrainSeed;
    public uint BiomeSeed;
    public uint CaveSeed;
    public uint ScatterSeed;
    public uint PoiSeed;
    public int Archetype;
    public double RadiusM;
    public float TerrainAmplitudeM;
    public float MacroFrequency;
    public float CaveStrength;
    public float OverhangStrength;
    public float SeaLevelOffsetM;
    public float GravityMps2;
    public float AtmosphereDensity;
    public float HazardIntensity;
    public float SkyR, SkyG, SkyB;
    public float FogR, FogG, FogB;
    public float WaterR, WaterG, WaterB;
    public float PrimaryR, PrimaryG, PrimaryB;
    public float SecondaryR, SecondaryG, SecondaryB;
    public float DeepR, DeepG, DeepB;
}

public enum AstraWorldGalaxyMorphology : int
{
    BarredSpiral = 0,
    Spiral = 1,
    Elliptical = 2,
    DwarfCluster = 3,
    Ring = 4,
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraWorldGalaxyProfile
{
    public ulong UniverseSeed;
    public uint GalaxyId;
    public int Morphology;
    public float RadiusLy;
    public float DiskThicknessLy;
    public float BulgeRadiusLy;
    public int ArmCount;
    public float ArmTwist;
    public float BarLengthLy;
    public float CellSizeLy;
    public float StarDensityScale;

    public static AstraWorldGalaxyProfile MilkyWayDefault(ulong universeSeed = 0x9e3779b97f4a7c15UL, uint galaxyId = 0) => new()
    {
        UniverseSeed = universeSeed,
        GalaxyId = galaxyId,
        Morphology = (int)AstraWorldGalaxyMorphology.BarredSpiral,
        RadiusLy = 52850.0f,
        DiskThicknessLy = 1500.0f,
        BulgeRadiusLy = 8000.0f,
        ArmCount = 4,
        ArmTwist = 4.2f,
        BarLengthLy = 13000.0f,
        CellSizeLy = 16.0f,
        StarDensityScale = 1.0f,
    };
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraWorldStarSummary
{
    public AstraWorldPlanetAddress Address;
    public double X_Ly;
    public double Y_Ly;
    public double Z_Ly;
    public float Luminosity;
    public float TemperatureK;
    public float R;
    public float G;
    public float B;
    public int StarClass;
    public int PlanetCount;
    public uint Flags;
}

public static unsafe class AstraWorldAbi
{
    public static bool IsAvailable { get; }
    public static bool HasSeedHierarchy { get; }
    public static bool HasPlanetGenProfile { get; }
    public static bool HasGalaxyCatalog { get; }

    public static readonly delegate* unmanaged[Cdecl]<int> AbiVersionFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraWorldSectorCoord, float, float, float, double, int, AstraWorldRebaseResult> CheckRebaseFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraWorldSectorCoord, double, double, double, double, float*, float*, float*, void> AbsToLocalFn;
    public static readonly delegate* unmanaged[Cdecl]<long, long, double, int, float, uint, AstraWorldPcgPoint*, int, int> ScatterSectorFn;
    public static readonly delegate* unmanaged[Cdecl]<long, long, double, float, float, int, uint, AstraWorldPcgPoint*, int, int> GenerateUndergroundFn;
    public static readonly delegate* unmanaged[Cdecl]<byte*, ulong> ParseSeedFn;
    public static readonly delegate* unmanaged[Cdecl]<ulong, ulong, ulong, ulong, ulong> DeriveSeedFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraWorldPlanetAddress*, ulong> PlanetAddressHashFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraWorldPlanetAddress*, byte*, int, int> FormatPortalCodeFn;
    public static readonly delegate* unmanaged[Cdecl]<byte*, ulong, AstraWorldPlanetAddress*, int> ParsePortalCodeFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraWorldPlanetAddress*, AstraWorldPlanetDna> GeneratePlanetDnaFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraWorldPlanetAddress*, AstraWorldPlanetGenProfile*, AstraWorldPlanetDna> GeneratePlanetDnaExFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraWorldGalaxyProfile*, double, double, double, float> SampleGalaxyDensityFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraWorldGalaxyProfile*, int, int, int, int> EstimateCellStarCountFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraWorldGalaxyProfile*, int, int, int, AstraWorldStarSummary*, int, int> GenerateCellStarsFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraWorldGalaxyProfile*, double, double, double, double, double, int, int, float*, int, int> SampleGalaxyDensityGridFn;

    static AstraWorldAbi()
    {
        nint lib = 0;
        string? overrideDll = Environment.GetEnvironmentVariable("ASTRA_WORLD_NATIVE_DLL");
        if (!string.IsNullOrWhiteSpace(overrideDll) && NativeLibrary.TryLoad(overrideDll, out nint customLib))
            lib = customLib;
        else
            lib = NativeLibrary.GetMainProgramHandle();

        if (lib == 0 || !NativeLibrary.TryGetExport(lib, "astra_world_abi_version", out nint verAddr))
            return;

        var verFn = (delegate* unmanaged[Cdecl]<int>)verAddr;
        if (verFn() < 1) return;

        if (!NativeLibrary.TryGetExport(lib, "astra_world_check_rebase", out nint rebFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_world_abs_to_local", out nint absFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_world_scatter_sector", out nint scatFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_world_generate_underground_points", out nint ugFn))
        {
            return;
        }

        AbiVersionFn = verFn;
        CheckRebaseFn = (delegate* unmanaged[Cdecl]<AstraWorldSectorCoord, float, float, float, double, int, AstraWorldRebaseResult>)rebFn;
        AbsToLocalFn = (delegate* unmanaged[Cdecl]<AstraWorldSectorCoord, double, double, double, double, float*, float*, float*, void>)absFn;
        ScatterSectorFn = (delegate* unmanaged[Cdecl]<long, long, double, int, float, uint, AstraWorldPcgPoint*, int, int>)scatFn;
        GenerateUndergroundFn = (delegate* unmanaged[Cdecl]<long, long, double, float, float, int, uint, AstraWorldPcgPoint*, int, int>)ugFn;
        IsAvailable = true;

        if (NativeLibrary.TryGetExport(lib, "astra_world_parse_seed", out nint parseFn) &&
            NativeLibrary.TryGetExport(lib, "astra_world_derive_seed", out nint deriveFn) &&
            NativeLibrary.TryGetExport(lib, "astra_world_planet_address_hash", out nint hashFn) &&
            NativeLibrary.TryGetExport(lib, "astra_world_format_portal_code", out nint fmtFn) &&
            NativeLibrary.TryGetExport(lib, "astra_world_parse_portal_code", out nint parsePortalFn) &&
            NativeLibrary.TryGetExport(lib, "astra_world_generate_planet_dna", out nint dnaFn))
        {
            ParseSeedFn = (delegate* unmanaged[Cdecl]<byte*, ulong>)parseFn;
            DeriveSeedFn = (delegate* unmanaged[Cdecl]<ulong, ulong, ulong, ulong, ulong>)deriveFn;
            PlanetAddressHashFn = (delegate* unmanaged[Cdecl]<AstraWorldPlanetAddress*, ulong>)hashFn;
            FormatPortalCodeFn = (delegate* unmanaged[Cdecl]<AstraWorldPlanetAddress*, byte*, int, int>)fmtFn;
            ParsePortalCodeFn = (delegate* unmanaged[Cdecl]<byte*, ulong, AstraWorldPlanetAddress*, int>)parsePortalFn;
            GeneratePlanetDnaFn = (delegate* unmanaged[Cdecl]<AstraWorldPlanetAddress*, AstraWorldPlanetDna>)dnaFn;
            HasSeedHierarchy = true;

            if (NativeLibrary.TryGetExport(lib, "astra_world_generate_planet_dna_ex", out nint dnaExFn))
            {
                GeneratePlanetDnaExFn = (delegate* unmanaged[Cdecl]<AstraWorldPlanetAddress*, AstraWorldPlanetGenProfile*, AstraWorldPlanetDna>)dnaExFn;
                HasPlanetGenProfile = true;
            }

            if (NativeLibrary.TryGetExport(lib, "astra_world_sample_galaxy_density", out nint galDensFn) &&
                NativeLibrary.TryGetExport(lib, "astra_world_estimate_cell_star_count", out nint galCountFn) &&
                NativeLibrary.TryGetExport(lib, "astra_world_generate_cell_stars", out nint galStarsFn) &&
                NativeLibrary.TryGetExport(lib, "astra_world_sample_galaxy_density_grid", out nint galGridFn))
            {
                SampleGalaxyDensityFn = (delegate* unmanaged[Cdecl]<AstraWorldGalaxyProfile*, double, double, double, float>)galDensFn;
                EstimateCellStarCountFn = (delegate* unmanaged[Cdecl]<AstraWorldGalaxyProfile*, int, int, int, int>)galCountFn;
                GenerateCellStarsFn = (delegate* unmanaged[Cdecl]<AstraWorldGalaxyProfile*, int, int, int, AstraWorldStarSummary*, int, int>)galStarsFn;
                SampleGalaxyDensityGridFn = (delegate* unmanaged[Cdecl]<AstraWorldGalaxyProfile*, double, double, double, double, double, int, int, float*, int, int>)galGridFn;
                HasGalaxyCatalog = true;
            }
        }
    }
}
