using System;
using Godot;

namespace Astra.Net;

/// <summary>
/// Zero-GC stack-only bit-packed writer for ECS replication payloads.
/// </summary>
public ref struct NetBitWriter
{
    private Span<byte> _buf;
    private int _bitPos;

    public NetBitWriter(Span<byte> buffer)
    {
        _buf = buffer;
        _buf.Clear();
        _bitPos = 0;
    }

    public int BitsWritten => _bitPos;
    public int BytesWritten => (_bitPos + 7) >> 3;

    public void WriteBits(uint value, int bitCount)
    {
        if (bitCount <= 0 || bitCount > 32) throw new ArgumentOutOfRangeException(nameof(bitCount));
        for (int i = 0; i < bitCount; i++)
        {
            int byteIdx = _bitPos >> 3;
            int bitIdx = _bitPos & 7;
            if (((value >> i) & 1u) != 0u)
            {
                _buf[byteIdx] |= (byte)(1 << bitIdx);
            }
            _bitPos++;
        }
    }

    public void WriteBool(bool v) => WriteBits(v ? 1u : 0u, 1);

    public void WriteInt(int value, int min, int max)
    {
        uint span = (uint)(max - min);
        int bits = 1;
        while ((1u << bits) - 1u < span && bits < 32) bits++;
        uint clamped = (uint)Math.Clamp(value, min, max) - (uint)min;
        WriteBits(clamped, bits);
    }

    public void WriteUInt32(uint value) => WriteBits(value, 32);

    public void WriteQuantizedFloat(float value, float min, float max, int bits)
    {
        uint maxQ = bits >= 32 ? uint.MaxValue : ((1u << bits) - 1u);
        float norm = Math.Clamp((value - min) / Math.Max(1e-6f, max - min), 0f, 1f);
        uint q = (uint)MathF.Round(norm * maxQ);
        WriteBits(q, bits);
    }

    public void WriteVector3(Vector3 v, float min = -4096f, float max = 4096f, int bitsPerAxis = 18)
    {
        WriteQuantizedFloat(v.X, min, max, bitsPerAxis);
        WriteQuantizedFloat(v.Y, min, max, bitsPerAxis);
        WriteQuantizedFloat(v.Z, min, max, bitsPerAxis);
    }

    public unsafe void WriteQuaternion(Quaternion q)
    {
        uint packed = AstraNetNativeAbi.IsAvailable
            ? AstraNetNativeAbi.QuantizeQuatFn(q.X, q.Y, q.Z, q.W)
            : PackQuatManaged(q);
        WriteBits(packed, 32);
    }

    internal static uint PackQuatManaged(Quaternion q)
    {
        float len = MathF.Sqrt(q.X * q.X + q.Y * q.Y + q.Z * q.Z + q.W * q.W);
        float x = q.X, y = q.Y, z = q.Z, w = q.W;
        if (len > 1e-6f) { float inv = 1f / len; x *= inv; y *= inv; z *= inv; w *= inv; }
        else { x = 0f; y = 0f; z = 0f; w = 1f; }

        Span<float> c = stackalloc float[4] { x, y, z, w };
        int maxIdx = 0;
        float maxAbs = MathF.Abs(c[0]);
        for (int i = 1; i < 4; i++)
        {
            float a = MathF.Abs(c[i]);
            if (a > maxAbs) { maxAbs = a; maxIdx = i; }
        }
        float sign = c[maxIdx] < 0f ? -1f : 1f;
        const float InvSqrt2 = 0.70710678f;

        uint packed = ((uint)maxIdx & 3u) << 30;
        int shift = 20;
        for (int i = 0; i < 4; i++)
        {
            if (i == maxIdx) continue;
            float v = Math.Clamp((c[i] * sign) / InvSqrt2, -1f, 1f);
            uint qv = (uint)MathF.Round((v * 0.5f + 0.5f) * 1023f) & 0x3FFu;
            packed |= (qv << shift);
            shift -= 10;
        }
        return packed;
    }
}

/// <summary>
/// Zero-GC stack-only bit-packed reader for ECS replication payloads.
/// </summary>
public ref struct NetBitReader
{
    private ReadOnlySpan<byte> _buf;
    private int _bitPos;

    public NetBitReader(ReadOnlySpan<byte> buffer)
    {
        _buf = buffer;
        _bitPos = 0;
    }

    public int BitsRead => _bitPos;

    public uint ReadBits(int bitCount)
    {
        if (bitCount <= 0 || bitCount > 32) throw new ArgumentOutOfRangeException(nameof(bitCount));
        uint val = 0;
        for (int i = 0; i < bitCount; i++)
        {
            int byteIdx = _bitPos >> 3;
            int bitIdx = _bitPos & 7;
            if (((_buf[byteIdx] >> bitIdx) & 1) != 0)
            {
                val |= (1u << i);
            }
            _bitPos++;
        }
        return val;
    }

    public bool ReadBool() => ReadBits(1) != 0;

    public int ReadInt(int min, int max)
    {
        uint span = (uint)(max - min);
        int bits = 1;
        while ((1u << bits) - 1u < span && bits < 32) bits++;
        return min + (int)ReadBits(bits);
    }

    public uint ReadUInt32() => ReadBits(32);

    public float ReadQuantizedFloat(float min, float max, int bits)
    {
        uint maxQ = bits >= 32 ? uint.MaxValue : ((1u << bits) - 1u);
        uint q = ReadBits(bits);
        return min + ((float)q / maxQ) * (max - min);
    }

    public Vector3 ReadVector3(float min = -4096f, float max = 4096f, int bitsPerAxis = 18)
    {
        float x = ReadQuantizedFloat(min, max, bitsPerAxis);
        float y = ReadQuantizedFloat(min, max, bitsPerAxis);
        float z = ReadQuantizedFloat(min, max, bitsPerAxis);
        return new Vector3(x, y, z);
    }

    public unsafe Quaternion ReadQuaternion()
    {
        uint packed = ReadBits(32);
        if (AstraNetNativeAbi.IsAvailable)
        {
            float x, y, z, w;
            AstraNetNativeAbi.DequantizeQuatFn(packed, &x, &y, &z, &w);
            return new Quaternion(x, y, z, w);
        }
        return UnpackQuatManaged(packed);
    }

    internal static Quaternion UnpackQuatManaged(uint packed)
    {
        int maxIdx = (int)((packed >> 30) & 3u);
        const float InvSqrt2 = 0.70710678f;
        Span<float> c = stackalloc float[4];
        float sumSq = 0f;
        int shift = 20;
        for (int i = 0; i < 4; i++)
        {
            if (i == maxIdx) continue;
            uint q = (packed >> shift) & 0x3FFu;
            float v = ((float)q / 1023f * 2f - 1f) * InvSqrt2;
            c[i] = v;
            sumSq += v * v;
            shift -= 10;
        }
        c[maxIdx] = MathF.Sqrt(MathF.Max(0f, 1f - sumSq));
        return new Quaternion(c[0], c[1], c[2], c[3]);
    }
}
