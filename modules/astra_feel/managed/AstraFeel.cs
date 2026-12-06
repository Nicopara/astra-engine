#nullable enable
using System;
using System.Numerics;

namespace Astra.Feel;

public sealed class AstraFeelCue
{
    public string Name { get; set; } = "DefaultCue";
    public float Trauma { get; set; }
    public float HitstopSec { get; set; }
    public float HitstopTimeScale { get; set; } = 0.05f;
    public float FovKickDeg { get; set; }
    public float RecoilPitchRad { get; set; }
    public float RecoilYawRad { get; set; }
    public float HapticLow { get; set; }
    public float HapticHigh { get; set; }
    public float HapticDurationSec { get; set; }
    public float TriggerResistance { get; set; }
}

public static unsafe class AstraFeelSystem
{
    private static readonly object LockObj = new();
    private static float _trauma;
    private static float _timeAcc;
    private static float _hitstopRem;
    private static float _hitstopScale = 0.05f;
    private static float _slowmoTarget = 1f;
    private static float _slowmoCur = 1f;
    private static float _slowmoBlend = 8f;
    private static float _fovVal, _fovVel, _recPitch, _recPitchVel, _recYaw, _recYawVel;
    private static float _hapLow, _hapHigh, _hapRem, _trigResist;

    public static bool IsNativeAvailable => AstraFeelAbi.IsAvailable;
    public static AstraFeelStepOutput LastOutput { get; private set; }

    public static void Reset()
    {
        if (AstraFeelAbi.IsAvailable) { AstraFeelAbi.ResetStateFn(); LastOutput = default; return; }
        lock (LockObj)
        {
            _trauma = _timeAcc = _hitstopRem = _fovVal = _fovVel = _recPitch = _recPitchVel = _recYaw = _recYawVel = _hapLow = _hapHigh = _hapRem = _trigResist = 0f;
            _hitstopScale = 0.05f;
            _slowmoTarget = _slowmoCur = 1f;
            _slowmoBlend = 8f;
            LastOutput = default;
        }
    }

    public static void AddTrauma(float amount01)
    {
        if (AstraFeelAbi.IsAvailable) { AstraFeelAbi.AddTraumaFn(amount01); return; }
        lock (LockObj) { _trauma = Math.Clamp(_trauma + MathF.Max(0f, amount01), 0f, 1f); }
    }

    public static void TriggerHitstop(float durationSec, float timeScaleDuringHitstop = 0.05f)
    {
        if (AstraFeelAbi.IsAvailable) { AstraFeelAbi.TriggerHitstopFn(durationSec, timeScaleDuringHitstop); return; }
        lock (LockObj)
        {
            if (durationSec > _hitstopRem)
            {
                _hitstopRem = Math.Clamp(durationSec, 0f, 1f);
                _hitstopScale = Math.Clamp(timeScaleDuringHitstop, 0f, 1f);
            }
        }
    }

    public static void SetSlowmo(float targetTimeScale, float blendSpeed = 8f)
    {
        if (AstraFeelAbi.IsAvailable) { AstraFeelAbi.SetSlowmoFn(targetTimeScale, blendSpeed); return; }
        lock (LockObj) { _slowmoTarget = Math.Clamp(targetTimeScale, 0.05f, 2f); _slowmoBlend = MathF.Max(0.5f, blendSpeed); }
    }

    public static void AddFovKick(float deltaDeg)
    {
        if (AstraFeelAbi.IsAvailable) { AstraFeelAbi.AddFovKickFn(deltaDeg); return; }
        lock (LockObj) { _fovVal = Math.Clamp(_fovVal + deltaDeg, -20f, 25f); }
    }

    public static void AddRecoilKick(float pitchRad, float yawRad)
    {
        if (AstraFeelAbi.IsAvailable) { AstraFeelAbi.AddRecoilKickFn(pitchRad, yawRad); return; }
        lock (LockObj) { _recPitch = Math.Clamp(_recPitch + pitchRad, -0.4f, 0.6f); _recYaw = Math.Clamp(_recYaw + yawRad, -0.4f, 0.4f); }
    }

    public static void TriggerHaptic(float lowFreq01, float highFreq01, float durationSec, float triggerResist01 = 0f)
    {
        if (AstraFeelAbi.IsAvailable) { AstraFeelAbi.TriggerHapticFn(lowFreq01, highFreq01, durationSec, triggerResist01); return; }
        lock (LockObj)
        {
            _hapLow = Math.Clamp(lowFreq01, 0f, 1f);
            _hapHigh = Math.Clamp(highFreq01, 0f, 1f);
            _hapRem = MathF.Max(_hapRem, Math.Clamp(durationSec, 0f, 5f));
            _trigResist = Math.Clamp(triggerResist01, 0f, 1f);
        }
    }

    public static void PlayCue(AstraFeelCue cue)
    {
        if (cue.Trauma > 0f) AddTrauma(cue.Trauma);
        if (cue.HitstopSec > 0f) TriggerHitstop(cue.HitstopSec, cue.HitstopTimeScale);
        if (MathF.Abs(cue.FovKickDeg) > 1e-4f) AddFovKick(cue.FovKickDeg);
        if (MathF.Abs(cue.RecoilPitchRad) > 1e-5f || MathF.Abs(cue.RecoilYawRad) > 1e-5f) AddRecoilKick(cue.RecoilPitchRad, cue.RecoilYawRad);
        if (cue.HapticDurationSec > 0f) TriggerHaptic(cue.HapticLow, cue.HapticHigh, cue.HapticDurationSec, cue.TriggerResistance);
    }

    public static AstraFeelStepOutput Step(float unscaledDt)
    {
        if (AstraFeelAbi.IsAvailable)
        {
            AstraFeelStepOutput o = default;
            AstraFeelAbi.StepFn(unscaledDt, &o);
            LastOutput = o;
            return o;
        }

        lock (LockObj)
        {
            float dt = Math.Clamp(unscaledDt, 0f, 0.05f);
            _timeAcc += dt;
            bool inHs = _hitstopRem > 0f;
            if (inHs) _hitstopRem = MathF.Max(0f, _hitstopRem - dt);
            _slowmoCur += (_slowmoTarget - _slowmoCur) * Math.Clamp(dt * _slowmoBlend, 0f, 1f);
            float effScale = inHs ? _hitstopScale : _slowmoCur;

            float shake = _trauma * _trauma;
            _trauma = MathF.Max(0f, _trauma - 1.45f * dt);

            SpringStep(ref _fovVal, ref _fovVel, 180f, 22f, dt);
            SpringStep(ref _recPitch, ref _recPitchVel, 220f, 24f, dt);
            SpringStep(ref _recYaw, ref _recYawVel, 220f, 24f, dt);

            if (_hapRem > 0f) _hapRem = MathF.Max(0f, _hapRem - dt);
            else { _hapLow = 0f; _hapHigh = 0f; }

            var outVal = new AstraFeelStepOutput
            {
                ShakeOffsetX = Noise(_timeAcc, 1.1f) * shake * 0.14f,
                ShakeOffsetY = Noise(_timeAcc, 3.7f) * shake * 0.14f,
                ShakeOffsetZ = Noise(_timeAcc, 7.3f) * shake * 0.08f,
                ShakePitchRad = Noise(_timeAcc, 11.2f) * shake * 0.045f,
                ShakeYawRad = Noise(_timeAcc, 19.4f) * shake * 0.045f,
                ShakeRollRad = Noise(_timeAcc, 29.8f) * shake * 0.065f,
                FovOffsetDeg = _fovVal,
                RecoilPitchRad = _recPitch,
                RecoilYawRad = _recYaw,
                TimeScale = effScale,
                AudioPitchScale = Math.Clamp(0.45f + 0.55f * effScale, 0.35f, 1.5f),
                HapticLowFreq = _hapLow,
                HapticHighFreq = _hapHigh,
                TriggerResistance = _trigResist,
                Trauma01 = _trauma,
                InHitstop = inHs ? 1 : 0,
            };
            LastOutput = outVal;
            return outVal;
        }
    }

    public static int EvalSphereBlastBatch(
        Vector3 origin, float radiusM, float peakImpulse,
        ReadOnlySpan<AstraFeelBlastTarget> targets, Span<AstraFeelBlastImpulse> outImpulses)
    {
        int n = Math.Min(targets.Length, outImpulses.Length);
        if (n <= 0 || radiusM <= 0.01f) return 0;
        if (AstraFeelAbi.IsAvailable)
        {
            fixed (AstraFeelBlastTarget* pt = targets)
            fixed (AstraFeelBlastImpulse* po = outImpulses)
            {
                return AstraFeelAbi.EvalBlastBatchFn(origin.X, origin.Y, origin.Z, radiusM, peakImpulse, pt, po, n);
            }
        }

        int affected = 0;
        for (int i = 0; i < n; i++)
        {
            var delta = new Vector3(targets[i].X - origin.X, targets[i].Y - origin.Y, targets[i].Z - origin.Z);
            float d = delta.Length();
            if (d >= radiusM) { outImpulses[i] = default; continue; }
            float t = 1f - (d / radiusM);
            float falloff = t * t;
            float mag = peakImpulse * falloff;
            Vector3 dir = d > 1e-4f ? delta / d : Vector3.UnitY;
            outImpulses[i] = new AstraFeelBlastImpulse { Ix = dir.X * mag, Iy = dir.Y * mag, Iz = dir.Z * mag, Falloff01 = falloff };
            affected++;
        }
        return affected;
    }

    private static void SpringStep(ref float val, ref float vel, float stiffness, float damping, float dt)
    {
        float accel = -stiffness * val - damping * vel;
        vel += accel * dt;
        val += vel * dt;
    }

    private static float Noise(float t, float seed)
        => MathF.Sin(t * 23.17f + seed) * 0.55f + MathF.Sin(t * 47.83f + seed * 1.7f) * 0.30f + MathF.Cos(t * 91.1f + seed * 0.3f) * 0.15f;
}
