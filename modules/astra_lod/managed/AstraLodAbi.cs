#nullable enable
using System;
using System.Runtime.InteropServices;

namespace Astra.Lod;

[StructLayout(LayoutKind.Sequential)]
public struct AstraLodEvalInput
{
    public float PosX;
    public float PosY;
    public float PosZ;
    public float Radius;
    public int CurrentTier;
    public byte Enabled;
    private byte _pad0, _pad1, _pad2;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraLodEvalOutput
{
    public int NewTier;
    public float DistanceSq;
    public float ScreenSizePx;
    public byte Changed;
    private byte _pad0, _pad1, _pad2;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraLodEvalParams
{
    public float CamX;
    public float CamY;
    public float CamZ;
    public float ViewportHeightPx;
    public float TanHalfFov;
    public float LodBiasScale;
    public float HysteresisRatio;
    public float Tier0Px;
    public float Tier1Px;
    public float Tier2Px;
    public float Tier3Px;
    private float _pad;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraLodBudgetParams
{
    public float Dt;
    public float MeasuredMs;
    public float TargetFps;
    public float MinBias;
    public float MaxBias;
    public float ScaleDownRate;
    public float ScaleUpRate;
    public float MinRenderScale;
    public float MaxRenderScale;
    public byte EnableScaler;
    private byte _pad0, _pad1, _pad2;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraLodBudgetState
{
    public float LodBiasScale;
    public float SmoothedMs;
    public float TargetMs;
    public float DynamicRenderScale;
    public int ShadowCascadeInterval;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraImpostorPackInput
{
    public float PosX;
    public float PosY;
    public float PosZ;
    public float Yaw;
    public float DistanceSq;
    public float ClipDuration;
    public float AnimTime;
    public int RowIndex;
    public byte Eligible;
    private byte _pad0, _pad1, _pad2;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct AstraImpostorPackParams
{
    public float CamX;
    public float CamY;
    public float CamZ;
    public float PitchThreshold;
    public float PivotOffsetY;
    public float NearDistance;
    public float FarDistance;
    public float FadeWidth;
    public int Angles;
    public int Elevations;
    public byte CrowdMode;
    private byte _pad0, _pad1, _pad2;
    public fixed float ToLocalM44[16];
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraGroundSnapInput
{
    public float PosX;
    public float PosY;
    public float PosZ;
    public float HeightOffset;
    public float SmoothSpeed;
    public float Dt;
    public byte Enabled;
    private byte _pad0, _pad1, _pad2;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraGroundSnapOutput
{
    public float OutY;
    public float GroundY;
    public float NormalX;
    public float NormalY;
    public float NormalZ;
    public float SlopeDegrees;
    public byte Hit;
    private byte _pad0, _pad1, _pad2;
}

internal static unsafe class AstraLodAbi
{
    internal static readonly delegate* unmanaged[Cdecl]<int> AbiVersionFn;
    internal static readonly delegate* unmanaged[Cdecl]<AstraLodEvalInput*, AstraLodEvalOutput*, int, AstraLodEvalParams*, int> EvaluateBatchFn;
    internal static readonly delegate* unmanaged[Cdecl]<AstraLodBudgetState*, AstraLodBudgetParams*, void> BudgetStepFn;
    internal static readonly delegate* unmanaged[Cdecl]<AstraImpostorPackInput*, int, AstraImpostorPackParams*, float*, int, int> PackImpostorsFn;
    internal static readonly delegate* unmanaged[Cdecl]<float, long> TerrainCreateCacheFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, void> TerrainDestroyCacheFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, int, int, int, float*, void> TerrainSetTileFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, int, int, void> TerrainRemoveTileFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, void> TerrainClearCacheFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, float, float, float*, float*, float*, float*, int> TerrainSampleFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, AstraGroundSnapInput*, AstraGroundSnapOutput*, int, int> GroundSnapBatchFn;
    internal static readonly delegate* unmanaged[Cdecl]<float, long> FoliageCreateGridFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, void> FoliageDestroyGridFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, void> FoliageClearGridFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, float, float, float, float, void> FoliageInsertFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, float, float, float, float> FoliageSampleConcealmentFn;

    // Parallel entry points, added after ABI version 1 shipped. Null when the host does not export them.
    internal static delegate* unmanaged[Cdecl]<AstraLodEvalInput*, AstraLodEvalOutput*, int, AstraLodEvalParams*, int> EvaluateBatchParallelFn = null!;
    internal static delegate* unmanaged[Cdecl]<AstraImpostorPackInput*, int, AstraImpostorPackParams*, float*, int, int> PackImpostorsParallelFn = null!;

    public static bool IsAvailable { get; }
    /// <summary>True when the host exports the parallel impostor and LOD functions. Older hosts do not.</summary>
    public static bool IsParallelAvailable { get; private set; }

    static AstraLodAbi()
    {
        nint lib = 0;
        string? overrideDll = Environment.GetEnvironmentVariable("ASTRA_LOD_NATIVE_DLL");
        if (!string.IsNullOrWhiteSpace(overrideDll) && NativeLibrary.TryLoad(overrideDll, out nint customLib))
        {
            lib = customLib;
        }
        else
        {
            lib = NativeLibrary.GetMainProgramHandle();
        }

        if (lib == 0 || !NativeLibrary.TryGetExport(lib, "astra_lod_abi_version", out nint verAddr))
        {
            return;
        }
        var verFn = (delegate* unmanaged[Cdecl]<int>)verAddr;
        if (verFn() != 1)
        {
            return;
        }

        if (!NativeLibrary.TryGetExport(lib, "astra_lod_evaluate_batch", out nint evalFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_lod_budget_step", out nint budFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_lod_pack_impostors", out nint packFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_lod_terrain_create_cache", out nint tCreate) ||
            !NativeLibrary.TryGetExport(lib, "astra_lod_terrain_destroy_cache", out nint tDestroy) ||
            !NativeLibrary.TryGetExport(lib, "astra_lod_terrain_set_tile", out nint tSet) ||
            !NativeLibrary.TryGetExport(lib, "astra_lod_terrain_remove_tile", out nint tRem) ||
            !NativeLibrary.TryGetExport(lib, "astra_lod_terrain_clear_cache", out nint tClr) ||
            !NativeLibrary.TryGetExport(lib, "astra_lod_terrain_sample", out nint tSamp) ||
            !NativeLibrary.TryGetExport(lib, "astra_lod_ground_snap_batch", out nint gSnap) ||
            !NativeLibrary.TryGetExport(lib, "astra_lod_foliage_create_grid", out nint fCreate) ||
            !NativeLibrary.TryGetExport(lib, "astra_lod_foliage_destroy_grid", out nint fDestroy) ||
            !NativeLibrary.TryGetExport(lib, "astra_lod_foliage_clear_grid", out nint fClr) ||
            !NativeLibrary.TryGetExport(lib, "astra_lod_foliage_insert", out nint fIns) ||
            !NativeLibrary.TryGetExport(lib, "astra_lod_foliage_sample_concealment", out nint fSamp))
        {
            return;
        }

        AbiVersionFn = verFn;
        EvaluateBatchFn = (delegate* unmanaged[Cdecl]<AstraLodEvalInput*, AstraLodEvalOutput*, int, AstraLodEvalParams*, int>)evalFn;
        BudgetStepFn = (delegate* unmanaged[Cdecl]<AstraLodBudgetState*, AstraLodBudgetParams*, void>)budFn;
        PackImpostorsFn = (delegate* unmanaged[Cdecl]<AstraImpostorPackInput*, int, AstraImpostorPackParams*, float*, int, int>)packFn;
        TerrainCreateCacheFn = (delegate* unmanaged[Cdecl]<float, long>)tCreate;
        TerrainDestroyCacheFn = (delegate* unmanaged[Cdecl]<long, void>)tDestroy;
        TerrainSetTileFn = (delegate* unmanaged[Cdecl]<long, int, int, int, float*, void>)tSet;
        TerrainRemoveTileFn = (delegate* unmanaged[Cdecl]<long, int, int, void>)tRem;
        TerrainClearCacheFn = (delegate* unmanaged[Cdecl]<long, void>)tClr;
        TerrainSampleFn = (delegate* unmanaged[Cdecl]<long, float, float, float*, float*, float*, float*, int>)tSamp;
        GroundSnapBatchFn = (delegate* unmanaged[Cdecl]<long, AstraGroundSnapInput*, AstraGroundSnapOutput*, int, int>)gSnap;
        FoliageCreateGridFn = (delegate* unmanaged[Cdecl]<float, long>)fCreate;
        FoliageDestroyGridFn = (delegate* unmanaged[Cdecl]<long, void>)fDestroy;
        FoliageClearGridFn = (delegate* unmanaged[Cdecl]<long, void>)fClr;
        FoliageInsertFn = (delegate* unmanaged[Cdecl]<long, float, float, float, float, void>)fIns;
        FoliageSampleConcealmentFn = (delegate* unmanaged[Cdecl]<long, float, float, float, float>)fSamp;

        // Optional: only a host built with the parallel entry points has these exports.
        if (NativeLibrary.TryGetExport(lib, "astra_lod_evaluate_batch_parallel", out nint evalParallel)
            && NativeLibrary.TryGetExport(lib, "astra_lod_pack_impostors_parallel", out nint packParallel))
        {
            EvaluateBatchParallelFn = (delegate* unmanaged[Cdecl]<AstraLodEvalInput*, AstraLodEvalOutput*, int, AstraLodEvalParams*, int>)evalParallel;
            PackImpostorsParallelFn = (delegate* unmanaged[Cdecl]<AstraImpostorPackInput*, int, AstraImpostorPackParams*, float*, int, int>)packParallel;
            IsParallelAvailable = true;
        }

        IsAvailable = true;
    }
}
