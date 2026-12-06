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

public static unsafe class AstraWorldAbi
{
    public static bool IsAvailable { get; }

    public static readonly delegate* unmanaged[Cdecl]<int> AbiVersionFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraWorldSectorCoord, float, float, float, double, int, AstraWorldRebaseResult> CheckRebaseFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraWorldSectorCoord, double, double, double, double, float*, float*, float*, void> AbsToLocalFn;
    public static readonly delegate* unmanaged[Cdecl]<long, long, double, int, float, uint, AstraWorldPcgPoint*, int, int> ScatterSectorFn;
    public static readonly delegate* unmanaged[Cdecl]<long, long, double, float, float, int, uint, AstraWorldPcgPoint*, int, int> GenerateUndergroundFn;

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
        if (verFn() != 1) return;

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
    }
}
