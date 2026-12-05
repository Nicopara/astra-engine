using System;
using System.Numerics;
using System.Runtime.CompilerServices;

namespace Astra.Dsp;

public sealed unsafe class AstraToneFilterBank : IDisposable
{
    public const int BandCount = 48;

    private void* _native;
    private AstraToneFilterParams _params = AstraToneFilterParams.Default;

    private readonly float[] _b0, _b2, _a1, _a2, _z1, _z2, _peaks;
    private int _cachedRootMidi = -1;
    private float _cachedQ = -1f;
    private float _cachedSr = -1f;

    public bool IsNativeBacked => _native != null;
    public float SampleRate { get; private set; }
    internal void* NativeHandle => _native;

    public AstraToneFilterParams Parameters
    {
        get => _params;
        set
        {
            _params = value;
            if (_native != null)
            {
                AstraToneFilterParams p = value;
                AstraDspNativeAbi.FilterSetParamsFn(_native, &p);
            }
            else
            {
                EnsureCoefficients();
            }
        }
    }

    public AstraToneFilterBank(float sampleRate = 44100f)
    {
        SampleRate = MathF.Max(8000f, sampleRate);
        if (AstraDspNativeAbi.IsAvailable)
        {
            _native = AstraDspNativeAbi.FilterCreateFn(SampleRate);
            return;
        }
        _b0 = new float[BandCount]; _b2 = new float[BandCount];
        _a1 = new float[BandCount]; _a2 = new float[BandCount];
        _z1 = new float[BandCount]; _z2 = new float[BandCount];
        _peaks = new float[BandCount];
        EnsureCoefficients();
    }

    ~AstraToneFilterBank() => ReleaseNative();

    public void Dispose()
    {
        ReleaseNative();
        GC.SuppressFinalize(this);
    }

    private void ReleaseNative()
    {
        if (_native != null)
        {
            AstraDspNativeAbi.FilterDestroyFn(_native);
            _native = null;
        }
    }

    public void SetSampleRate(float sampleRate)
    {
        SampleRate = MathF.Max(8000f, sampleRate);
        if (_native != null) { AstraDspNativeAbi.FilterSetSrFn(_native, SampleRate); return; }
        EnsureCoefficients();
    }

    public void Reset()
    {
        if (_native != null) { AstraDspNativeAbi.FilterResetFn(_native); return; }
        Array.Clear(_z1); Array.Clear(_z2); Array.Clear(_peaks);
    }

    public void CopyBandPeaksTo(Span<float> destination)
    {
        if (destination.IsEmpty) return;
        if (_native != null)
        {
            fixed (float* p = destination)
                AstraDspNativeAbi.FilterCopyPeaksFn(_native, p, destination.Length);
            return;
        }
        int len = Math.Min(BandCount, destination.Length);
        _peaks.AsSpan(0, len).CopyTo(destination);
    }

    public void ProcessBlock(ReadOnlySpan<float> inputLr, Span<float> outputMono)
    {
        int frames = Math.Min(inputLr.Length / 2, outputMono.Length);
        if (frames <= 0) return;
        if (_native != null)
        {
            fixed (float* pIn = inputLr)
            fixed (float* pOut = outputMono)
                AstraDspNativeAbi.FilterProcessFn(_native, pIn, pOut, frames);
            return;
        }
        for (int i = 0; i < frames; i++)
            outputMono[i] = ProcessSampleManaged(inputLr[i * 2], inputLr[i * 2 + 1]);
    }

    private void EnsureCoefficients()
    {
        if (_cachedRootMidi == _params.RootMidiNote
            && MathF.Abs(_cachedQ - _params.QFactor) < 0.05f
            && MathF.Abs(_cachedSr - SampleRate) < 1f) return;
        _cachedRootMidi = _params.RootMidiNote;
        _cachedQ = _params.QFactor;
        _cachedSr = SampleRate;
        float q = AstraDspMath.Clamp(_params.QFactor, 4f, 120f);
        for (int i = 0; i < BandCount; i++)
        {
            AstraDspMath.ComputeBandpassBiquad(
                SampleRate, AstraDspMath.MidiToHz(_params.RootMidiNote + i), q,
                out _b0[i], out _b2[i], out _a1[i], out _a2[i]);
        }
    }

    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    internal float ProcessSampleManaged(float inL, float inR)
    {
        EnsureCoefficients();
        float mono = 0.5f * (inL + inR);
        int vecSize = Vector<float>.Count;
        Vector<float> vX = new(mono);
        Vector<float> vPreGain = new(MathF.Max(0.5f, _params.ClipPreGain));
        Vector<float> vNegOne = new(-1f), vPosOne = new(1f), vZero = Vector<float>.Zero;
        Vector<float> vDecay = new(AstraDspMath.Clamp(_params.BandPeakDecay, 0.90f, 0.9999f));
        Vector<float> vDenorm = new(1e-18f);
        float hardness = AstraDspMath.Clamp(_params.ClipHardness, 0f, 1f);
        Vector<float> vHardness = new(hardness), vOneMinusHard = new(1f - hardness);
        Vector<float> vSum = Vector<float>.Zero;

        int i = 0;
        for (; i <= BandCount - vecSize; i += vecSize)
        {
            var b0 = new Vector<float>(_b0, i); var b2 = new Vector<float>(_b2, i);
            var a1 = new Vector<float>(_a1, i); var a2 = new Vector<float>(_a2, i);
            var z1 = new Vector<float>(_z1, i); var z2 = new Vector<float>(_z2, i);
            var y = b0 * vX + z1;
            var nz1 = z2 - a1 * y; var nz2 = b2 * vX - a2 * y;
            nz1 = Vector.ConditionalSelect(Vector.LessThan(Vector.Abs(nz1), vDenorm), vZero, nz1);
            nz2 = Vector.ConditionalSelect(Vector.LessThan(Vector.Abs(nz2), vDenorm), vZero, nz2);
            nz1.CopyTo(_z1, i); nz2.CopyTo(_z2, i);
            Vector.Max(Vector.Abs(y), new Vector<float>(_peaks, i) * vDecay).CopyTo(_peaks, i);
            var driven = y * vPreGain;
            var hc = Vector.Min(vPosOne, Vector.Max(vNegOne, driven));
            var sc = driven / (vPosOne + Vector.Abs(driven));
            vSum += hc * vHardness + sc * vOneMinusHard;
        }
        float acc = 0f;
        for (int lane = 0; lane < vecSize; lane++) acc += vSum[lane];
        for (; i < BandCount; i++)
        {
            float y = _b0[i] * mono + _z1[i];
            _z1[i] = AstraDspMath.FlushDenormal(_z2[i] - _a1[i] * y);
            _z2[i] = AstraDspMath.FlushDenormal(_b2[i] * mono - _a2[i] * y);
            float absY = MathF.Abs(y); float prev = _peaks[i] * _params.BandPeakDecay;
            _peaks[i] = absY > prev ? absY : prev;
            acc += AstraDspMath.HybridClip(y * _params.ClipPreGain, hardness);
        }
        return AstraDspMath.HybridClip(acc * 0.16f, hardness * 0.65f);
    }
}
