using System;
using System.Numerics;

namespace Astra.HordeNav;

/// <summary>
/// Unity-style C# facade over the C++ <c>astra_horde_nav</c> engine module
/// (multi-channel Dijkstra flow fields, lock-free 2D spatial hashing, and fused crowd steering).
/// </summary>
public static unsafe class AstraHordeNav
{
    public static uint NativeAbiVersion => AstraHordeNavNativeAbi.Version;
    public static bool IsNativeAvailable => AstraHordeNavNativeAbi.IsAvailable;
    public static string AbiMode => IsNativeAvailable ? "native_v1" : "managed_fallback";

    public static AstraFlowField CreateFlowField(
        int width = 128,
        int height = 128,
        float cellSizeMeters = 2.0f,
        int channelCount = 1,
        Vector2 centerWorldXZ = default)
        => new(width, height, cellSizeMeters, channelCount, centerWorldXZ);

    public static AstraSpatialHash CreateSpatialHash(
        float cellSizeMeters = 2.5f,
        int initialCapacity = 4096)
        => new(cellSizeMeters, initialCapacity);

    public static bool EvaluateAgentSteer(
        AstraFlowField flowField,
        AstraSpatialHash spatialHash,
        in AstraHordeAgentStepIn input,
        out AstraHordeAgentStepOut output)
    {
        if (flowField == null)
        {
            output = default;
            return false;
        }

        if (flowField.IsNativeBacked)
        {
            void* flowPtr = flowField.NativeHandle;
            void* spatialPtr = spatialHash != null && spatialHash.IsNativeBacked ? spatialHash.NativeHandle : null;
            AstraHordeAgentStepIn localIn = input;
            AstraHordeAgentStepOut localOut = default;
            int ok = AstraHordeNavNativeAbi.EvalSteerFn(flowPtr, spatialPtr, &localIn, &localOut);
            output = localOut;
            return ok != 0;
        }

        return flowField.ManagedEvaluateSteer(spatialHash, in input, out output);
    }

    public static int EvaluateAgentsBatch(
        AstraFlowField flowField,
        AstraSpatialHash spatialHash,
        ReadOnlySpan<AstraHordeAgentStepIn> inputs,
        Span<AstraHordeAgentStepOut> outputs)
    {
        if (flowField == null || inputs.IsEmpty || outputs.Length < inputs.Length)
            return 0;

        if (flowField.IsNativeBacked)
        {
            void* flowPtr = flowField.NativeHandle;
            void* spatialPtr = spatialHash != null && spatialHash.IsNativeBacked ? spatialHash.NativeHandle : null;
            fixed (AstraHordeAgentStepIn* pIn = inputs)
            fixed (AstraHordeAgentStepOut* pOut = outputs)
            {
                return AstraHordeNavNativeAbi.EvalSteerBatchFn(flowPtr, spatialPtr, pIn, pOut, inputs.Length);
            }
        }

        int valid = 0;
        for (int i = 0; i < inputs.Length; i++)
        {
            if (flowField.ManagedEvaluateSteer(spatialHash, in inputs[i], out outputs[i]))
                valid++;
        }
        return valid;
    }
}
