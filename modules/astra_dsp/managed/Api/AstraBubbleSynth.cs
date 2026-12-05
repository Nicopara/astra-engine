using System;
using System.Runtime.CompilerServices;

namespace Astra.Dsp;

public sealed unsafe class AstraBubbleSynth : IDisposable
{
    private const int MaxVoices = 16;
    private const int ShimmerDelayLength = 4096;

    private static readonly int[] ScaleMajor7 = { 0, 4, 7, 11, 12, 16 };
    private static readonly int[] ScaleMajor9 = { 0, 2, 4, 7, 11, 14 };
    private static readonly int[] ScalePentatonic = { 0, 2, 4, 7, 9, 12 };
    private static readonly int[] ScaleLydian = { 0, 2, 4, 6, 7, 11 };
    private static readonly int[] ScaleMinor7 = { 0, 3, 7, 10, 12, 15 };

    private struct BubbleVoice
    {
        public bool Active;
        public float Time, Duration, Velocity;
        public float ClickPhase, ChimePhase, ClickFreq, ChimeFreq, TransientDecay;
        public float SubPhaseA, SubPhaseB, SubStartHz, SubEndHz, SubDecay;
        public float BloopPhase, BloopStartHz, BloopEndHz, BloopDecay;
        public float FizzDecay, MicroPopPhase, MicroPopFreq, MicroPopEnv, Pan;
        public float HpPrevIn, HpPrevOut;
    }

    private void* _native;
    private AstraBubbleGunParams _params = AstraBubbleGunParams.Default;

    private readonly BubbleVoice[] _voices;
    private readonly float[] _shimmerL;
    private readonly float[] _shimmerR;
    private int _shimmerIdx;
    private int _nextVoiceSlot;
    private int _scaleStep;
    private AstraFastRng _rng = new(0x41E0B0B1u);

    public bool IsNativeBacked => _native != null;
    public float SampleRate { get; private set; }
    internal void* NativeHandle => _native;

    public AstraBubbleGunParams Parameters
    {
        get => _params;
        set
        {
            _params = value;
            if (_native != null)
            {
                AstraBubbleGunParams p = value;
                AstraDspNativeAbi.SynthSetParamsFn(_native, &p);
            }
        }
    }

    public AstraBubbleSynth(float sampleRate = 44100f)
    {
        SampleRate = MathF.Max(8000f, sampleRate);
        if (AstraDspNativeAbi.IsAvailable)
        {
            _native = AstraDspNativeAbi.SynthCreateFn(SampleRate);
            return;
        }
        _voices = new BubbleVoice[MaxVoices];
        _shimmerL = new float[ShimmerDelayLength];
        _shimmerR = new float[ShimmerDelayLength];
    }

    ~AstraBubbleSynth() => ReleaseNative();

    public void Dispose()
    {
        ReleaseNative();
        GC.SuppressFinalize(this);
    }

    private void ReleaseNative()
    {
        if (_native != null)
        {
            AstraDspNativeAbi.SynthDestroyFn(_native);
            _native = null;
        }
    }

    public void SetSampleRate(float sampleRate)
    {
        SampleRate = MathF.Max(8000f, sampleRate);
        if (_native != null) AstraDspNativeAbi.SynthSetSrFn(_native, SampleRate);
    }

    public void Reset()
    {
        if (_native != null)
        {
            AstraDspNativeAbi.SynthResetFn(_native);
            return;
        }
        Array.Clear(_voices);
        Array.Clear(_shimmerL);
        Array.Clear(_shimmerR);
        _shimmerIdx = 0;
        _scaleStep = 0;
    }

    public float TriggerShot(float velocity = 1.0f, AstraWeaponClass? overrideClass = null)
    {
        if (_native != null)
            return AstraDspNativeAbi.SynthTriggerFn(_native, velocity, overrideClass.HasValue ? (int)overrideClass.Value : -1);

        AstraWeaponClass weapon = overrideClass ?? (AstraWeaponClass)_params.WeaponClass;
        int[] intervals = (AstraMusicalScale)_params.Scale switch
        {
            AstraMusicalScale.Major7 => ScaleMajor7,
            AstraMusicalScale.Pentatonic => ScalePentatonic,
            AstraMusicalScale.Lydian => ScaleLydian,
            AstraMusicalScale.Minor7 => ScaleMinor7,
            _ => ScaleMajor9,
        };

        int idx = _params.RandomizeScaleNote != 0
            ? (int)(_rng.NextUInt() % (uint)intervals.Length)
            : (_scaleStep++ % intervals.Length);

        float midiNote = _params.RootMidiNote + intervals[idx];
        float octaveOffset = weapon switch
        {
            AstraWeaponClass.Pistol => 12f,
            AstraWeaponClass.Shotgun => -12f,
            AstraWeaponClass.HydroLauncher => -19f,
            _ => 0f,
        };

        float baseBloopHz = AstraDspMath.MidiToHz(midiNote + octaveOffset);
        float sweep = AstraDspMath.Clamp(_params.BubbleSweepRatio, 1.2f, 3.5f);

        ref BubbleVoice v = ref _voices[_nextVoiceSlot];
        _nextVoiceSlot = (_nextVoiceSlot + 1) % MaxVoices;
        v = default;
        v.Active = true;
        v.Velocity = AstraDspMath.Clamp(velocity, 0.1f, 1.5f);
        v.Pan = _rng.NextSigned() * 0.25f;

        switch (weapon)
        {
            case AstraWeaponClass.Pistol:
                v.Duration = 0.24f;
                v.ClickFreq = 4600f + _rng.NextSigned() * 350f;
                v.ChimeFreq = baseBloopHz * 4f;
                v.TransientDecay = 0.011f;
                v.SubStartHz = 210f; v.SubEndHz = 62f; v.SubDecay = 0.048f;
                v.BloopStartHz = baseBloopHz; v.BloopEndHz = baseBloopHz * sweep; v.BloopDecay = 0.055f;
                v.FizzDecay = 0.09f;
                break;
            case AstraWeaponClass.Shotgun:
                v.Duration = 0.48f;
                v.ClickFreq = 2900f + _rng.NextSigned() * 200f;
                v.ChimeFreq = AstraDspMath.MidiToHz(midiNote + 12f) * 2f;
                v.TransientDecay = 0.018f;
                v.SubStartHz = 160f; v.SubEndHz = 42f; v.SubDecay = 0.12f;
                v.BloopStartHz = baseBloopHz * 0.85f; v.BloopEndHz = baseBloopHz * sweep * 1.15f; v.BloopDecay = 0.14f;
                v.FizzDecay = 0.26f;
                break;
            case AstraWeaponClass.HydroLauncher:
                v.Duration = 0.65f;
                v.ClickFreq = 2200f + _rng.NextSigned() * 180f;
                v.ChimeFreq = AstraDspMath.MidiToHz(midiNote + 12f) * 3f;
                v.TransientDecay = 0.022f;
                v.SubStartHz = 140f; v.SubEndHz = 38f; v.SubDecay = 0.18f;
                v.BloopStartHz = baseBloopHz * 0.75f; v.BloopEndHz = baseBloopHz * sweep * 1.3f; v.BloopDecay = 0.22f;
                v.FizzDecay = 0.38f;
                break;
            default:
                v.Duration = 0.22f;
                v.ClickFreq = 3800f + _rng.NextSigned() * 300f;
                v.ChimeFreq = baseBloopHz * 3f;
                v.TransientDecay = 0.010f;
                v.SubStartHz = 185f; v.SubEndHz = 52f; v.SubDecay = 0.055f;
                v.BloopStartHz = baseBloopHz; v.BloopEndHz = baseBloopHz * sweep; v.BloopDecay = 0.065f;
                v.FizzDecay = 0.11f;
                break;
        }
        return midiNote;
    }

    public void RenderStereo(Span<float> interleavedLr, out float transientPeak)
    {
        int frames = interleavedLr.Length / 2;
        if (frames <= 0) { transientPeak = 0f; return; }
        if (_native != null)
        {
            float tp = 0f;
            fixed (float* p = interleavedLr)
                AstraDspNativeAbi.SynthRenderFn(_native, p, frames, &tp);
            transientPeak = tp;
            return;
        }

        float peak = 0f;
        for (int i = 0; i < frames; i++)
        {
            ProcessSampleManaged(out float l, out float r, out float tr);
            interleavedLr[i * 2 + 0] = l;
            interleavedLr[i * 2 + 1] = r;
            if (tr > peak) peak = tr;
        }
        transientPeak = peak;
    }

    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    internal void ProcessSampleManaged(out float outL, out float outR, out float transientOut)
    {
        float dt = 1f / SampleRate;
        float sumL = 0f, sumR = 0f, fizzSendL = 0f, fizzSendR = 0f, transientSum = 0f;
        float detuneRatio = MathF.Pow(2f, _params.DualDetuneCents / 1200f);
        float hpCoeff = MathF.Exp(-AstraDspMath.TwoPi * 40f / SampleRate);

        for (int i = 0; i < MaxVoices; i++)
        {
            ref BubbleVoice v = ref _voices[i];
            if (!v.Active) continue;
            float t = v.Time;
            v.Time += dt;
            if (v.Time >= v.Duration) { v.Active = false; continue; }

            float transEnv = MathF.Exp(-t / v.TransientDecay);
            float punchBoost = 1f + _params.TransientPunch * 2.2f * MathF.Exp(-t / 0.0025f);
            v.ClickPhase += AstraDspMath.TwoPi * v.ClickFreq * dt;
            v.ChimePhase += AstraDspMath.TwoPi * v.ChimeFreq * dt;
            float layer1 = (MathF.Sin(v.ClickPhase) * 0.55f + MathF.Sin(v.ChimePhase) * 0.30f + _rng.NextSigned() * 0.45f)
                * transEnv * punchBoost * _params.TransientLevel;
            transientSum += MathF.Abs(layer1);

            float subEnv = MathF.Exp(-t / v.SubDecay);
            float subHz = v.SubEndHz + (v.SubStartHz - v.SubEndHz) * MathF.Exp(-t / (v.SubDecay * 0.35f));
            v.SubPhaseA += AstraDspMath.TwoPi * subHz * dt;
            float subWave = MathF.Sin(v.SubPhaseA);
            if (_params.EnableDualDetunedSine != 0)
            {
                v.SubPhaseB += AstraDspMath.TwoPi * (subHz * detuneRatio) * dt;
                subWave = 0.58f * subWave + 0.58f * MathF.Sin(v.SubPhaseB);
            }
            if (_params.SubNoiseRingMod > 0.001f)
                subWave += _rng.NextSigned() * subWave * _params.SubNoiseRingMod * 0.45f;

            float bloopEnv = MathF.Exp(-t / v.BloopDecay) * (1f - MathF.Exp(-t / 0.003f));
            float bloopProg = 1f - MathF.Exp(-t / (v.BloopDecay * 0.55f));
            float bloopHz = AstraDspMath.Lerp(v.BloopStartHz, v.BloopEndHz, bloopProg);
            v.BloopPhase += AstraDspMath.TwoPi * bloopHz * dt;
            float bloopWave = MathF.Sin(v.BloopPhase) + 0.18f * MathF.Sin(v.BloopPhase * 2f);

            float layer2 = (subWave * subEnv * 0.72f + bloopWave * bloopEnv * 0.68f) * _params.BodyLevel;
            float hpOut = hpCoeff * (v.HpPrevOut + layer2 - v.HpPrevIn);
            v.HpPrevIn = layer2;
            v.HpPrevOut = AstraDspMath.FlushDenormal(hpOut);
            layer2 = hpOut;

            float fizzEnv = MathF.Exp(-t / v.FizzDecay) * (1f - MathF.Exp(-t / 0.008f));
            float fizzL = (_rng.NextSigned() - _rng.NextSigned()) * 0.35f * fizzEnv;
            float fizzR = (_rng.NextSigned() - _rng.NextSigned()) * 0.35f * fizzEnv;

            if (v.MicroPopEnv < 0.02f && _rng.NextFloat01() < 0.0022f * fizzEnv)
            {
                v.MicroPopEnv = 0.6f * fizzEnv;
                v.MicroPopFreq = v.BloopEndHz * (1.2f + _rng.NextFloat01() * 1.8f);
                v.MicroPopPhase = 0f;
            }
            if (v.MicroPopEnv > 0.001f)
            {
                v.MicroPopFreq *= 1f + 4.5f * dt;
                v.MicroPopPhase += AstraDspMath.TwoPi * v.MicroPopFreq * dt;
                float mp = MathF.Sin(v.MicroPopPhase) * v.MicroPopEnv;
                fizzL += mp * 0.5f; fizzR -= mp * 0.5f;
                v.MicroPopEnv *= 0.992f;
            }

            float tailScale = _params.TailLevel * v.Velocity;
            fizzSendL += fizzL * tailScale;
            fizzSendR += fizzR * tailScale;
            float core = (layer1 + layer2) * v.Velocity;
            float panL = MathF.Cos((v.Pan + 1f) * MathF.PI * 0.25f);
            float panR = MathF.Sin((v.Pan + 1f) * MathF.PI * 0.25f);
            sumL += core * panL + fizzL * tailScale;
            sumR += core * panR + fizzR * tailScale;
        }

        int tapL = (_shimmerIdx - 1103) & (ShimmerDelayLength - 1);
        int tapR = (_shimmerIdx - 1619) & (ShimmerDelayLength - 1);
        float wetL = _shimmerL[tapL];
        float wetR = _shimmerR[tapR];
        _shimmerL[_shimmerIdx] = AstraDspMath.FlushDenormal(fizzSendL + wetR * 0.32f);
        _shimmerR[_shimmerIdx] = AstraDspMath.FlushDenormal(fizzSendR + wetL * 0.32f);
        _shimmerIdx = (_shimmerIdx + 1) & (ShimmerDelayLength - 1);

        outL = sumL + wetL * 0.45f;
        outR = sumR + wetR * 0.45f;
        transientOut = transientSum;
    }
}
