using System;
using System.Diagnostics;

namespace Astra.Dsp;

public enum AstraExternalMixMode
{
    SynthOnly = 0,
    ExternalOnly = 1,
    SynthPlusExternal = 2
}

/// <summary>
/// Unity-style C# facade over the C++ <c>astra_dsp</c> engine module
/// (16-voice BubbleGunSynth, 4-bus Mick Gordon DoomParallelRig, 48-band ResonantToneFilterBank).
/// </summary>
public static unsafe class AstraDsp
{
    public static uint NativeAbiVersion => AstraDspNativeAbi.Version;
    public static bool IsNativeAvailable => AstraDspNativeAbi.IsAvailable;
    public static string AbiMode => IsNativeAvailable ? "native_v1" : "managed_fallback";

    public static AstraBubbleSynth CreateSynth(float sampleRate = 44100f) => new(sampleRate);
    public static AstraDoomRig CreateDoomRig(float sampleRate = 44100f) => new(sampleRate);
    public static AstraToneFilterBank CreateFilterBank(float sampleRate = 44100f) => new(sampleRate);

    public static void RenderCombinedBlock(
        AstraBubbleSynth synth,
        AstraDoomRig rig,
        AstraToneFilterBank filter,
        ReadOnlySpan<float> externalInterleavedLr,
        AstraExternalMixMode extMode,
        float extGain,
        float morphX,
        float morphY,
        Span<float> outInterleavedLr,
        out AstraDspRenderStats stats)
    {
        int frames = outInterleavedLr.Length / 2;
        if (frames <= 0) { stats = default; return; }

        if (IsNativeAvailable
            && (synth == null || synth.IsNativeBacked)
            && (rig == null || rig.IsNativeBacked)
            && (filter == null || filter.IsNativeBacked))
        {
            AstraDspRenderStats localStats = default;
            fixed (float* pOut = outInterleavedLr)
            fixed (float* pExt = externalInterleavedLr)
            {
                AstraDspNativeAbi.RenderCombinedFn(
                    synth != null ? synth.NativeHandle : null,
                    rig != null ? rig.NativeHandle : null,
                    filter != null ? filter.NativeHandle : null,
                    externalInterleavedLr.IsEmpty ? null : pExt,
                    (int)extMode,
                    extGain,
                    morphX,
                    morphY,
                    pOut,
                    frames,
                    &localStats);
            }
            stats = localStats;
            return;
        }

        long t0 = Stopwatch.GetTimestamp();
        float mx = AstraDspMath.Clamp(morphX, 0f, 1f);
        float my = AstraDspMath.Clamp(morphY, 0f, 1f);
        float peakL = 0f, peakR = 0f, transPeak = 0f;

        for (int i = 0; i < frames; i++)
        {
            float synL = 0f, synR = 0f, tr = 0f;
            if (synth != null && extMode != AstraExternalMixMode.ExternalOnly)
            {
                synth.ProcessSampleManaged(out synL, out synR, out tr);
                if (tr > transPeak) transPeak = tr;
            }
            float extL = 0f, extR = 0f;
            if (!externalInterleavedLr.IsEmpty && extMode != AstraExternalMixMode.SynthOnly && (i * 2 + 1) < externalInterleavedLr.Length)
            {
                extL = externalInterleavedLr[i * 2] * extGain;
                extR = externalInterleavedLr[i * 2 + 1] * extGain;
            }

            float dryL = extMode == AstraExternalMixMode.ExternalOnly ? extL : (extMode == AstraExternalMixMode.SynthPlusExternal ? synL + extL : synL);
            float dryR = extMode == AstraExternalMixMode.ExternalOnly ? extR : (extMode == AstraExternalMixMode.SynthPlusExternal ? synR + extR : synR);

            float stage1L = dryL, stage1R = dryR;
            if (rig != null && mx > 0.001f)
            {
                rig.ProcessSampleManaged(dryL, dryR, out float dl, out float dr);
                stage1L = AstraDspMath.Lerp(dryL, dl, mx);
                stage1R = AstraDspMath.Lerp(dryR, dr, mx);
            }

            float finalL = stage1L, finalR = stage1R;
            if (filter != null && my > 0.001f)
            {
                float chip = filter.ProcessSampleManaged(stage1L, stage1R);
                finalL = AstraDspMath.Lerp(stage1L, chip, my);
                finalR = AstraDspMath.Lerp(stage1R, chip, my);
            }

            finalL = AstraDspMath.FastTanh(finalL);
            finalR = AstraDspMath.FastTanh(finalR);
            outInterleavedLr[i * 2] = finalL;
            outInterleavedLr[i * 2 + 1] = finalR;

            float al = MathF.Abs(finalL), ar = MathF.Abs(finalR);
            if (al > peakL) peakL = al;
            if (ar > peakR) peakR = ar;
        }

        double us = (Stopwatch.GetTimestamp() - t0) * 1_000_000.0 / Stopwatch.Frequency;
        stats = new AstraDspRenderStats
        {
            PeakL = peakL,
            PeakR = peakR,
            TransientPeak = transPeak,
            FeedbackBloom = rig?.LastFeedbackBloom ?? 0f,
            RenderUs = us,
        };
    }

    public static short[] BakeShotPcm16(
        in AstraBubbleGunParams gunParams,
        in AstraDoomRigParams doomParams,
        in AstraToneFilterParams toneParams,
        float morphX,
        float morphY,
        float sampleRate = 44100f,
        float durationSeconds = 1.25f,
        int channels = 2)
    {
        int sr = Math.Max(8000, (int)sampleRate);
        int ch = channels == 1 ? 1 : 2;
        int totalFrames = Math.Max(1, (int)(sr * MathF.Max(0.15f, durationSeconds)));
        short[] pcm = new short[totalFrames * ch];

        if (IsNativeAvailable)
        {
            AstraBubbleGunParams gp = gunParams;
            AstraDoomRigParams dp = doomParams;
            AstraToneFilterParams tp = toneParams;
            fixed (short* pOut = pcm)
            {
                AstraDspNativeAbi.BakeShotPcm16Fn(&gp, &dp, &tp, morphX, morphY, sr, ch, pOut, totalFrames);
            }
            return pcm;
        }

        using var synth = new AstraBubbleSynth(sr) { Parameters = gunParams };
        using var rig = new AstraDoomRig(sr) { Parameters = doomParams };
        using var filter = new AstraToneFilterBank(sr) { Parameters = toneParams };
        synth.TriggerShot(1.0f);

        float[] stereo = new float[totalFrames * 2];
        RenderCombinedBlock(synth, rig, filter, ReadOnlySpan<float>.Empty, AstraExternalMixMode.SynthOnly, 0f, morphX, morphY, stereo, out _);

        int fadeSamples = Math.Min(220, totalFrames / 4);
        for (int i = 0; i < totalFrames; i++)
        {
            float fade = (fadeSamples > 0 && i >= totalFrames - fadeSamples)
                ? (float)(totalFrames - i) / fadeSamples
                : 1f;
            float l = AstraDspMath.Clamp(stereo[i * 2] * fade, -1f, 1f);
            float r = AstraDspMath.Clamp(stereo[i * 2 + 1] * fade, -1f, 1f);
            if (ch == 1)
                pcm[i] = (short)MathF.Round(0.5f * (l + r) * 32767f);
            else
            {
                pcm[i * 2] = (short)MathF.Round(l * 32767f);
                pcm[i * 2 + 1] = (short)MathF.Round(r * 32767f);
            }
        }
        return pcm;
    }

    public static void BakeShotToWav(
        string absoluteFilePath,
        in AstraBubbleGunParams gunParams,
        in AstraDoomRigParams doomParams,
        in AstraToneFilterParams toneParams,
        float morphX,
        float morphY,
        float sampleRate = 44100f,
        float durationSeconds = 1.25f)
    {
        int sr = Math.Max(8000, (int)sampleRate);
        short[] pcm = BakeShotPcm16(in gunParams, in doomParams, in toneParams, morphX, morphY, sr, durationSeconds, channels: 2);
        AstraWavExporter.WritePcm16Wav(absoluteFilePath, pcm, sr, 2);
    }
}
