using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Threading.Channels;

namespace Astra.Mcp;

/// <summary>
/// Thread-safe broker for MCP 2.0 (2026-07-28) subscriptions/listen SSE streams.
/// </summary>
public sealed class AstraMcpSubscriptionHub
{
    public sealed class SubscriptionStream : IDisposable
    {
        private readonly AstraMcpSubscriptionHub _hub;
        private readonly Guid _id;
        private readonly HashSet<string> _filters;
        private readonly Channel<string> _channel;

        internal SubscriptionStream(AstraMcpSubscriptionHub hub, Guid id, IReadOnlyCollection<string> eventFilters)
        {
            _hub = hub;
            _id = id;
            if (eventFilters != null && eventFilters.Count > 0)
            {
                _filters = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                foreach (string f in eventFilters)
                {
                    if (!string.IsNullOrWhiteSpace(f))
                        _filters.Add(f.Trim());
                }
            }

            _channel = Channel.CreateBounded<string>(new BoundedChannelOptions(128)
            {
                FullMode = BoundedChannelFullMode.DropOldest,
                SingleReader = true,
                SingleWriter = false,
            });
        }

        public Guid Id => _id;
        public ChannelReader<string> Reader => _channel.Reader;

        internal bool Matches(string eventMethod)
        {
            if (_filters == null || _filters.Count == 0 || _filters.Contains("*"))
                return true;
            if (_filters.Contains(eventMethod))
                return true;
            if (eventMethod.StartsWith("notifications/", StringComparison.OrdinalIgnoreCase))
            {
                string shortName = eventMethod.Substring("notifications/".Length);
                if (_filters.Contains(shortName))
                    return true;
            }
            return false;
        }

        internal void TryEnqueue(string sseFrame) => _channel.Writer.TryWrite(sseFrame);
        internal void Complete() => _channel.Writer.TryComplete();
        public void Dispose() => _hub.Unsubscribe(_id);
    }

    private static readonly JsonSerializerOptions CompactJson = new() { WriteIndented = false };
    private readonly ConcurrentDictionary<Guid, SubscriptionStream> _subscribers = new();

    public int SubscriberCount => _subscribers.Count;

    public SubscriptionStream Subscribe(IReadOnlyCollection<string> eventFilters = null)
    {
        Guid id = Guid.NewGuid();
        var stream = new SubscriptionStream(this, id, eventFilters);
        _subscribers[id] = stream;
        return stream;
    }

    public void Unsubscribe(Guid id)
    {
        if (_subscribers.TryRemove(id, out var stream))
            stream.Complete();
    }

    public void PublishNotification(string notificationMethod, JsonObject parameters = null)
    {
        if (_subscribers.IsEmpty || string.IsNullOrWhiteSpace(notificationMethod))
            return;

        var rpc = new JsonObject
        {
            ["jsonrpc"] = "2.0",
            ["method"] = notificationMethod,
            ["params"] = parameters ?? new JsonObject(),
        };
        string frame = "event: message\ndata: " + rpc.ToJsonString(CompactJson) + "\n\n";

        foreach (var kv in _subscribers)
        {
            if (kv.Value.Matches(notificationMethod))
                kv.Value.TryEnqueue(frame);
        }
    }

    public void CompleteAll()
    {
        foreach (var kv in _subscribers)
        {
            if (_subscribers.TryRemove(kv.Key, out var stream))
                stream.Complete();
        }
    }
}
