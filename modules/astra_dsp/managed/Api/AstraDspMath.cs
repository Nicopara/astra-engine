using System;
using System.Runtime.CompilerServices;

namespace Astra.Dsp;

public static class AstraDspMath
{
    public const float TwoPi = MathF.PI * 2f;

    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    public static float Clamp(float x, float min, float max) => x < min ? min : (x > max ? max : x);

    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    public static float Lerp(float a, float b, float t) => a + (b - a) * t;

    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    public static float MidiToHz(float midiNote) => 440f * MathF.Pow(2f, (midiNote - 69f) / 12f);

    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    public static float DbToLinear(float db) => MathF.Pow(10f, db * 0.05f);

    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    public static float LinearToDb(float lin) => 20f * MathF.Log10(MathF.Max(lin, 1e-6f));

    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    public static float FastTanh(float x)
    {
        if (x < -3f) return -1f;
        if (x > 3f) return 1f;
        float x2 = x * x;
        return x * (27f + x2) / (27f + 9f * x2);
    }

    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    public static float TubeFuzz(float x, float drive)
    {
        float driven = x * drive;
        float bias = 0.14f * MathF.Min(drive * 0.1f, 1f);
        float shaped = FastTanh(driven + bias) - FastTanh(bias);
        return Clamp(shaped, -1f, 1f);
    }

    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    public static float HybridClip(float x, float hardness)
        => Lerp(FastTanh(x), Clamp(x, -1f, 1f), Clamp(hardness, 0f, 1f));

    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    public static float FlushDenormal(float x) => MathF.Abs(x) < 1e-20f ? 0f : x;

    public static void ComputeBandpassBiquad(
        float sampleRate, float freqHz, float q,
        out float b0, out float b2, out float a1, out float a2)
    {
        float nyquist = sampleRate * 0.48f;
        float f = Clamp(freqHz, 20f, nyquist);
        float safeQ = MathF.Max(q, 0.5f);
        float w0 = TwoPi * f / sampleRate;
        float cosW0 = MathF.Cos(w0);
        float alpha = MathF.Sin(w0) / (2f * safeQ);
        float invA0 = 1f / (1f + alpha);
        b0 = alpha * invA0;
        b2 = -alpha * invA0;
        a1 = (-2f * cosW0) * invA0;
        a2 = (1f - alpha) * invA0;
    }

    public static void ComputeLowShelf(
        float sampleRate, float freqHz, float gainDb, float slope,
        out float b0, out float b1, out float b2, out float a1, out float a2)
    {
        float a = MathF.Pow(10f, gainDb / 40f);
        float w0 = TwoPi * Clamp(freqHz, 20f, sampleRate * 0.45f) / sampleRate;
        float cosW0 = MathF.Cos(w0);
        float alpha = MathF.Sin(w0) * 0.5f * MathF.Sqrt((a + 1f / a) * (1f / slope - 1f) + 2f);
        float twoSqrtAAlpha = 2f * MathF.Sqrt(a) * alpha;
        float invA0 = 1f / ((a + 1f) + (a - 1f) * cosW0 + twoSqrtAAlpha);
        b0 = (a * ((a + 1f) - (a - 1f) * cosW0 + twoSqrtAAlpha)) * invA0;
        b1 = (2f * a * ((a - 1f) - (a + 1f) * cosW0)) * invA0;
        b2 = (a * ((a + 1f) - (a - 1f) * cosW0 - twoSqrtAAlpha)) * invA0;
        a1 = (-2f * ((a - 1f) + (a + 1f) * cosW0)) * invA0;
        a2 = ((a + 1f) + (a - 1f) * cosW0 - twoSqrtAAlpha) * invA0;
    }

    public static void ComputeHighShelf(
        float sampleRate, float freqHz, float gainDb, float slope,
        out float b0, out float b1, out float b2, out float a1, out float a2)
    {
        float a = MathF.Pow(10f, gainDb / 40f);
        float w0 = TwoPi * Clamp(freqHz, 20f, sampleRate * 0.45f) / sampleRate;
        float cosW0 = MathF.Cos(w0);
        float alpha = MathF.Sin(w0) * 0.5f * MathF.Sqrt((a + 1f / a) * (1f / slope - 1f) + 2f);
        float twoSqrtAAlpha = 2f * MathF.Sqrt(a) * alpha;
        float invA0 = 1f / ((a + 1f) - (a - 1f) * cosW0 + twoSqrtAAlpha);
        b0 = (a * ((a + 1f) + (a - 1f) * cosW0 + twoSqrtAAlpha)) * invA0;
        b1 = (-2f * a * ((a - 1f) + (a + 1f) * cosW0)) * invA0;
        b2 = (a * ((a + 1f) + (a - 1f) * cosW0 - twoSqrtAAlpha)) * invA0;
        a1 = (2f * ((a - 1f) - (a + 1f) * cosW0)) * invA0;
        a2 = ((a + 1f) - (a - 1f) * cosW0 - twoSqrtAAlpha) * invA0;
    }
}

internal struct AstraBiquad
{
    public float B0, B1, B2, A1, A2;
    private float _z1, _z2;

    public void Reset() { _z1 = 0f; _z2 = 0f; }

    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    public float Process(float x)
    {
        float y = B0 * x + _z1;
        _z1 = AstraDspMath.FlushDenormal(B1 * x - A1 * y + _z2);
        _z2 = AstraDspMath.FlushDenormal(B2 * x - A2 * y);
        return y;
    }
}

internal struct AstraFastRng
{
    private uint _state;
    public AstraFastRng(uint seed = 0xA341316Cu) => _state = seed == 0 ? 0xA341316Cu : seed;

    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    public uint NextUInt()
    {
        uint x = _state;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        _state = x;
        return x;
    }

    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    public float NextFloat01() => (NextUInt() & 0x00FFFFFFu) * (1f / 16777216f);

    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    public float NextSigned() => NextFloat01() * 2f - 1f;
}
