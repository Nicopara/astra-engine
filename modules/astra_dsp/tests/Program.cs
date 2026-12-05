using System;
using System.IO;
using Astra.Dsp;

int passed = 0;
int failed = 0;

void Assert(bool cond, string name)
{
    if (cond) passed++;
    else { failed++; Console.Error.WriteLine("FAIL: " + name); }
}

Console.WriteLine($"Astra.Dsp AbiMode={AstraDsp.AbiMode} Version={AstraDsp.NativeAbiVersion}");

// 1. Synth + 4-bus DOOM Rig + 48-band FilterBank fused pipeline
using (var synth = AstraDsp.CreateSynth(44100f))
using (var rig = AstraDsp.CreateDoomRig(44100f))
using (var filter = AstraDsp.CreateFilterBank(44100f))
{
    float midi = synth.TriggerShot(1.0f, AstraWeaponClass.Shotgun);
    Assert(midi >= 40f && midi <= 90f, "TriggerShot returns valid MIDI note");

    float[] block = new float[512 * 2];
    AstraDsp.RenderCombinedBlock(
        synth, rig, filter,
        ReadOnlySpan<float>.Empty, AstraExternalMixMode.SynthOnly, 0f,
        morphX: 0.7f, morphY: 0.5f,
        block, out AstraDspRenderStats stats);

    Assert(stats.PeakL > 0.01f && stats.PeakR > 0.01f, "Combined block outputs audible stereo peaks");
    Assert(stats.TransientPeak > 0.01f, "Synth produces transient peak");

    float[] peaks = new float[48];
    filter.CopyBandPeaksTo(peaks);
    float maxBand = 0f;
    for (int i = 0; i < peaks.Length; i++) if (peaks[i] > maxBand) maxBand = peaks[i];
    Assert(maxBand > 0.0001f, "48-band filter tracks non-zero energy");
}

// 2. BakeShotPcm16 (mono & stereo) + WAV export
{
    var gun = AstraBubbleGunParams.Default;
    var doom = AstraDoomRigParams.Default;
    var tone = AstraToneFilterParams.Default;

    short[] mono = AstraDsp.BakeShotPcm16(in gun, in doom, in tone, 0.4f, 0.2f, 44100f, 0.35f, channels: 1);
    Assert(mono.Length == (int)(44100 * 0.35f), "BakeShotPcm16 mono sample count matches");
    bool hasNonZero = false;
    for (int i = 0; i < mono.Length; i++) if (mono[i] != 0) { hasNonZero = true; break; }
    Assert(hasNonZero, "BakeShotPcm16 mono contains audio");

    string wavPath = Path.Combine(Path.GetTempPath(), $"astra_dsp_test_{Guid.NewGuid():N}.wav");
    try
    {
        AstraDsp.BakeShotToWav(wavPath, in gun, in doom, in tone, 0.85f, 0.35f, 44100f, 0.25f);
        byte[] bytes = File.ReadAllBytes(wavPath);
        Assert(bytes.Length > 44 && bytes[0] == (byte)'R' && bytes[1] == (byte)'I' && bytes[8] == (byte)'W', "BakeShotToWav writes valid RIFF/WAVE");
    }
    finally
    {
        if (File.Exists(wavPath)) File.Delete(wavPath);
    }
}

Console.WriteLine($"ASTRA_DSP_TEST passed={passed} failed={failed}");
return failed == 0 ? 0 : 1;
