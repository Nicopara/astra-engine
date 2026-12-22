using System;
using System.Runtime.InteropServices;

namespace Astra.HordeNav;

[StructLayout(LayoutKind.Sequential)]
internal struct AstraHordeFlowInfoNative
{
    public int Width;
    public int Height;
    public float CellSize;
    public float OriginX;
    public float OriginZ;
    public int ChannelCount;
    public int ImpassableCount;
    public int Reserved;
}

[StructLayout(LayoutKind.Sequential)]
internal struct AstraHordeChannelInfoNative
{
    public int ChannelIndex;
    public int HasGoal;
    public int Dirty;
    public int ReachableCellCount;
    public float GoalX;
    public float GoalY;
    public float GoalZ;
    public float Reserved;
    public double LastBuildMs;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraHordeAgentStepIn
{
    public int EntityId;
    public int FlowChannel;
    public float Dt;
    public float PosX;
    public float PosZ;
    public float Yaw;
    public float VelX;
    public float VelZ;
    public float MaxSpeed;
    public float Acceleration;
    public float TurnSpeedRad;
    public float ArrivalStopRadius;
    public float FlowWeight;
    public float SeparationRadius;
    public float SeparationWeight;
    public float AlignmentWeight;
    public float GlobalSepMult;
    public float GlobalAlignMult;
    public int MaxNeighbors;
    public byte AllowSpatialQuery;
    public byte IntegrateTransform;
    public byte Reserved0;
    public byte Reserved1;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraHordeAgentStepOut
{
    public float NewPosX;
    public float NewPosZ;
    public float NewYaw;
    public float NewVelX;
    public float NewVelZ;
    public float LocalAccelX;
    public float LocalAccelZ;
    public float AngularVelY;
    public float LastGoalDistance;
    public int NeighborCount;
    public byte ArrivedAtGoal;
    public byte Valid;
    public byte Reserved0;
    public byte Reserved1;
    public float Reserved2;
}

internal static unsafe class AstraHordeNavNativeAbi
{
    internal static readonly delegate* unmanaged[Cdecl]<uint> AbiVersionFn;
    internal static readonly delegate* unmanaged[Cdecl]<int, int, float, int, float, float, void*> FlowCreateFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, void> FlowDestroyFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, float, float, int, void> FlowRecenterFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, void> FlowClearObstaclesFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, int, int, byte, void> FlowSetCellCostFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, int, int, byte> FlowGetCellCostFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, float, float, float, byte, int> FlowStampCircleFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, float, float, float, float, byte, int> FlowStampBoxFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, float*, float*, float*, int, float, int, int> FlowStampHeightsFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, int, float, float, float, int, void> FlowSetGoalFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, int, float*, int, int> FlowRebuildChannelFn;
    // Optional (null on engines without it): advances a rebuild by a cell budget, see astra_horde_nav_abi.h.
    internal static readonly delegate* unmanaged[Cdecl]<void*, int, float*, int, int, int> FlowRebuildChannelSlicedFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, int, float, float, float*, float*, int*, void> FlowSampleDirFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, int, float, float, int> FlowSampleIntegFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, float, float, float, float, int> FlowCanTraverseFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, AstraHordeFlowInfoNative*, int> FlowGetInfoFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, int, AstraHordeChannelInfoNative*, int> FlowGetChannelInfoFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, int*, byte*> FlowCostPtrFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, int, int*, int*> FlowIntegPtrFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, int, int*, float*> FlowVecPtrFn;

    internal static readonly delegate* unmanaged[Cdecl]<float, int, void*> SpatialCreateFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, void> SpatialDestroyFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, float, int, void> SpatialConfigureFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, void> SpatialClearFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, int, float, float, float, float, float, int, int> SpatialInsertFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, int> SpatialGetCountFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, int, float, float, float, int, float*, float*, float*, float*, int*, void> SpatialQueryFn;

    internal static readonly delegate* unmanaged[Cdecl]<void*, void*, AstraHordeAgentStepIn*, AstraHordeAgentStepOut*, int> EvalSteerFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, void*, AstraHordeAgentStepIn*, AstraHordeAgentStepOut*, int, int> EvalSteerBatchFn;

    public static uint Version { get; }
    public static bool IsAvailable => Version == 1 && FlowCreateFn != null && SpatialCreateFn != null && EvalSteerFn != null;

    static AstraHordeNavNativeAbi()
    {
        if (Environment.GetEnvironmentVariable("ASTRA_DISABLE_HORDE_NATIVE") == "1"
            || sizeof(AstraHordeFlowInfoNative) != 32
            || sizeof(AstraHordeChannelInfoNative) != 40
            || sizeof(AstraHordeAgentStepIn) != 80
            || sizeof(AstraHordeAgentStepOut) != 48)
        {
            return;
        }

        nint lib = 0;
        string overrideDll = Environment.GetEnvironmentVariable("ASTRA_HORDE_NATIVE_DLL");
        if (!string.IsNullOrWhiteSpace(overrideDll) && NativeLibrary.TryLoad(overrideDll, out nint customLib))
        {
            lib = customLib;
        }
        else
        {
            lib = NativeLibrary.GetMainProgramHandle();
        }

        if (lib == 0 || !NativeLibrary.TryGetExport(lib, "astra_horde_abi_version", out nint verAddr))
            return;

        var verFn = (delegate* unmanaged[Cdecl]<uint>)verAddr;
        uint ver = verFn();
        if (ver != 1)
            return;

        if (!NativeLibrary.TryGetExport(lib, "astra_horde_flow_create", out nint fCreate) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_flow_destroy", out nint fDestroy) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_flow_recenter", out nint fRecenter) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_flow_clear_obstacles", out nint fClear) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_flow_set_cell_cost", out nint fSetCost) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_flow_get_cell_cost", out nint fGetCost) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_flow_stamp_circle", out nint fStampCircle) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_flow_stamp_box", out nint fStampBox) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_flow_stamp_height_samples", out nint fStampHeights) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_flow_set_goal", out nint fSetGoal) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_flow_rebuild_channel", out nint fRebuild) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_flow_sample_direction", out nint fSampleDir) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_flow_sample_integration", out nint fSampleInteg) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_flow_can_traverse", out nint fCanTrav) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_flow_get_info", out nint fGetInfo) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_flow_get_channel_info", out nint fGetChInfo) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_flow_cost_ptr", out nint fCostPtr) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_flow_integration_ptr", out nint fIntegPtr) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_flow_vectors_ptr", out nint fVecPtr) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_spatial_create", out nint sCreate) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_spatial_destroy", out nint sDestroy) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_spatial_configure", out nint sConfig) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_spatial_clear", out nint sClear) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_spatial_insert", out nint sInsert) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_spatial_get_count", out nint sCount) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_spatial_query_separation", out nint sQuery) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_eval_agent_steer", out nint eSteer) ||
            !NativeLibrary.TryGetExport(lib, "astra_horde_eval_agents_batch", out nint eBatch))
        {
            return;
        }

        FlowCreateFn = (delegate* unmanaged[Cdecl]<int, int, float, int, float, float, void*>)fCreate;
        FlowDestroyFn = (delegate* unmanaged[Cdecl]<void*, void>)fDestroy;
        FlowRecenterFn = (delegate* unmanaged[Cdecl]<void*, float, float, int, void>)fRecenter;
        FlowClearObstaclesFn = (delegate* unmanaged[Cdecl]<void*, void>)fClear;
        FlowSetCellCostFn = (delegate* unmanaged[Cdecl]<void*, int, int, byte, void>)fSetCost;
        FlowGetCellCostFn = (delegate* unmanaged[Cdecl]<void*, int, int, byte>)fGetCost;
        FlowStampCircleFn = (delegate* unmanaged[Cdecl]<void*, float, float, float, byte, int>)fStampCircle;
        FlowStampBoxFn = (delegate* unmanaged[Cdecl]<void*, float, float, float, float, byte, int>)fStampBox;
        FlowStampHeightsFn = (delegate* unmanaged[Cdecl]<void*, float*, float*, float*, int, float, int, int>)fStampHeights;
        FlowSetGoalFn = (delegate* unmanaged[Cdecl]<void*, int, float, float, float, int, void>)fSetGoal;
        FlowRebuildChannelFn = (delegate* unmanaged[Cdecl]<void*, int, float*, int, int>)fRebuild;
        if (NativeLibrary.TryGetExport(lib, "astra_horde_flow_rebuild_channel_sliced", out nint fRebuildSliced))
            FlowRebuildChannelSlicedFn = (delegate* unmanaged[Cdecl]<void*, int, float*, int, int, int>)fRebuildSliced;
        FlowSampleDirFn = (delegate* unmanaged[Cdecl]<void*, int, float, float, float*, float*, int*, void>)fSampleDir;
        FlowSampleIntegFn = (delegate* unmanaged[Cdecl]<void*, int, float, float, int>)fSampleInteg;
        FlowCanTraverseFn = (delegate* unmanaged[Cdecl]<void*, float, float, float, float, int>)fCanTrav;
        FlowGetInfoFn = (delegate* unmanaged[Cdecl]<void*, AstraHordeFlowInfoNative*, int>)fGetInfo;
        FlowGetChannelInfoFn = (delegate* unmanaged[Cdecl]<void*, int, AstraHordeChannelInfoNative*, int>)fGetChInfo;
        FlowCostPtrFn = (delegate* unmanaged[Cdecl]<void*, int*, byte*>)fCostPtr;
        FlowIntegPtrFn = (delegate* unmanaged[Cdecl]<void*, int, int*, int*>)fIntegPtr;
        FlowVecPtrFn = (delegate* unmanaged[Cdecl]<void*, int, int*, float*>)fVecPtr;

        SpatialCreateFn = (delegate* unmanaged[Cdecl]<float, int, void*>)sCreate;
        SpatialDestroyFn = (delegate* unmanaged[Cdecl]<void*, void>)sDestroy;
        SpatialConfigureFn = (delegate* unmanaged[Cdecl]<void*, float, int, void>)sConfig;
        SpatialClearFn = (delegate* unmanaged[Cdecl]<void*, void>)sClear;
        SpatialInsertFn = (delegate* unmanaged[Cdecl]<void*, int, float, float, float, float, float, int, int>)sInsert;
        SpatialGetCountFn = (delegate* unmanaged[Cdecl]<void*, int>)sCount;
        SpatialQueryFn = (delegate* unmanaged[Cdecl]<void*, int, float, float, float, int, float*, float*, float*, float*, int*, void>)sQuery;

        EvalSteerFn = (delegate* unmanaged[Cdecl]<void*, void*, AstraHordeAgentStepIn*, AstraHordeAgentStepOut*, int>)eSteer;
        EvalSteerBatchFn = (delegate* unmanaged[Cdecl]<void*, void*, AstraHordeAgentStepIn*, AstraHordeAgentStepOut*, int, int>)eBatch;

        AbiVersionFn = verFn;
        Version = ver;
    }
}
