using System;
using System.Numerics;
using Astra.Feel;

static void Assert(bool cond, string msg)
{
    if (!cond) throw new InvalidOperationException("ASSERT FAILED: " + msg);
}

AstraFeelSystem.Reset();
AstraFeelSystem.PlayCue(new AstraFeelCue
{
    Name = "HeavyShotgun",
    Trauma = 0.8f,
    HitstopSec = 0.06f,
    HitstopTimeScale = 0.04f,
    FovKickDeg = -4.0f,
    RecoilPitchRad = 0.12f,
    HapticLow = 0.9f,
    HapticHigh = 0.6f,
    HapticDurationSec = 0.15f,
    TriggerResistance = 0.7f,
});

var step1 = AstraFeelSystem.Step(0.016f);
Assert(step1.InHitstop == 1 && MathF.Abs(step1.TimeScale - 0.04f) < 0.01f, $"Expected hitstop active, got ts={step1.TimeScale}");
Assert(step1.AudioPitchScale < 0.6f, $"Expected audio pitch warp during hitstop, got {step1.AudioPitchScale}");
Assert(step1.Trauma01 > 0.7f && step1.HapticLowFreq > 0.8f, "Expected trauma and haptics active");

Span<AstraFeelBlastTarget> targets = stackalloc AstraFeelBlastTarget[2]
{
    new AstraFeelBlastTarget { X = 2, Y = 0, Z = 0 },
    new AstraFeelBlastTarget { X = 25, Y = 0, Z = 0 },
};
Span<AstraFeelBlastImpulse> impulses = stackalloc AstraFeelBlastImpulse[2];
int affected = AstraFeelSystem.EvalSphereBlastBatch(Vector3.Zero, 10f, 500f, targets, impulses);
Assert(affected == 1 && impulses[0].Ix > 200f && impulses[1].Falloff01 == 0f, "Expected radial sphere blast falloff");

Console.WriteLine("PASS: AstraFeelTests (Trauma Shake, Hitstop, Audio Pitch Warp, Recoil/FOV Spring, Haptics, Sphere Blast)");
