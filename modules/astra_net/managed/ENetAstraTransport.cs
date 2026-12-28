#nullable enable
using System;
using Godot;

namespace Astra.Net;

/// <summary>
/// Built-in Godot ENet UDP implementation of <see cref="IAstraNetTransport"/>.
/// Must be driven from a single thread (matching Godot <c>SceneMultiplayer</c> / <see cref="Poll"/>).
/// </summary>
public sealed class ENetAstraTransport : IAstraNetTransport
{
    /// <summary>Maximum peer count supported by ENet (<c>ENET_PROTOCOL_MAXIMUM_PEER_ID</c>).</summary>
    public const int MaxPeers = 4095;

    private ENetMultiplayerPeer? _peer;

    public bool IsServer { get; private set; }
    public bool IsConnected => _peer != null && _peer.GetConnectionStatus() == MultiplayerPeer.ConnectionStatus.Connected;
    public int LocalPeerId => _peer != null ? _peer.GetUniqueId() : 0;

    public event Action<int>? PeerConnected;
    public event Action<int>? PeerDisconnected;

    internal static int ClampMaxPeers(int maxPeers) => Math.Clamp(maxPeers, 2, MaxPeers);

    public bool StartServer(int port, int maxPeers = 32)
    {
        Disconnect();
        var peer = new ENetMultiplayerPeer();
        if (peer.CreateServer(port, ClampMaxPeers(maxPeers)) != Error.Ok)
        {
            return false;
        }
        peer.PeerConnected += id => PeerConnected?.Invoke((int)id);
        peer.PeerDisconnected += id => PeerDisconnected?.Invoke((int)id);
        _peer = peer;
        IsServer = true;
        return true;
    }

    public bool Connect(string address, int port)
    {
        Disconnect();
        var peer = new ENetMultiplayerPeer();
        if (peer.CreateClient(address, port) != Error.Ok)
        {
            return false;
        }
        peer.PeerConnected += id => PeerConnected?.Invoke((int)id);
        peer.PeerDisconnected += id => PeerDisconnected?.Invoke((int)id);
        _peer = peer;
        IsServer = false;
        return true;
    }

    public void Disconnect()
    {
        if (_peer != null)
        {
            _peer.Close();
            _peer = null;
        }
        IsServer = false;
    }

    /// <summary>
    /// Enables or disables the opt-in off-thread ENet I/O pump on the active <see cref="ENetMultiplayerPeer"/>.
    /// Uses dynamic <see cref="GodotObject.Call"/> so it remains compatible before GodotSharp glue regeneration.
    /// </summary>
    public bool TrySetIoPumpEnabled(bool enabled, int hz = 240)
    {
        if (_peer == null || !_peer.HasMethod("set_io_pump_enabled"))
        {
            return false;
        }
        _peer.Call("set_io_pump_enabled", enabled, hz);
        return true;
    }

    public void Send(int peerId, NetChannel channel, ReadOnlySpan<byte> data)
    {
        SendPacket(peerId, channel, data);
    }

    public void Broadcast(NetChannel channel, ReadOnlySpan<byte> data, int excludePeerId = -1)
    {
        SendPacket(excludePeerId > 0 ? -excludePeerId : 0, channel, data);
    }

    private void SendPacket(int targetPeer, NetChannel channel, ReadOnlySpan<byte> data)
    {
        if (_peer == null) return;
        _peer.SetTargetPeer(targetPeer);
        _peer.TransferChannel = (int)channel;
        _peer.TransferMode = channel == NetChannel.ReliableOrdered
            ? MultiplayerPeer.TransferModeEnum.Reliable
            : MultiplayerPeer.TransferModeEnum.UnreliableOrdered;
        // PutPacket(ReadOnlySpan<byte>) avoids per-send byte[] heap allocation.
        _peer.PutPacket(data);
    }

    public int Poll(Span<NetPacket> outPackets)
    {
        if (_peer == null) return 0;
        _peer.Poll();
        int count = 0;
        while (count < outPackets.Length && _peer.GetAvailablePacketCount() > 0)
        {
            int fromPeer = _peer.GetPacketPeer();
            byte[] bytes = _peer.GetPacket();
            var ch = _peer.GetPacketChannel() == (int)NetChannel.ReliableOrdered
                ? NetChannel.ReliableOrdered
                : NetChannel.UnreliableSequenced;
            outPackets[count++] = new NetPacket(fromPeer, ch, bytes);
        }
        return count;
    }

    public void Dispose() => Disconnect();
}
