#nullable enable
using System;

namespace Astra.Net;

public enum NetChannel : byte
{
    UnreliableSequenced = 0,
    ReliableOrdered = 1,
}

public readonly record struct NetPacket(int PeerId, NetChannel Channel, ReadOnlyMemory<byte> Payload);

/// <summary>
/// Pluggable transport seam for Astra.Net (Godot ENet UDP, EOS P2P, Steam Relay, or in-memory test loop).
/// </summary>
public interface IAstraNetTransport : IDisposable
{
    bool IsServer { get; }
    bool IsConnected { get; }
    int LocalPeerId { get; }

    event Action<int>? PeerConnected;
    event Action<int>? PeerDisconnected;

    bool StartServer(int port, int maxPeers = 32);
    bool Connect(string address, int port);
    void Disconnect();
    void Send(int peerId, NetChannel channel, ReadOnlySpan<byte> data);
    void Broadcast(NetChannel channel, ReadOnlySpan<byte> data, int excludePeerId = -1);
    int Poll(Span<NetPacket> outPackets);
}
