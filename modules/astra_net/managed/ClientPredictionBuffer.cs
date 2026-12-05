using System;
using System.Collections.Generic;

namespace Astra.Net;

/// <summary>
/// Client-side prediction ring buffer for local player inputs & states with server ack reconciliation.
/// </summary>
public sealed class ClientPredictionBuffer<TInput, TState>
{
    public struct Entry
    {
        public uint Tick;
        public TInput Input;
        public TState State;
    }

    private readonly int _capacity;
    private readonly List<Entry> _ring = new();

    public int PendingCount => _ring.Count;

    public ClientPredictionBuffer(int capacity = 128)
    {
        _capacity = Math.Max(8, capacity);
    }

    public void Record(uint tick, TInput input, TState predictedState)
    {
        if (_ring.Count >= _capacity)
        {
            _ring.RemoveAt(0);
        }
        _ring.Add(new Entry { Tick = tick, Input = input, State = predictedState });
    }

    public TState Reconcile(
        uint serverAckTick,
        TState authoritativeState,
        Func<TState, TState, bool> isMismatch,
        Func<TState, TInput, TState> stepReplay)
    {
        int ackIdx = -1;
        for (int i = 0; i < _ring.Count; i++)
        {
            if (_ring[i].Tick == serverAckTick)
            {
                ackIdx = i;
                break;
            }
        }

        if (ackIdx < 0)
        {
            _ring.RemoveAll(e => e.Tick <= serverAckTick);
            return authoritativeState;
        }

        bool mismatch = isMismatch(_ring[ackIdx].State, authoritativeState);
        _ring.RemoveRange(0, ackIdx + 1);

        if (!mismatch)
        {
            return _ring.Count > 0 ? _ring[_ring.Count - 1].State : authoritativeState;
        }

        TState cur = authoritativeState;
        for (int i = 0; i < _ring.Count; i++)
        {
            var e = _ring[i];
            cur = stepReplay(cur, e.Input);
            e.State = cur;
            _ring[i] = e;
        }
        return cur;
    }
}
