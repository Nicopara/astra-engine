using System;
using System.Collections.Generic;

namespace Astra.Net;

public readonly record struct NetSimProfile(float LatencyMs, float JitterMs, float PacketLossPercent)
{
    public static readonly NetSimProfile None = new(0f, 0f, 0f);
    public static readonly NetSimProfile Broadband = new(35f, 6f, 0.2f);
    public static readonly NetSimProfile PoorWifi = new(95f, 25f, 3.0f);
}

/// <summary>
/// Deterministic packet latency, jitter, and packet-loss simulator.
/// Routes to native C++ astra_net_sim_* when loaded, or uses an identical managed fallback.
/// </summary>
public sealed unsafe class NetSimulator : IDisposable
{
    private readonly long _nativeId;
    private readonly List<(double DeliverMs, byte Channel, byte[] Data)> _managedQueue = new();
    private uint _rng;
    private NetSimProfile _profile;

    public NetSimulator(uint seed = 0x12345678u, bool useNative = true)
    {
        _rng = seed != 0 ? seed : 0xCAFEBABEu;
        // useNative=false forces the managed queue even when the native sim is
        // loaded; tests use it to compare native against the managed fallback.
        _nativeId = (AstraNetNativeAbi.IsAvailable && useNative) ? AstraNetNativeAbi.SimCreateFn(_rng) : 0;
    }

    public void Configure(NetSimProfile profile)
    {
        _profile = new NetSimProfile(
            Math.Max(0f, profile.LatencyMs),
            Math.Max(0f, profile.JitterMs),
            Math.Clamp(profile.PacketLossPercent, 0f, 100f));

        if (_nativeId != 0)
        {
            AstraNetNativeAbi.SimConfigureFn(_nativeId, _profile.LatencyMs, _profile.JitterMs, _profile.PacketLossPercent);
        }
    }

    public bool Enqueue(double nowMs, byte channel, ReadOnlySpan<byte> data)
    {
        if (data.IsEmpty) return false;
        if (_nativeId != 0)
        {
            fixed (byte* pData = data)
            {
                return AstraNetNativeAbi.SimEnqueueFn(_nativeId, nowMs, channel, pData, data.Length) == 1;
            }
        }

        if (_profile.PacketLossPercent > 0f && Next01() * 100f < _profile.PacketLossPercent)
        {
            return false;
        }
        float jitter = _profile.JitterMs > 0f ? (Next01() * 2f - 1f) * _profile.JitterMs : 0f;
        double deliver = nowMs + Math.Max(0.0, _profile.LatencyMs + jitter);
        _managedQueue.Add((deliver, channel, data.ToArray()));
        return true;
    }

    public int Poll(double nowMs, out byte channel, Span<byte> output)
    {
        channel = 0;
        if (_nativeId != 0)
        {
            byte ch = 0;
            fixed (byte* pOut = output)
            {
                int n = AstraNetNativeAbi.SimPollFn(_nativeId, nowMs, &ch, pOut, output.Length);
                channel = ch;
                return n;
            }
        }

        int bestIdx = -1;
        double bestTime = nowMs;
        for (int i = 0; i < _managedQueue.Count; i++)
        {
            if (_managedQueue[i].DeliverMs <= bestTime)
            {
                bestTime = _managedQueue[i].DeliverMs;
                bestIdx = i;
            }
        }
        if (bestIdx < 0) return 0;

        var pkt = _managedQueue[bestIdx];
        _managedQueue.RemoveAt(bestIdx);
        if (pkt.Data.Length > output.Length) return -1;
        channel = pkt.Channel;
        pkt.Data.CopyTo(output);
        return pkt.Data.Length;
    }

    private float Next01()
    {
        uint x = _rng;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        _rng = x != 0 ? x : 0x9E3779B9u;
        return (_rng & 0x00FFFFFFu) / (float)0x01000000u;
    }

    public void Dispose()
    {
        if (_nativeId != 0 && AstraNetNativeAbi.IsAvailable)
        {
            AstraNetNativeAbi.SimDestroyFn(_nativeId);
        }
    }
}
