using System;
using System.Collections.Generic;
using Godot;

namespace Astra.Net;

/// <summary>
/// Snapshot interpolation jitter buffer for smooth remote entity & AI rendering.
/// </summary>
public sealed class SnapshotInterpolator
{
    public readonly record struct PoseSample(double TimeSec, Vector3 Position, Quaternion Rotation);

    private readonly List<PoseSample> _samples = new();
    private readonly int _maxSamples;

    public double InterpolationDelaySec { get; set; } = 0.10;

    public SnapshotInterpolator(int maxSamples = 32)
    {
        _maxSamples = Math.Max(4, maxSamples);
    }

    public void Push(double serverTimeSec, Vector3 position, Quaternion rotation)
    {
        if (_samples.Count > 0 && serverTimeSec <= _samples[_samples.Count - 1].TimeSec)
        {
            return;
        }
        if (_samples.Count >= _maxSamples)
        {
            _samples.RemoveAt(0);
        }
        _samples.Add(new PoseSample(serverTimeSec, position, rotation));
    }

    public bool Sample(double clientNowSec, out Vector3 position, out Quaternion rotation)
    {
        if (_samples.Count == 0)
        {
            position = Vector3.Zero;
            rotation = Quaternion.Identity;
            return false;
        }
        double renderTime = clientNowSec - InterpolationDelaySec;
        if (renderTime <= _samples[0].TimeSec || _samples.Count == 1)
        {
            position = _samples[0].Position;
            rotation = _samples[0].Rotation;
            return true;
        }

        for (int i = 0; i < _samples.Count - 1; i++)
        {
            var a = _samples[i];
            var b = _samples[i + 1];
            if (renderTime >= a.TimeSec && renderTime <= b.TimeSec)
            {
                double dt = Math.Max(1e-5, b.TimeSec - a.TimeSec);
                float t = (float)((renderTime - a.TimeSec) / dt);
                position = a.Position.Lerp(b.Position, t);
                rotation = a.Rotation.Slerp(b.Rotation, t);
                return true;
            }
        }

        var last = _samples[_samples.Count - 1];
        position = last.Position;
        rotation = last.Rotation;
        return true;
    }
}
