using System;
using System.Runtime.InteropServices;

namespace Astra.Net;

internal static unsafe class AstraNetNativeAbi
{
    internal static readonly bool IsAvailable;
    internal static readonly delegate* unmanaged[Cdecl]<int> AbiVersionFn;
    internal static readonly delegate* unmanaged[Cdecl]<byte*, byte*, int, byte*, int, int> DeltaEncodeFn;
    internal static readonly delegate* unmanaged[Cdecl]<byte*, int, byte*, int, byte*, int, int> DeltaDecodeFn;
    internal static readonly delegate* unmanaged[Cdecl]<float, float, float, float, uint> QuantizeQuatFn;
    internal static readonly delegate* unmanaged[Cdecl]<uint, float*, float*, float*, float*, void> DequantizeQuatFn;
    internal static readonly delegate* unmanaged[Cdecl]<uint, long> SimCreateFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, void> SimDestroyFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, float, float, float, void> SimConfigureFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, double, byte, byte*, int, int> SimEnqueueFn;
    internal static readonly delegate* unmanaged[Cdecl]<long, double, byte*, byte*, int, int> SimPollFn;

    static AstraNetNativeAbi()
    {
        if (Environment.GetEnvironmentVariable("ASTRA_DISABLE_NET_ABI") == "1")
        {
            return;
        }

        nint main = NativeLibrary.GetMainProgramHandle();
        if (!NativeLibrary.TryGetExport(main, "astra_net_abi_version", out nint pVer) ||
            !NativeLibrary.TryGetExport(main, "astra_net_delta_encode", out nint pEnc) ||
            !NativeLibrary.TryGetExport(main, "astra_net_delta_decode", out nint pDec) ||
            !NativeLibrary.TryGetExport(main, "astra_net_quantize_quat", out nint pQq) ||
            !NativeLibrary.TryGetExport(main, "astra_net_dequantize_quat", out nint pDq) ||
            !NativeLibrary.TryGetExport(main, "astra_net_sim_create", out nint pSc) ||
            !NativeLibrary.TryGetExport(main, "astra_net_sim_destroy", out nint pSd) ||
            !NativeLibrary.TryGetExport(main, "astra_net_sim_configure", out nint pScfg) ||
            !NativeLibrary.TryGetExport(main, "astra_net_sim_enqueue", out nint pSe) ||
            !NativeLibrary.TryGetExport(main, "astra_net_sim_poll", out nint pSp))
        {
            return;
        }

        AbiVersionFn = (delegate* unmanaged[Cdecl]<int>)pVer;
        DeltaEncodeFn = (delegate* unmanaged[Cdecl]<byte*, byte*, int, byte*, int, int>)pEnc;
        DeltaDecodeFn = (delegate* unmanaged[Cdecl]<byte*, int, byte*, int, byte*, int, int>)pDec;
        QuantizeQuatFn = (delegate* unmanaged[Cdecl]<float, float, float, float, uint>)pQq;
        DequantizeQuatFn = (delegate* unmanaged[Cdecl]<uint, float*, float*, float*, float*, void>)pDq;
        SimCreateFn = (delegate* unmanaged[Cdecl]<uint, long>)pSc;
        SimDestroyFn = (delegate* unmanaged[Cdecl]<long, void>)pSd;
        SimConfigureFn = (delegate* unmanaged[Cdecl]<long, float, float, float, void>)pScfg;
        SimEnqueueFn = (delegate* unmanaged[Cdecl]<long, double, byte, byte*, int, int>)pSe;
        SimPollFn = (delegate* unmanaged[Cdecl]<long, double, byte*, byte*, int, int>)pSp;

        IsAvailable = AbiVersionFn() >= 1;
    }
}
