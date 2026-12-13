using System;
using System.Collections.Generic;

namespace Astra.Net;

/// <summary>
/// XOR-RLE delta codec matching astra_net_abi.cpp bit-for-bit, routing to native C++ when loaded.
/// </summary>
public static unsafe class NetDeltaCodec
{
    public static int Encode(ReadOnlySpan<byte> baseline, ReadOnlySpan<byte> current, Span<byte> output)
    {
        if (AstraNetNativeAbi.IsAvailable)
        {
            fixed (byte* pBase = baseline)
            fixed (byte* pCur = current)
            fixed (byte* pOut = output)
            {
                return AstraNetNativeAbi.DeltaEncodeFn(pBase, pCur, current.Length, pOut, output.Length);
            }
        }
        return EncodeManaged(baseline, current, output);
    }

    public static int Decode(ReadOnlySpan<byte> baseline, ReadOnlySpan<byte> delta, Span<byte> output)
    {
        if (AstraNetNativeAbi.IsAvailable)
        {
            fixed (byte* pBase = baseline)
            fixed (byte* pDel = delta)
            fixed (byte* pOut = output)
            {
                return AstraNetNativeAbi.DeltaDecodeFn(pBase, baseline.Length, pDel, delta.Length, pOut, output.Length);
            }
        }
        return DecodeManaged(baseline, delta, output);
    }

    internal static int EncodeManaged(ReadOnlySpan<byte> baseline, ReadOnlySpan<byte> current, Span<byte> output)
    {
        int len = current.Length;
        int inPos = 0;
        int outPos = 0;
        while (inPos < len)
        {
            byte xr = inPos < baseline.Length ? (byte)(current[inPos] ^ baseline[inPos]) : current[inPos];
            if (xr == 0)
            {
                int run = 1;
                while (inPos + run < len && run < 128)
                {
                    byte nextXr = (inPos + run) < baseline.Length
                        ? (byte)(current[inPos + run] ^ baseline[inPos + run])
                        : current[inPos + run];
                    if (nextXr != 0) break;
                    run++;
                }
                if (outPos + 1 > output.Length) return -1;
                output[outPos++] = (byte)(run - 1);
                inPos += run;
            }
            else
            {
                int lit = 1;
                while (inPos + lit < len && lit < 128)
                {
                    byte nextXr = (inPos + lit) < baseline.Length
                        ? (byte)(current[inPos + lit] ^ baseline[inPos + lit])
                        : current[inPos + lit];
                    if (nextXr == 0)
                    {
                        if (inPos + lit + 1 < len)
                        {
                            byte z2 = (inPos + lit + 1) < baseline.Length
                                ? (byte)(current[inPos + lit + 1] ^ baseline[inPos + lit + 1])
                                : current[inPos + lit + 1];
                            if (z2 == 0) break;
                        }
                        else
                        {
                            break;
                        }
                    }
                    lit++;
                }
                if (outPos + 1 + lit > output.Length) return -1;
                output[outPos++] = (byte)(128 + (lit - 1));
                for (int k = 0; k < lit; k++)
                {
                    output[outPos++] = (inPos + k) < baseline.Length
                        ? (byte)(current[inPos + k] ^ baseline[inPos + k])
                        : current[inPos + k];
                }
                inPos += lit;
            }
        }
        return outPos;
    }

    internal static int DecodeManaged(ReadOnlySpan<byte> baseline, ReadOnlySpan<byte> delta, Span<byte> output)
    {
        int dPos = 0;
        int outPos = 0;
        while (dPos < delta.Length)
        {
            byte tag = delta[dPos++];
            if (tag < 128)
            {
                int run = tag + 1;
                if (outPos + run > output.Length) return -1;
                for (int k = 0; k < run; k++)
                {
                    output[outPos + k] = (outPos + k) < baseline.Length ? baseline[outPos + k] : (byte)0;
                }
                outPos += run;
            }
            else
            {
                int lit = (tag - 128) + 1;
                if (dPos + lit > delta.Length || outPos + lit > output.Length) return -1;
                for (int k = 0; k < lit; k++)
                {
                    byte b = (outPos + k) < baseline.Length ? baseline[outPos + k] : (byte)0;
                    output[outPos + k] = (byte)(b ^ delta[dPos + k]);
                }
                dPos += lit;
                outPos += lit;
            }
        }
        return outPos;
    }
}

/// <summary>
/// Circular per-peer snapshot baseline ring with ack-based eviction.
/// </summary>
public sealed class SnapshotBaselineRing
{
    private readonly int _capacity;
    private readonly List<(uint Tick, byte[] Data)> _entries = new();

    public uint LastAckedTick { get; private set; }

    public SnapshotBaselineRing(int capacity = 32)
    {
        _capacity = Math.Max(4, capacity);
    }

    public void Store(uint tick, ReadOnlySpan<byte> snapshot)
    {
        if (_entries.Count >= _capacity)
        {
            _entries.RemoveAt(0);
        }
        _entries.Add((tick, snapshot.ToArray()));
    }

    public bool TryGet(uint tick, out byte[] data)
    {
        for (int i = _entries.Count - 1; i >= 0; i--)
        {
            if (_entries[i].Tick == tick)
            {
                data = _entries[i].Data;
                return true;
            }
        }
        data = Array.Empty<byte>();
        return false;
    }

    public void Acknowledge(uint ackTick)
    {
        if (ackTick > LastAckedTick)
        {
            LastAckedTick = ackTick;
        }
        _entries.RemoveAll(e => e.Tick < ackTick);
    }
}
