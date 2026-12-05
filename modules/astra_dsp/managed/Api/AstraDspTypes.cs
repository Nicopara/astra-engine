using System;
using System.Runtime.InteropServices;

namespace Astra.Dsp;

public enum AstraWeaponClass
{
    Pistol = 0,
    Smg = 1,
    Shotgun = 2,
    HydroLauncher = 3
}

public enum AstraMusicalScale
{
    Major7 = 0,
    Major9 = 1,
    Pentatonic = 2,
    Lydian = 3,
    Minor7 = 4
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraBubbleGunParams
{
    public int WeaponClass;
    public int Scale;
    public int RootMidiNote;
    public int RandomizeScaleNote;
    public float TransientLevel;
    public float TransientPunch;
    public float BodyLevel;
    public float BubbleSweepRatio;
    public float TailLevel;
    public int EnableDualDetunedSine;
    public float DualDetuneCents;
    public float SubNoiseRingMod;

    public static AstraBubbleGunParams Default => new()
    {
        WeaponClass = (int)AstraWeaponClass.Smg,
        Scale = (int)AstraMusicalScale.Major9,
        RootMidiNote = 60,
        RandomizeScaleNote = 0,
        TransientLevel = 0.85f,
        TransientPunch = 0.65f,
        BodyLevel = 0.95f,
        BubbleSweepRatio = 2.15f,
        TailLevel = 0.65f,
        EnableDualDetunedSine = 0,
        DualDetuneCents = 14f,
        SubNoiseRingMod = 0.15f,
    };
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraDoomRigParams
{
    public float InputDrive;
    public float Bus1Level;
    public float Bus1BitDepth;
    public int Bus1Downsample;
    public float Bus2Level;
    public float Bus2PhaserRateHz;
    public float Bus2SidechainDuck;
    public float Bus3Level;
    public float Bus3TapeFeedback;
    public float Bus3SpringDecay;
    public float Bus4Level;
    public float Bus4FeedbackGain;
    public float Bus4ChokeAmount;
    public float SmileyEqAmount;
    public float GlueThresholdDb;
    public float GlueRatio;
    public float GlueReleaseMs;

    public static AstraDoomRigParams Default => new()
    {
        InputDrive = 6.5f,
        Bus1Level = 0.85f,
        Bus1BitDepth = 6.0f,
        Bus1Downsample = 3,
        Bus2Level = 0.65f,
        Bus2PhaserRateHz = 1.15f,
        Bus2SidechainDuck = 0.85f,
        Bus3Level = 0.55f,
        Bus3TapeFeedback = 0.42f,
        Bus3SpringDecay = 0.72f,
        Bus4Level = 0.60f,
        Bus4FeedbackGain = 0.74f,
        Bus4ChokeAmount = 0.90f,
        SmileyEqAmount = 0.75f,
        GlueThresholdDb = -16f,
        GlueRatio = 16f,
        GlueReleaseMs = 120f,
    };
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraToneFilterParams
{
    public int RootMidiNote;
    public float QFactor;
    public float ClipPreGain;
    public float ClipHardness;
    public float BandPeakDecay;

    public static AstraToneFilterParams Default => new()
    {
        RootMidiNote = 36,
        QFactor = 36f,
        ClipPreGain = 11.5f,
        ClipHardness = 0.82f,
        BandPeakDecay = 0.996f,
    };
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraDspRenderStats
{
    public float PeakL;
    public float PeakR;
    public float TransientPeak;
    public float FeedbackBloom;
    public double RenderUs;
}
