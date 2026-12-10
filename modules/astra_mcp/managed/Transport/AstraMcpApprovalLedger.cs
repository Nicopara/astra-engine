using System;
using System.Collections.Generic;
using System.Text;
using System.Text.Json.Nodes;

namespace Astra.Mcp;

/// <summary>
/// Binds an approval to a preceding gate response.
///
/// A tool marked RequiresApproval is one the server has decided a human should confirm. The
/// requesting client is the only party that can present the approval, so an approval that merely
/// appears in the request proves nothing: the caller supplied both the request and the consent.
/// This ledger makes the approval a distinct, later act instead of a field in the same message —
/// the server records the gate it emitted for (tool, arguments), and honours an approval only
/// once for that same (tool, arguments) pair, consuming the record.
///
/// Consequence for a compliant client: it still receives input_required first, so it still gets
/// its chance to ask a human. Consequence for a pre-emptive caller: a first request that already
/// carries the approval flag finds no pending gate and is refused, and the refusal prompts again.
/// </summary>
public sealed class AstraMcpApprovalLedger
{
    private static readonly HashSet<string> ApprovalKeys = new(StringComparer.Ordinal)
    {
        "_approved",
        "approved",
    };

    private readonly Dictionary<string, long> _pending = new(StringComparer.Ordinal);
    private readonly object _sync = new();
    private readonly long _ttlMilliseconds;
    private readonly int _capacity;

    public AstraMcpApprovalLedger(int capacity = 256, double ttlSeconds = 120.0)
    {
        _capacity = capacity > 0 ? capacity : 256;
        _ttlMilliseconds = (long)Math.Max(1.0, ttlSeconds * 1000.0);
    }

    /// <summary>Remembers that a gate was emitted for this (scope, arguments) pair.</summary>
    public void Request(string scope, JsonNode arguments)
    {
        string key = BuildKey(scope, arguments);
        long now = Environment.TickCount64;
        lock (_sync)
        {
            Purge(now);
            if (_pending.Count >= _capacity)
            {
                string oldest = null;
                long oldestStamp = long.MaxValue;
                foreach (var pair in _pending)
                {
                    if (pair.Value < oldestStamp)
                    {
                        oldestStamp = pair.Value;
                        oldest = pair.Key;
                    }
                }

                if (oldest != null)
                    _pending.Remove(oldest);
            }

            _pending[key] = now;
        }
    }

    /// <summary>
    /// True only when a gate was previously emitted for this exact (scope, arguments) pair.
    /// The record is single-use, so the same approval cannot authorise a second execution.
    /// </summary>
    public bool Consume(string scope, JsonNode arguments)
    {
        string key = BuildKey(scope, arguments);
        long now = Environment.TickCount64;
        lock (_sync)
        {
            Purge(now);
            return _pending.Remove(key);
        }
    }

    /// <summary>Number of outstanding gates. Exposed for tests and diagnostics.</summary>
    public int PendingCount
    {
        get
        {
            lock (_sync)
            {
                Purge(Environment.TickCount64);
                return _pending.Count;
            }
        }
    }

    private void Purge(long now)
    {
        if (_pending.Count == 0)
            return;

        List<string> expired = null;
        foreach (var pair in _pending)
        {
            if (now - pair.Value > _ttlMilliseconds)
                (expired ??= new List<string>()).Add(pair.Key);
        }

        if (expired == null)
            return;

        foreach (string key in expired)
            _pending.Remove(key);
    }

    private static string BuildKey(string scope, JsonNode arguments)
        => (scope ?? "") + "|" + Canonical(arguments);

    /// <summary>
    /// Stable serialization: keys sorted, approval fields ignored, so "the same call" means the
    /// same arguments regardless of property order or the presence of the approval flag itself.
    /// </summary>
    public static string Canonical(JsonNode node)
    {
        var sb = new StringBuilder();
        Write(sb, node, true);
        return sb.ToString();
    }

    private static void Write(StringBuilder sb, JsonNode node, bool topLevel)
    {
        switch (node)
        {
            case null:
                sb.Append("null");
                return;
            case JsonObject obj:
            {
                sb.Append('{');
                var keys = new List<string>(obj.Count);
                foreach (var pair in obj)
                {
                    if (topLevel && ApprovalKeys.Contains(pair.Key))
                        continue;
                    keys.Add(pair.Key);
                }

                keys.Sort(StringComparer.Ordinal);
                for (int i = 0; i < keys.Count; i++)
                {
                    if (i > 0)
                        sb.Append(',');
                    sb.Append(JsonValue.Create(keys[i]).ToJsonString());
                    sb.Append(':');
                    Write(sb, obj[keys[i]], false);
                }

                sb.Append('}');
                return;
            }
            case JsonArray arr:
            {
                sb.Append('[');
                for (int i = 0; i < arr.Count; i++)
                {
                    if (i > 0)
                        sb.Append(',');
                    Write(sb, arr[i], false);
                }

                sb.Append(']');
                return;
            }
            default:
                sb.Append(node.ToJsonString());
                return;
        }
    }
}
