using System;
using System.Runtime.InteropServices;

namespace Astra.Dsp;

internal static unsafe class AstraDspNativeAbi
{
    internal static readonly delegate* unmanaged[Cdecl]<uint> AbiVersionFn;

    internal static readonly delegate* unmanaged[Cdecl]<float, void*> SynthCreateFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, void> SynthDestroyFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, float, void> SynthSetSrFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, void> SynthResetFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, AstraBubbleGunParams*, void> SynthSetParamsFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, float, int, float> SynthTriggerFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, float*, int, float*, void> SynthRenderFn;

    internal static readonly delegate* unmanaged[Cdecl]<float, void*> RigCreateFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, void> RigDestroyFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, float, void> RigSetSrFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, void> RigResetFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, AstraDoomRigParams*, void> RigSetParamsFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, float*, float*, int, float*, void> RigProcessFn;

    internal static readonly delegate* unmanaged[Cdecl]<float, void*> FilterCreateFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, void> FilterDestroyFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, float, void> FilterSetSrFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, void> FilterResetFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, AstraToneFilterParams*, void> FilterSetParamsFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, float*, float*, int, void> FilterProcessFn;
    internal static readonly delegate* unmanaged[Cdecl]<void*, float*, int, void> FilterCopyPeaksFn;

    internal static readonly delegate* unmanaged[Cdecl]<void*, void*, void*, float*, int, float, float, float, float*, int, AstraDspRenderStats*, void> RenderCombinedFn;
    internal static readonly delegate* unmanaged[Cdecl]<AstraBubbleGunParams*, AstraDoomRigParams*, AstraToneFilterParams*, float, float, float, int, short*, int, int> BakeShotPcm16Fn;

    public static uint Version { get; }
    public static bool IsAvailable => Version == 1 && SynthCreateFn != null && RenderCombinedFn != null && BakeShotPcm16Fn != null;

    static AstraDspNativeAbi()
    {
        if (Environment.GetEnvironmentVariable("ASTRA_DISABLE_DSP_NATIVE") == "1"
            || sizeof(AstraBubbleGunParams) != 48
            || sizeof(AstraDoomRigParams) != 68
            || sizeof(AstraToneFilterParams) != 20
            || sizeof(AstraDspRenderStats) != 24)
        {
            return;
        }

        nint lib = 0;
        string overrideDll = Environment.GetEnvironmentVariable("ASTRA_DSP_NATIVE_DLL");
        if (!string.IsNullOrWhiteSpace(overrideDll) && NativeLibrary.TryLoad(overrideDll, out nint customLib))
            lib = customLib;
        else
            lib = NativeLibrary.GetMainProgramHandle();

        if (lib == 0 || !NativeLibrary.TryGetExport(lib, "astra_dsp_abi_version", out nint verAddr))
            return;

        var verFn = (delegate* unmanaged[Cdecl]<uint>)verAddr;
        uint ver = verFn();
        if (ver != 1)
            return;

        if (!NativeLibrary.TryGetExport(lib, "astra_dsp_synth_create", out nint sCreate) ||
            !NativeLibrary.TryGetExport(lib, "astra_dsp_synth_destroy", out nint sDestroy) ||
            !NativeLibrary.TryGetExport(lib, "astra_dsp_synth_set_sample_rate", out nint sSr) ||
            !NativeLibrary.TryGetExport(lib, "astra_dsp_synth_reset", out nint sReset) ||
            !NativeLibrary.TryGetExport(lib, "astra_dsp_synth_set_params", out nint sParams) ||
            !NativeLibrary.TryGetExport(lib, "astra_dsp_synth_trigger", out nint sTrig) ||
            !NativeLibrary.TryGetExport(lib, "astra_dsp_synth_render_stereo", out nint sRender) ||
            !NativeLibrary.TryGetExport(lib, "astra_dsp_rig_create", out nint rCreate) ||
            !NativeLibrary.TryGetExport(lib, "astra_dsp_rig_destroy", out nint rDestroy) ||
            !NativeLibrary.TryGetExport(lib, "astra_dsp_rig_set_sample_rate", out nint rSr) ||
            !NativeLibrary.TryGetExport(lib, "astra_dsp_rig_reset", out nint rReset) ||
            !NativeLibrary.TryGetExport(lib, "astra_dsp_rig_set_params", out nint rParams) ||
            !NativeLibrary.TryGetExport(lib, "astra_dsp_rig_process_stereo", out nint rProc) ||
            !NativeLibrary.TryGetExport(lib, "astra_dsp_filter_create", out nint fCreate) ||
            !NativeLibrary.TryGetExport(lib, "astra_dsp_filter_destroy", out nint fDestroy) ||
            !NativeLibrary.TryGetExport(lib, "astra_dsp_filter_set_sample_rate", out nint fSr) ||
            !NativeLibrary.TryGetExport(lib, "astra_dsp_filter_reset", out nint fReset) ||
            !NativeLibrary.TryGetExport(lib, "astra_dsp_filter_set_params", out nint fParams) ||
            !NativeLibrary.TryGetExport(lib, "astra_dsp_filter_process_block", out nint fProc) ||
            !NativeLibrary.TryGetExport(lib, "astra_dsp_filter_copy_peaks", out nint fPeaks) ||
            !NativeLibrary.TryGetExport(lib, "astra_dsp_render_combined_block", out nint cRender) ||
            !NativeLibrary.TryGetExport(lib, "astra_dsp_bake_shot_pcm16", out nint cBake))
        {
            return;
        }

        SynthCreateFn = (delegate* unmanaged[Cdecl]<float, void*>)sCreate;
        SynthDestroyFn = (delegate* unmanaged[Cdecl]<void*, void>)sDestroy;
        SynthSetSrFn = (delegate* unmanaged[Cdecl]<void*, float, void>)sSr;
        SynthResetFn = (delegate* unmanaged[Cdecl]<void*, void>)sReset;
        SynthSetParamsFn = (delegate* unmanaged[Cdecl]<void*, AstraBubbleGunParams*, void>)sParams;
        SynthTriggerFn = (delegate* unmanaged[Cdecl]<void*, float, int, float>)sTrig;
        SynthRenderFn = (delegate* unmanaged[Cdecl]<void*, float*, int, float*, void>)sRender;

        RigCreateFn = (delegate* unmanaged[Cdecl]<float, void*>)rCreate;
        RigDestroyFn = (delegate* unmanaged[Cdecl]<void*, void>)rDestroy;
        RigSetSrFn = (delegate* unmanaged[Cdecl]<void*, float, void>)rSr;
        RigResetFn = (delegate* unmanaged[Cdecl]<void*, void>)rReset;
        RigSetParamsFn = (delegate* unmanaged[Cdecl]<void*, AstraDoomRigParams*, void>)rParams;
        RigProcessFn = (delegate* unmanaged[Cdecl]<void*, float*, float*, int, float*, void>)rProc;

        FilterCreateFn = (delegate* unmanaged[Cdecl]<float, void*>)fCreate;
        FilterDestroyFn = (delegate* unmanaged[Cdecl]<void*, void>)fDestroy;
        FilterSetSrFn = (delegate* unmanaged[Cdecl]<void*, float, void>)fSr;
        FilterResetFn = (delegate* unmanaged[Cdecl]<void*, void>)fReset;
        FilterSetParamsFn = (delegate* unmanaged[Cdecl]<void*, AstraToneFilterParams*, void>)fParams;
        FilterProcessFn = (delegate* unmanaged[Cdecl]<void*, float*, float*, int, void>)fProc;
        FilterCopyPeaksFn = (delegate* unmanaged[Cdecl]<void*, float*, int, void>)fPeaks;

        RenderCombinedFn = (delegate* unmanaged[Cdecl]<void*, void*, void*, float*, int, float, float, float, float*, int, AstraDspRenderStats*, void>)cRender;
        BakeShotPcm16Fn = (delegate* unmanaged[Cdecl]<AstraBubbleGunParams*, AstraDoomRigParams*, AstraToneFilterParams*, float, float, float, int, short*, int, int>)cBake;

        AbiVersionFn = verFn;
        Version = ver;
    }
}
