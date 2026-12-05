using System;
using System.Runtime.CompilerServices;

namespace Astra.Dsp;

public sealed unsafe class AstraDoomRig : IDisposable
{
    private const int TapeDelaySize = 16384;
    private const int FeedbackDelaySize = 4096;

    private void* _native;
    private AstraDoomRigParams _params = AstraDoomRigParams.Default;

    private int _b1HoldCount;
    private float _b1HeldSample;
    private float _phaserLfoPhase;
    private readonly float[] _allpassState;
    private float _bus1Envelope;
    private readonly float[] _tapeBuf;
    private int _tapeWriteIdx;
    private float _tapeWowPhase;
    private readonly float[] _comb1, _comb2, _comb3, _comb4, _ap1, _ap2;
    private int _c1Idx, _c2Idx, _c3Idx, _c4Idx, _ap1Idx, _ap2Idx;
    private readonly float[] _fbBuf;
    private int _fbIdx;
    private float _dryChokeEnv, _fbLowpassState;
    private AstraFastRng _noiseFloorRng = new(0xD0042016u);
    private AstraBiquad _lowShelfL, _lowShelfR, _highShelfL, _highShelfR;
    private float _lastSmileyAmount = -1f;
    private float _glueEnv;

    public bool IsNativeBacked => _native != null;
    public float SampleRate { get; private set; }
    public float LastFeedbackBloom { get; private set; }
    internal void* NativeHandle => _native;

    public AstraDoomRigParams Parameters
    {
        get => _params;
        set
        {
            _params = value;
            if (_native != null)
            {
                AstraDoomRigParams p = value;
                AstraDspNativeAbi.RigSetParamsFn(_native, &p);
            }
        }
    }

    public AstraDoomRig(float sampleRate = 44100f)
    {
        SampleRate = MathF.Max(8000f, sampleRate);
        if (AstraDspNativeAbi.IsAvailable)
        {
            _native = AstraDspNativeAbi.RigCreateFn(SampleRate);
            return;
        }
        _allpassState = new float[4];
        _tapeBuf = new float[TapeDelaySize];
        _comb1 = new float[1117]; _comb2 = new float[1277];
        _comb3 = new float[1423]; _comb4 = new float[1559];
        _ap1 = new float[225]; _ap2 = new float[341];
        _fbBuf = new float[FeedbackDelaySize];
        UpdateSmileyEq();
    }

    ~AstraDoomRig() => ReleaseNative();

    public void Dispose()
    {
        ReleaseNative();
        GC.SuppressFinalize(this);
    }

    private void ReleaseNative()
    {
        if (_native != null)
        {
            AstraDspNativeAbi.RigDestroyFn(_native);
            _native = null;
        }
    }

    public void SetSampleRate(float sampleRate)
    {
        SampleRate = MathF.Max(8000f, sampleRate);
        if (_native != null) { AstraDspNativeAbi.RigSetSrFn(_native, SampleRate); return; }
        _lastSmileyAmount = -1f;
        UpdateSmileyEq();
    }

    public void Reset()
    {
        if (_native != null) { AstraDspNativeAbi.RigResetFn(_native); LastFeedbackBloom = 0f; return; }
        _b1HoldCount = 0; _b1HeldSample = 0f; _phaserLfoPhase = 0f;
        Array.Clear(_allpassState); _bus1Envelope = 0f;
        Array.Clear(_tapeBuf); _tapeWriteIdx = 0;
        Array.Clear(_comb1); Array.Clear(_comb2); Array.Clear(_comb3); Array.Clear(_comb4);
        Array.Clear(_ap1); Array.Clear(_ap2);
        Array.Clear(_fbBuf); _fbIdx = 0; _dryChokeEnv = 0f; _fbLowpassState = 0f; _glueEnv = 0f;
        LastFeedbackBloom = 0f;
        _lowShelfL.Reset(); _lowShelfR.Reset(); _highShelfL.Reset(); _highShelfR.Reset();
    }

    public void ProcessStereo(ReadOnlySpan<float> inputLr, Span<float> outputLr)
    {
        int frames = Math.Min(inputLr.Length, outputLr.Length) / 2;
        if (frames <= 0) return;
        if (_native != null)
        {
            float bloom = 0f;
            fixed (float* pIn = inputLr)
            fixed (float* pOut = outputLr)
                AstraDspNativeAbi.RigProcessFn(_native, pIn, pOut, frames, &bloom);
            LastFeedbackBloom = bloom;
            return;
        }

        for (int i = 0; i < frames; i++)
        {
            ProcessSampleManaged(inputLr[i * 2], inputLr[i * 2 + 1], out float ol, out float or);
            outputLr[i * 2] = ol;
            outputLr[i * 2 + 1] = or;
        }
    }

    private void UpdateSmileyEq()
    {
        float amt = AstraDspMath.Clamp(_params.SmileyEqAmount, 0f, 1f);
        if (MathF.Abs(amt - _lastSmileyAmount) < 0.005f) return;
        _lastSmileyAmount = amt;
        AstraDspMath.ComputeLowShelf(SampleRate, 48f, 8.5f * amt, 0.85f,
            out _lowShelfL.B0, out _lowShelfL.B1, out _lowShelfL.B2, out _lowShelfL.A1, out _lowShelfL.A2);
        _lowShelfR = _lowShelfL;
        AstraDspMath.ComputeHighShelf(SampleRate, 8800f, 7.0f * amt, 0.85f,
            out _highShelfL.B0, out _highShelfL.B1, out _highShelfL.B2, out _highShelfL.A1, out _highShelfL.A2);
        _highShelfR = _highShelfL;
    }

    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    internal void ProcessSampleManaged(float inL, float inR, out float outL, out float outR)
    {
        UpdateSmileyEq();
        float monoIn = 0.5f * (inL + inR);
        float drive = MathF.Max(1f, _params.InputDrive);

        float b1Dist = AstraDspMath.TubeFuzz(monoIn, drive * 1.45f);
        int ds = Math.Clamp(_params.Bus1Downsample, 1, 16);
        if (++_b1HoldCount >= ds)
        {
            _b1HoldCount = 0;
            float levels = MathF.Pow(2f, AstraDspMath.Clamp(_params.Bus1BitDepth, 2f, 16f) - 1f);
            _b1HeldSample = MathF.Round(b1Dist * levels) / levels;
        }
        float bus1 = _b1HeldSample * _params.Bus1Level;
        float b1Abs = MathF.Abs(bus1);
        _bus1Envelope = b1Abs > _bus1Envelope
            ? AstraDspMath.Lerp(_bus1Envelope, b1Abs, 0.04f)
            : AstraDspMath.Lerp(_bus1Envelope, b1Abs, 0.0025f);

        float b2Tube = AstraDspMath.TubeFuzz(MathF.Round(monoIn * 24f) / 24f, drive * 0.9f);
        _phaserLfoPhase += AstraDspMath.TwoPi * _params.Bus2PhaserRateHz / SampleRate;
        if (_phaserLfoPhase > AstraDspMath.TwoPi) _phaserLfoPhase -= AstraDspMath.TwoPi;
        float apCoeff = AstraDspMath.Lerp(-0.78f, 0.78f, 0.5f + 0.5f * MathF.Sin(_phaserLfoPhase));
        float phased = b2Tube;
        for (int s = 0; s < 4; s++)
        {
            float y = -apCoeff * phased + _allpassState[s];
            _allpassState[s] = AstraDspMath.FlushDenormal(phased + apCoeff * y);
            phased = y;
        }
        float b2Duck = 1f / (1f + _bus1Envelope * _params.Bus2SidechainDuck * 6f);
        float bus2 = (0.5f * (b2Tube + phased)) * b2Duck * _params.Bus2Level;

        _tapeWowPhase += AstraDspMath.TwoPi * 0.85f / SampleRate;
        if (_tapeWowPhase > AstraDspMath.TwoPi) _tapeWowPhase -= AstraDspMath.TwoPi;
        int tapeOffset = 6615 + (int)(MathF.Sin(_tapeWowPhase) * 28f);
        float tapeDelayed = _tapeBuf[(_tapeWriteIdx - tapeOffset) & (TapeDelaySize - 1)];
        float tapeSat = AstraDspMath.FastTanh((monoIn * drive * 0.65f + tapeDelayed * _params.Bus3TapeFeedback) * 1.6f);
        _tapeBuf[_tapeWriteIdx] = AstraDspMath.FlushDenormal(tapeSat);
        _tapeWriteIdx = (_tapeWriteIdx + 1) & (TapeDelaySize - 1);
        float bus3 = ProcessSpringReverb(tapeSat, AstraDspMath.Clamp(_params.Bus3SpringDecay, 0.1f, 0.94f)) * _params.Bus3Level;

        float dryAbs = MathF.Abs(monoIn);
        _dryChokeEnv = dryAbs > _dryChokeEnv
            ? AstraDspMath.Lerp(_dryChokeEnv, dryAbs, 0.08f)
            : AstraDspMath.Lerp(_dryChokeEnv, dryAbs, 0.0012f);
        float bloomGate = 1f - AstraDspMath.Clamp(_dryChokeEnv * 14f * _params.Bus4ChokeAmount, 0f, 0.96f);
        float fbSample = _fbBuf[(_fbIdx - 487) & (FeedbackDelaySize - 1)];
        float ampIn = monoIn * 0.55f + fbSample * AstraDspMath.Clamp(_params.Bus4FeedbackGain, 0f, 0.95f) * bloomGate + _noiseFloorRng.NextSigned() * 0.0028f;
        _fbLowpassState = AstraDspMath.FlushDenormal(_fbLowpassState + 0.28f * (AstraDspMath.TubeFuzz(ampIn, drive * 1.15f) - _fbLowpassState));
        _fbBuf[_fbIdx] = _fbLowpassState;
        _fbIdx = (_fbIdx + 1) & (FeedbackDelaySize - 1);
        float bus4 = _fbLowpassState * _params.Bus4Level;
        LastFeedbackBloom = MathF.Abs(bus4) * bloomGate;

        float sumL = _highShelfL.Process(_lowShelfL.Process(bus1 + bus2 * 0.9f + bus3 * 1.1f + bus4 * 0.85f));
        float sumR = _highShelfR.Process(_lowShelfR.Process(bus1 + bus2 * 1.1f - bus3 * 1.1f + bus4 * 0.95f));

        float detector = MathF.Max(MathF.Abs(sumL), MathF.Abs(sumR));
        float attackCoeff = 1f - MathF.Exp(-1f / (0.030f * SampleRate));
        float releaseCoeff = 1f - MathF.Exp(-1f / (AstraDspMath.Clamp(_params.GlueReleaseMs, 20f, 600f) * 0.001f * SampleRate));
        _glueEnv = detector > _glueEnv ? _glueEnv + attackCoeff * (detector - _glueEnv) : _glueEnv + releaseCoeff * (detector - _glueEnv);

        float envDb = AstraDspMath.LinearToDb(_glueEnv);
        float gainRedDb = envDb > _params.GlueThresholdDb ? (envDb - _params.GlueThresholdDb) * (1f - 1f / AstraDspMath.Clamp(_params.GlueRatio, 1f, 24f)) : 0f;
        float glueGain = AstraDspMath.DbToLinear(MathF.Max(0f, -_params.GlueThresholdDb * 0.35f) - gainRedDb);
        outL = AstraDspMath.FastTanh(sumL * glueGain);
        outR = AstraDspMath.FastTanh(sumR * glueGain);
    }

    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    private float ProcessSpringReverb(float x, float decay)
    {
        float y1 = _comb1[_c1Idx]; _comb1[_c1Idx] = AstraDspMath.FlushDenormal(x + y1 * decay); if (++_c1Idx >= _comb1.Length) _c1Idx = 0;
        float y2 = _comb2[_c2Idx]; _comb2[_c2Idx] = AstraDspMath.FlushDenormal(x + y2 * (decay * 0.97f)); if (++_c2Idx >= _comb2.Length) _c2Idx = 0;
        float y3 = _comb3[_c3Idx]; _comb3[_c3Idx] = AstraDspMath.FlushDenormal(x + y3 * (decay * 0.94f)); if (++_c3Idx >= _comb3.Length) _c3Idx = 0;
        float y4 = _comb4[_c4Idx]; _comb4[_c4Idx] = AstraDspMath.FlushDenormal(x + y4 * (decay * 0.91f)); if (++_c4Idx >= _comb4.Length) _c4Idx = 0;
        float sum = 0.25f * (y1 + y2 + y3 + y4);
        float apOut1 = _ap1[_ap1Idx] - 0.55f * sum; _ap1[_ap1Idx] = AstraDspMath.FlushDenormal(sum + 0.55f * apOut1); if (++_ap1Idx >= _ap1.Length) _ap1Idx = 0;
        float apOut2 = _ap2[_ap2Idx] - 0.55f * apOut1; _ap2[_ap2Idx] = AstraDspMath.FlushDenormal(apOut1 + 0.55f * apOut2); if (++_ap2Idx >= _ap2.Length) _ap2Idx = 0;
        return apOut2;
    }
}
