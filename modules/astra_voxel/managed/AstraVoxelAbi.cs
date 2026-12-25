#nullable enable
using System;
using System.Runtime.InteropServices;

namespace Astra.Voxel;

public enum AstraVoxelMesherMode
{
    SurfaceNets = 0,
    DualContouringQef = 1,
}

public enum AstraVoxelEditKind
{
    CarveSphere = 0,
    AddSphere = 1,
    RestoreSphere = 2,
}

public enum AstraVoxelBrushProfile
{
    Smooth = 0,
    VoronoiFracture = 1,
    CraterEjectaRim = 2,
    GeologicalFull = 3,
}

public enum AstraVoxelBodyShape
{
    Sphere = 0,
    Capsule = 1,      // ParamA = half_length_m, ParamB = tube_radius_m
    Disk = 2,         // ParamA = disk_radius_m, ParamB = half_thickness_m
    Torus = 3,        // ParamA = major_radius_m, ParamB = minor_radius_m
    HollowShell = 4,  // ParamA = outer_radius_m, ParamB = shell_thickness_m
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraVoxelBodyShapeDesc
{
    public int Shape;
    public int Reserved;
    public float ParamA;
    public float ParamB;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraVoxelPlanetDesc
{
    public double CenterX;
    public double CenterY;
    public double CenterZ;
    public double RadiusM;
    public float TerrainAmplitudeM;
    public float MacroFrequency;
    public float CaveStrength;
    public float BaseVoxelSizeM;
    public int ChunkSpan;
    public uint Seed;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraVoxelPlanetExDesc
{
    public AstraVoxelPlanetDesc Base;
    public ulong UniverseSeed;
    public uint GalaxyId;
    public int SysX;
    public int SysY;
    public int SysZ;
    public uint PlanetIndex;
    public uint BiomeSeed;
    public uint CaveSeed;
    public float OverhangStrength;
    public float SeaLevelOffsetM;
    public int Archetype;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraVoxelEditOp
{
    public double CenterX;
    public double CenterY;
    public double CenterZ;
    public float RadiusM;
    public float SmoothnessM;
    public int Kind;
    public int BrushProfile;
    public int MaterialId;
    public uint Seed;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraVoxelChunkKey
{
    public int Lod;
    public long Cx;
    public long Cy;
    public long Cz;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraVoxelCapsuleEditOp
{
    public double X1, Y1, Z1;
    public double X2, Y2, Z2;
    public float RadiusM;
    public float SmoothnessM;
    public int BrushProfile;
    public int MaterialId;
    public uint Seed;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraVoxelBoxEditOp
{
    public double CenterX, CenterY, CenterZ;
    public double HalfX, HalfY, HalfZ;
    public float YawRad;
    public float SmoothnessM;
    public int Kind;
    public int BrushProfile;
    public int MaterialId;
    public uint Seed;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraVoxelHeightfieldChunkDesc
{
    public long PlanetId;
    public int Lod;
    public long Cx;
    public long Cz;
    public float VoxelSizeM;
    public uint Seed;
    public int PaddedSide;
    public IntPtr Heights;
    public IntPtr MaterialIds;
    public IntPtr PackedRgb8;
    public int ExtractColliderFaces;
    public int ExtractHeightmap;
}

/// <summary>
/// Procedural terrain columns (astra_voxel_generate_terrain_columns). Sample (i, j) sits at
/// x = OriginX + ((FirstX + i) + Offset) * Step, z likewise, and is written at index j * CountX + i.
/// </summary>
[StructLayout(LayoutKind.Sequential)]
public struct AstraVoxelTerrainColumnsDesc
{
    public int Seed;
    public int Archetype;
    public float MountainAmplitude;
    public float MacroFrequency;
    public float TerrainSeaLevel;
    public float SamplerSeaLevel;
    public float PrimaryR, PrimaryG, PrimaryB;
    public float SecondaryR, SecondaryG, SecondaryB;
    public float DeepR, DeepG, DeepB;
    public float WaterR, WaterG, WaterB;
    public double OriginX;
    public double OriginZ;
    public double Step;
    public double Offset;
    public int FirstX;
    public int FirstZ;
    public int CountX;
    public int CountZ;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraVoxelVertex
{
    public float Px, Py, Pz;
    public float Nx, Ny, Nz;
    public float R, G, B, A;
    public float U, V;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraVoxelGrassInstance
{
    public float Px, Py, Pz;
    public float Nx, Ny, Nz;
    public float Scale;
    public float Tint;
    public uint Seed;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraVoxelWaterCell
{
    public float SurfaceOffsetM;
    public float DepthM;
    public float FlowSpeed;
    public uint Flags;
}

public static unsafe class AstraVoxelAbi
{
    public static bool IsAvailable { get; }
    public static bool HasBiomeDna { get; }
    public static bool HasWaterChunks { get; }
    public static bool HasHeightfieldMesher { get; }

    public static readonly delegate* unmanaged[Cdecl]<int> AbiVersionFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraVoxelPlanetDesc*, long> CreatePlanetFn;
    public static readonly delegate* unmanaged[Cdecl]<long, AstraVoxelPlanetDesc*, void> UpdatePlanetFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraVoxelPlanetExDesc*, long> CreatePlanetExFn;
    public static readonly delegate* unmanaged[Cdecl]<long, AstraVoxelPlanetExDesc*, void> UpdatePlanetExFn;
    public static readonly delegate* unmanaged[Cdecl]<long, double, double, double, float*, float*, float*, int> SampleBiomeFn;
    public static readonly delegate* unmanaged[Cdecl]<long, int, long, long, long, float, AstraVoxelGrassInstance*, int, int> ScatterChunkGrassFn;
    public static readonly delegate* unmanaged[Cdecl]<long, void> DestroyPlanetFn;
    public static readonly delegate* unmanaged[Cdecl]<void> ClearPlanetsFn;
    public static readonly delegate* unmanaged[Cdecl]<long, double, double, double, int*, float> EvaluateSdfFn;
    public static readonly delegate* unmanaged[Cdecl]<long, AstraVoxelEditOp*, AstraVoxelChunkKey*, int, int> ApplyEditFn;
    public static readonly delegate* unmanaged[Cdecl]<long, int, long, long, long, int, AstraVoxelVertex*, int, int*, int, int*, int*, int> MeshChunkFn;
    public static readonly delegate* unmanaged[Cdecl]<long, byte*, int> SaveRegionFn;
    public static readonly delegate* unmanaged[Cdecl]<long, byte*, int> LoadRegionFn;
    public static readonly delegate* unmanaged[Cdecl]<long, int> GetEditCountFn;
    public static readonly delegate* unmanaged[Cdecl]<long, long, long, long, AstraVoxelWaterCell*, int, int> SetWaterChunkFn;
    public static readonly delegate* unmanaged[Cdecl]<long, long, long, long, AstraVoxelWaterCell*, int, int> GetWaterChunkFn;
    public static readonly delegate* unmanaged[Cdecl]<long, int> GetWaterChunkCountFn;
    public static readonly delegate* unmanaged[Cdecl]<long, int, long, long, long, AstraVoxelVertex*, int, int*, int, int*, int*, int> MeshWaterChunkFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraVoxelHeightfieldChunkDesc*, AstraVoxelVertex*, int, int*, int*, int, int*, float*, int, int*, float*, int, int> MeshHeightfieldChunkFn;
    public static readonly delegate* unmanaged[Cdecl]<long, AstraVoxelCapsuleEditOp*, AstraVoxelChunkKey*, int, int> ApplyCapsuleEditFn;
    public static readonly delegate* unmanaged[Cdecl]<long, AstraVoxelBoxEditOp*, AstraVoxelChunkKey*, int, int> ApplyBoxEditFn;
    public static bool HasBoxEdit { get; private set; }
    public static readonly delegate* unmanaged[Cdecl]<long, double, double, double, float, float, float, int, int, int, float*, int, float*, int> SampleSdfGridFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraVoxelTerrainColumnsDesc*, float*, byte*, uint*, int, int> GenerateTerrainColumnsFn;
    public static bool HasTerrainColumns { get; private set; }
    public static readonly delegate* unmanaged[Cdecl]<long, AstraVoxelBodyShapeDesc*, int> SetPlanetShapeFn;
    public static bool HasBodyShape { get; private set; }

    static AstraVoxelAbi()
    {
        nint lib = 0;
        string? overrideDll = Environment.GetEnvironmentVariable("ASTRA_VOXEL_NATIVE_DLL");
        if (!string.IsNullOrWhiteSpace(overrideDll) && NativeLibrary.TryLoad(overrideDll, out nint customLib))
        {
            lib = customLib;
        }
        else
        {
            lib = NativeLibrary.GetMainProgramHandle();
        }

        if (lib == 0 || !NativeLibrary.TryGetExport(lib, "astra_voxel_abi_version", out nint verAddr))
            return;

        var verFn = (delegate* unmanaged[Cdecl]<int>)verAddr;
        if (verFn() < 1) return;

        if (!NativeLibrary.TryGetExport(lib, "astra_voxel_create_planet", out nint createFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_voxel_update_planet", out nint updateFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_voxel_destroy_planet", out nint destroyFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_voxel_clear_planets", out nint clearFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_voxel_evaluate_sdf", out nint evalFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_voxel_apply_edit", out nint applyFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_voxel_mesh_chunk", out nint meshFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_voxel_save_region", out nint saveFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_voxel_load_region", out nint loadFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_voxel_get_edit_count", out nint countFn))
        {
            return;
        }

        AbiVersionFn = verFn;
        CreatePlanetFn = (delegate* unmanaged[Cdecl]<AstraVoxelPlanetDesc*, long>)createFn;
        UpdatePlanetFn = (delegate* unmanaged[Cdecl]<long, AstraVoxelPlanetDesc*, void>)updateFn;
        DestroyPlanetFn = (delegate* unmanaged[Cdecl]<long, void>)destroyFn;
        ClearPlanetsFn = (delegate* unmanaged[Cdecl]<void>)clearFn;
        EvaluateSdfFn = (delegate* unmanaged[Cdecl]<long, double, double, double, int*, float>)evalFn;
        ApplyEditFn = (delegate* unmanaged[Cdecl]<long, AstraVoxelEditOp*, AstraVoxelChunkKey*, int, int>)applyFn;
        MeshChunkFn = (delegate* unmanaged[Cdecl]<long, int, long, long, long, int, AstraVoxelVertex*, int, int*, int, int*, int*, int>)meshFn;
        SaveRegionFn = (delegate* unmanaged[Cdecl]<long, byte*, int>)saveFn;
        LoadRegionFn = (delegate* unmanaged[Cdecl]<long, byte*, int>)loadFn;
        GetEditCountFn = (delegate* unmanaged[Cdecl]<long, int>)countFn;
        IsAvailable = true;

        if (NativeLibrary.TryGetExport(lib, "astra_voxel_create_planet_ex", out nint createExFn) &&
            NativeLibrary.TryGetExport(lib, "astra_voxel_update_planet_ex", out nint updateExFn) &&
            NativeLibrary.TryGetExport(lib, "astra_voxel_sample_biome", out nint biomeFn))
        {
            CreatePlanetExFn = (delegate* unmanaged[Cdecl]<AstraVoxelPlanetExDesc*, long>)createExFn;
            UpdatePlanetExFn = (delegate* unmanaged[Cdecl]<long, AstraVoxelPlanetExDesc*, void>)updateExFn;
            SampleBiomeFn = (delegate* unmanaged[Cdecl]<long, double, double, double, float*, float*, float*, int>)biomeFn;
            HasBiomeDna = true;
        }
        if (NativeLibrary.TryGetExport(lib, "astra_voxel_scatter_chunk_grass", out nint grassFn))
        {
            ScatterChunkGrassFn = (delegate* unmanaged[Cdecl]<long, int, long, long, long, float, AstraVoxelGrassInstance*, int, int>)grassFn;
        }
        if (NativeLibrary.TryGetExport(lib, "astra_voxel_set_water_chunk", out nint setWFn) &&
            NativeLibrary.TryGetExport(lib, "astra_voxel_get_water_chunk", out nint getWFn) &&
            NativeLibrary.TryGetExport(lib, "astra_voxel_get_water_chunk_count", out nint cntWFn) &&
            NativeLibrary.TryGetExport(lib, "astra_voxel_mesh_water_chunk", out nint meshWFn))
        {
            SetWaterChunkFn = (delegate* unmanaged[Cdecl]<long, long, long, long, AstraVoxelWaterCell*, int, int>)setWFn;
            GetWaterChunkFn = (delegate* unmanaged[Cdecl]<long, long, long, long, AstraVoxelWaterCell*, int, int>)getWFn;
            GetWaterChunkCountFn = (delegate* unmanaged[Cdecl]<long, int>)cntWFn;
            MeshWaterChunkFn = (delegate* unmanaged[Cdecl]<long, int, long, long, long, AstraVoxelVertex*, int, int*, int, int*, int*, int>)meshWFn;
            HasWaterChunks = true;
        }
        if (NativeLibrary.TryGetExport(lib, "astra_voxel_mesh_heightfield_chunk", out nint meshHeightfieldFn) &&
            NativeLibrary.TryGetExport(lib, "astra_voxel_apply_capsule_edit", out nint applyCapsuleFn) &&
            NativeLibrary.TryGetExport(lib, "astra_voxel_sample_sdf_grid", out nint sampleGridFn))
        {
            MeshHeightfieldChunkFn = (delegate* unmanaged[Cdecl]<AstraVoxelHeightfieldChunkDesc*, AstraVoxelVertex*, int, int*, int*, int, int*, float*, int, int*, float*, int, int>)meshHeightfieldFn;
            ApplyCapsuleEditFn = (delegate* unmanaged[Cdecl]<long, AstraVoxelCapsuleEditOp*, AstraVoxelChunkKey*, int, int>)applyCapsuleFn;
            SampleSdfGridFn = (delegate* unmanaged[Cdecl]<long, double, double, double, float, float, float, int, int, int, float*, int, float*, int>)sampleGridFn;
            HasHeightfieldMesher = true;
        }

        if (NativeLibrary.TryGetExport(lib, "astra_voxel_apply_box_edit", out nint applyBoxFn))
        {
            ApplyBoxEditFn = (delegate* unmanaged[Cdecl]<long, AstraVoxelBoxEditOp*, AstraVoxelChunkKey*, int, int>)applyBoxFn;
            HasBoxEdit = true;
        }

        if (NativeLibrary.TryGetExport(lib, "astra_voxel_generate_terrain_columns", out nint terrainColumnsFn))
        {
            GenerateTerrainColumnsFn = (delegate* unmanaged[Cdecl]<AstraVoxelTerrainColumnsDesc*, float*, byte*, uint*, int, int>)terrainColumnsFn;
            HasTerrainColumns = true;
        }

        if (NativeLibrary.TryGetExport(lib, "astra_voxel_set_planet_shape", out nint setShapeFn))
        {
            SetPlanetShapeFn = (delegate* unmanaged[Cdecl]<long, AstraVoxelBodyShapeDesc*, int>)setShapeFn;
            HasBodyShape = true;
        }
    }
}
