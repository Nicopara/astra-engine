#nullable enable
using System;
using System.Runtime.InteropServices;

namespace Astra.Pcg;

public enum AstraPcgLayerKind : int
{
    GroundCover = 0,
    Prop = 1,
    Hero = 2,
    SubScatter = 3,
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraPcgSurfaceSample
{
    public float Px, Py, Pz;
    public float Nx, Ny, Nz;
    public float AltitudeM;
    public int MaterialId;
    public int BiomeId;
    public float Temp01, Humidity01, Continentalness01;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraPcgLayerRule
{
    public int LayerId;
    public int Kind;
    public uint SeedSalt;
    public float Density01;
    public float MinUpDot;
    public float MinAltM;
    public float MaxAltM;
    public int MaterialMask;
    public float NoiseFreq;
    public float NoiseThresh;
    public float SelfPruneRadiusM;
    public float MinScale;
    public float MaxScale;
    public float MaxTiltRad;
    public int AlignToNormal;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraPcgOutputPoint
{
    public float Px, Py, Pz;
    public float Nx, Ny, Nz;
    public float YawRad;
    public float TiltXRad;
    public float TiltZRad;
    public float Scale;
    public float Tint01;
    public uint Variant;
    public uint Seed;
    public int LayerId;
}

public static unsafe class AstraPcgAbi
{
    public static bool IsAvailable { get; }

    public static readonly delegate* unmanaged[Cdecl]<int> AbiVersionFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraPcgSurfaceSample*, int, AstraPcgLayerRule*, ulong, AstraPcgOutputPoint*, int, float, AstraPcgOutputPoint*, int, int> ExecuteLayerFn;
    public static readonly delegate* unmanaged[Cdecl]<AstraPcgOutputPoint*, int, float, float, int, AstraPcgLayerRule*, ulong, AstraPcgOutputPoint*, int, int> SubScatterFn;

    static AstraPcgAbi()
    {
        nint lib = 0;
        string? overrideDll = Environment.GetEnvironmentVariable("ASTRA_PCG_NATIVE_DLL");
        if (!string.IsNullOrWhiteSpace(overrideDll) && NativeLibrary.TryLoad(overrideDll, out nint customLib))
            lib = customLib;
        else
            lib = NativeLibrary.GetMainProgramHandle();

        if (lib == 0 || !NativeLibrary.TryGetExport(lib, "astra_pcg_abi_version", out nint verAddr))
            return;

        var verFn = (delegate* unmanaged[Cdecl]<int>)verAddr;
        if (verFn() < 1) return;

        if (!NativeLibrary.TryGetExport(lib, "astra_pcg_execute_layer", out nint execFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_pcg_subscatter", out nint subFn))
            return;

        AbiVersionFn = verFn;
        ExecuteLayerFn = (delegate* unmanaged[Cdecl]<AstraPcgSurfaceSample*, int, AstraPcgLayerRule*, ulong, AstraPcgOutputPoint*, int, float, AstraPcgOutputPoint*, int, int>)execFn;
        SubScatterFn = (delegate* unmanaged[Cdecl]<AstraPcgOutputPoint*, int, float, float, int, AstraPcgLayerRule*, ulong, AstraPcgOutputPoint*, int, int>)subFn;
        IsAvailable = true;
    }
}
