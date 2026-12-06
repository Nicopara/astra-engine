#nullable enable
using System;
using System.Runtime.InteropServices;

namespace Astra.Feel;

[StructLayout(LayoutKind.Sequential)]
public struct AstraFeelStepOutput
{
    public float ShakeOffsetX;
    public float ShakeOffsetY;
    public float ShakeOffsetZ;
    public float ShakePitchRad;
    public float ShakeYawRad;
    public float ShakeRollRad;
    public float FovOffsetDeg;
    public float RecoilPitchRad;
    public float RecoilYawRad;
    public float TimeScale;
    public float AudioPitchScale;
    public float HapticLowFreq;
    public float HapticHighFreq;
    public float TriggerResistance;
    public float Trauma01;
    public int InHitstop;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraFeelBlastTarget
{
    public float X, Y, Z;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraFeelBlastImpulse
{
    public float Ix, Iy, Iz;
    public float Falloff01;
}

public static unsafe class AstraFeelAbi
{
    public static bool IsAvailable { get; }

    public static readonly delegate* unmanaged[Cdecl]<int> AbiVersionFn;
    public static readonly delegate* unmanaged[Cdecl]<void> ResetStateFn;
    public static readonly delegate* unmanaged[Cdecl]<float, void> AddTraumaFn;
    public static readonly delegate* unmanaged[Cdecl]<float, float, void> TriggerHitstopFn;
    public static readonly delegate* unmanaged[Cdecl]<float, float, void> SetSlowmoFn;
    public static readonly delegate* unmanaged[Cdecl]<float, void> AddFovKickFn;
    public static readonly delegate* unmanaged[Cdecl]<float, float, void> AddRecoilKickFn;
    public static readonly delegate* unmanaged[Cdecl]<float, float, float, float, void> TriggerHapticFn;
    public static readonly delegate* unmanaged[Cdecl]<float, AstraFeelStepOutput*, void> StepFn;
    public static readonly delegate* unmanaged[Cdecl]<float, float, float, float, float, AstraFeelBlastTarget*, AstraFeelBlastImpulse*, int, int> EvalBlastBatchFn;

    static AstraFeelAbi()
    {
        nint lib = 0;
        string? overrideDll = Environment.GetEnvironmentVariable("ASTRA_FEEL_NATIVE_DLL");
        if (!string.IsNullOrWhiteSpace(overrideDll) && NativeLibrary.TryLoad(overrideDll, out nint customLib))
            lib = customLib;
        else
            lib = NativeLibrary.GetMainProgramHandle();

        if (lib == 0 || !NativeLibrary.TryGetExport(lib, "astra_feel_abi_version", out nint verAddr))
            return;

        var verFn = (delegate* unmanaged[Cdecl]<int>)verAddr;
        if (verFn() != 1) return;

        if (!NativeLibrary.TryGetExport(lib, "astra_feel_reset_state", out nint rstFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_feel_add_trauma", out nint trFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_feel_trigger_hitstop", out nint hsFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_feel_set_slowmo", out nint smFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_feel_add_fov_kick", out nint fovFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_feel_add_recoil_kick", out nint recFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_feel_trigger_haptic", out nint hapFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_feel_step", out nint stepFn) ||
            !NativeLibrary.TryGetExport(lib, "astra_feel_eval_sphere_blast_batch", out nint blFn))
        {
            return;
        }

        AbiVersionFn = verFn;
        ResetStateFn = (delegate* unmanaged[Cdecl]<void>)rstFn;
        AddTraumaFn = (delegate* unmanaged[Cdecl]<float, void>)trFn;
        TriggerHitstopFn = (delegate* unmanaged[Cdecl]<float, float, void>)hsFn;
        SetSlowmoFn = (delegate* unmanaged[Cdecl]<float, float, void>)smFn;
        AddFovKickFn = (delegate* unmanaged[Cdecl]<float, void>)fovFn;
        AddRecoilKickFn = (delegate* unmanaged[Cdecl]<float, float, void>)recFn;
        TriggerHapticFn = (delegate* unmanaged[Cdecl]<float, float, float, float, void>)hapFn;
        StepFn = (delegate* unmanaged[Cdecl]<float, AstraFeelStepOutput*, void>)stepFn;
        EvalBlastBatchFn = (delegate* unmanaged[Cdecl]<float, float, float, float, float, AstraFeelBlastTarget*, AstraFeelBlastImpulse*, int, int>)blFn;
        IsAvailable = true;
    }
}
