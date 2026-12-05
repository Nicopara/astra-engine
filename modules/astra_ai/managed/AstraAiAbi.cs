#nullable enable
using System;
using System.Runtime.InteropServices;

namespace Astra.Ai;

[Flags]
public enum AstraAiSenseMask : uint
{
    None = 0,
    Visual = 1 << 0,
    Auditory = 1 << 1,
    Thermal = 1 << 2,
    Seismic = 1 << 3,
    Olfactory = 1 << 4,
    Pheromone = 1 << 5,
    Elemental = 1 << 6,
}

public enum AstraAiUtilityCurve
{
    Linear = 0,
    Quadratic = 1,
    Logistic = 2,
    Inverse = 3,
}

public enum AstraAiCollectiveArchetype
{
    TacticalSquad = 0,
    PackOrHerd = 1,
    HiveSuperorganism = 2,
}

public enum AstraAiLodTier
{
    Full60Hz = 0,
    Mid15Hz = 1,
    Far2Hz = 2,
    Virtualized = 3,
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraAiUtilityInput
{
    public float Value01;
    public float Weight;
    public float Slope;
    public float Offset;
    public int CurveType;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraAiStimulus
{
    public long SourceId;
    public uint SenseMask;
    public float X, Y, Z;
    public float Intensity;
    public float RadiusM;
    public float Concealment01;
    public int IsHazard;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraAiSensorProfile
{
    public float X, Y, Z;
    public float FwdX, FwdY, FwdZ;
    public uint SenseMask;
    public float RangeM;
    public float FovCos;
    public float Sensitivity;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraAiPerceptResult
{
    public long BestSourceId;
    public uint DetectedMask;
    public float Awareness01;
    public float HazardIntensity;
    public float TargetX, TargetY, TargetZ;
    public float HazardX, HazardY, HazardZ;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraAiEqsQuery
{
    public float OriginX, OriginY, OriginZ;
    public float ThreatX, ThreatY, ThreatZ;
    public float HazardX, HazardY, HazardZ;
    public float MinRadiusM;
    public float MaxRadiusM;
    public float PreferredDistM;
    public float FlankWeight;
    public float CoverAwayWeight;
    public float HazardAvoidWeight;
    public int Is3dSpherical;
    public int RingSamples;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraAiEqsCandidate
{
    public float X, Y, Z;
    public float Score;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraAiCollectiveState
{
    public long CollectiveId;
    public int Archetype;
    public int MemberCount;
    public int ActiveAttackTokens;
    public int MaxAttackTokens;
    public float AlertLevel01;
    public float FearContagion01;
    public float SharedTargetX, SharedTargetY, SharedTargetZ;
    public float TotalBiomass;
    public int SubEntityCount;
}

public static unsafe class AstraAiAbi
{
    public static bool IsAvailable { get; }

    public static readonly delegate* unmanaged[Cdecl]<int> AbiVersionFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraAiUtilityInput*, int, float> EvaluateUtilityFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraAiSensorProfile*, AstraAiStimulus*, int, AstraAiPerceptResult*, void> EvaluatePerceptionFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraAiEqsQuery*, AstraAiEqsCandidate*, int, int> QueryEqsFn;
    public static readonly delegate* unmanaged[Cdecl]<float, float, float, float, int> ComputeLodTierFn;
    public static readonly delegate* unmanaged[Cdecl]<int, int, float, long> CreateCollectiveFn;
    public static readonly delegate* unmanaged[Cdecl]<long, void> DestroyCollectiveFn;
    public static readonly delegate* unmanaged[Cdecl]<void> ClearCollectivesFn;
    public static readonly delegate* unmanaged[Cdecl]<long, int> TryAcquireTokenFn;
    public static readonly delegate* unmanaged[Cdecl]<long, void> ReleaseTokenFn;
    public static readonly delegate* unmanaged[Cdecl]<long, float, float, float, float, float, void> ReportStimulusFn;
    public static readonly delegate* unmanaged[Cdecl]<long, float, int, int> TrySplitFn;
    public static readonly delegate* unmanaged[Cdecl]<long, float, int> MergeFn;
    public static readonly delegate* unmanaged[Cdecl]<long, AstraAiCollectiveState*, int> GetStateFn;

    static AstraAiAbi()
    {
        nint lib = 0;
        string? overrideDll = Environment.GetEnvironmentVariable("ASTRA_AI_NATIVE_DLL");
        if (!string.IsNullOrWhiteSpace(overrideDll) && NativeLibrary.TryLoad(overrideDll, out nint customLib))
            lib = customLib;
        else
            lib = NativeLibrary.GetMainProgramHandle();

        if (lib == 0 || !NativeLibrary.TryGetExport(lib, "astra_ai_abi_version", out nint verAddr))
            return;

        var verFn = (delegate* unmanaged[Cdecl]<int>)verAddr;
        if (verFn() != 1) return;

        if (!NativeLibrary.TryGetExport(lib, "astra_ai_evaluate_utility", out nint utilFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_ai_evaluate_perception", out nint percFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_ai_query_eqs", out nint eqsFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_ai_compute_lod_tier", out nint lodFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_ai_create_collective", out nint cCreateFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_ai_destroy_collective", out nint cDestroyFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_ai_clear_collectives", out nint cClearFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_ai_collective_try_acquire_token", out nint tokAcqFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_ai_collective_release_token", out nint tokRelFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_ai_collective_report_stimulus", out nint repFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_ai_collective_try_split", out nint splitFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_ai_collective_merge", out nint mergeFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_ai_collective_get_state", out nint stateFn))
        {
            return;
        }

        AbiVersionFn = verFn;
        EvaluateUtilityFn = (delegate* unmanaged[Cdecl]<AstraAiUtilityInput*, int, float>)utilFn;
        EvaluatePerceptionFn = (delegate* unmanaged[Cdecl]<AstraAiSensorProfile*, AstraAiStimulus*, int, AstraAiPerceptResult*, void>)percFn;
        QueryEqsFn = (delegate* unmanaged[Cdecl]<AstraAiEqsQuery*, AstraAiEqsCandidate*, int, int>)eqsFn;
        ComputeLodTierFn = (delegate* unmanaged[Cdecl]<float, float, float, float, int>)lodFn;
        CreateCollectiveFn = (delegate* unmanaged[Cdecl]<int, int, float, long>)cCreateFn;
        DestroyCollectiveFn = (delegate* unmanaged[Cdecl]<long, void>)cDestroyFn;
        ClearCollectivesFn = (delegate* unmanaged[Cdecl]<void>)cClearFn;
        TryAcquireTokenFn = (delegate* unmanaged[Cdecl]<long, int>)tokAcqFn;
        ReleaseTokenFn = (delegate* unmanaged[Cdecl]<long, void>)tokRelFn;
        ReportStimulusFn = (delegate* unmanaged[Cdecl]<long, float, float, float, float, float, void>)repFn;
        TrySplitFn = (delegate* unmanaged[Cdecl]<long, float, int, int>)splitFn;
        MergeFn = (delegate* unmanaged[Cdecl]<long, float, int>)mergeFn;
        GetStateFn = (delegate* unmanaged[Cdecl]<long, AstraAiCollectiveState*, int>)stateFn;
        IsAvailable = true;
    }
}
