using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text;
using Godot;

namespace Astra.Euphoria;

/// <summary>
/// Engine-level 60 Hz Motion Capture Recorder & Standard Biovision Hierarchy (.bvh) Exporter
/// for the 21-body / 20-joint Euphoria rig.
/// </summary>
public sealed class EuphoriaBvhRecorder
{
    public struct RecordedFrame
    {
        public Vector3 RootPos;
        public Vector3 RootEulerZxyDeg;
        public Vector3[] JointEulerZxyDeg;
    }

    private readonly List<RecordedFrame> _frames = new(600);
    private float _sampleIntervalSec = 1.0f / 60.0f;
    private float _accumSec;
    private readonly List<int> _channelBodyOrder = new(EuphoriaRigTopology.BodyCount);

    public bool IsRecording { get; private set; }
    public int RecordedFrameCount => _frames.Count;
    public float RecordedDurationSeconds => _frames.Count * _sampleIntervalSec;
    public string LastExportPath { get; private set; } = "";
    public int LastExportBytes { get; private set; }

    public EuphoriaBvhRecorder()
    {
        BuildHierarchyTraversalOrder();
    }

    public void StartRecording(float sampleRateHz = 60.0f)
    {
        _frames.Clear();
        _sampleIntervalSec = 1.0f / Math.Clamp(sampleRateHz, 24.0f, 120.0f);
        _accumSec = _sampleIntervalSec;
        IsRecording = true;
    }

    public void StopRecording() => IsRecording = false;

    public void ClearFrames()
    {
        _frames.Clear();
        _accumSec = 0f;
    }

    public void SampleTick(Vector3 rootPosWorld, Quaternion rootRotWorld, ReadOnlySpan<Quaternion> jointLocalRotations, float dt)
    {
        if (!IsRecording || jointLocalRotations.Length < EuphoriaRigTopology.JointCount) return;
        _accumSec += dt;
        if (_accumSec < _sampleIntervalSec) return;
        _accumSec -= _sampleIntervalSec;

        var jointEulers = new Vector3[EuphoriaRigTopology.JointCount];
        for (int j = 0; j < EuphoriaRigTopology.JointCount; j++)
            jointEulers[j] = QuatToZxyEulerDeg(jointLocalRotations[j]);

        _frames.Add(new RecordedFrame
        {
            RootPos = rootPosWorld,
            RootEulerZxyDeg = QuatToZxyEulerDeg(rootRotWorld),
            JointEulerZxyDeg = jointEulers
        });
    }

    public string BuildBvhText()
    {
        var sb = new StringBuilder(32768);
        sb.AppendLine("HIERARCHY");
        WriteHierarchyNode(sb, 0, 0);
        sb.AppendLine("MOTION");
        sb.AppendLine($"Frames: {_frames.Count}");
        sb.AppendLine(string.Format(CultureInfo.InvariantCulture, "Frame Time: {0:F6}", _sampleIntervalSec));

        for (int f = 0; f < _frames.Count; f++)
        {
            var fr = _frames[f];
            sb.AppendFormat(CultureInfo.InvariantCulture,
                "{0:F4} {1:F4} {2:F4} {3:F3} {4:F3} {5:F3}",
                fr.RootPos.X * 100f, fr.RootPos.Y * 100f, fr.RootPos.Z * 100f,
                fr.RootEulerZxyDeg.Z, fr.RootEulerZxyDeg.X, fr.RootEulerZxyDeg.Y);

            for (int c = 1; c < _channelBodyOrder.Count; c++)
            {
                int bIdx = _channelBodyOrder[c];
                int jIdx = bIdx - 1;
                Vector3 e = (uint)jIdx < (uint)fr.JointEulerZxyDeg.Length ? fr.JointEulerZxyDeg[jIdx] : Vector3.Zero;
                sb.AppendFormat(CultureInfo.InvariantCulture, " {0:F3} {1:F3} {2:F3}", e.Z, e.X, e.Y);
            }
            sb.AppendLine();
        }
        return sb.ToString();
    }

    public (bool ok, string path, int bytes) ExportToFile(string path)
    {
        if (string.IsNullOrWhiteSpace(path))
            return (false, "", 0);
        string resolved = path.StartsWith("res://", StringComparison.OrdinalIgnoreCase) || path.StartsWith("user://", StringComparison.OrdinalIgnoreCase)
            ? ProjectSettings.GlobalizePath(path)
            : Path.GetFullPath(path);
        string? dir = Path.GetDirectoryName(resolved);
        if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
        string text = BuildBvhText();
        byte[] bytes = Encoding.UTF8.GetBytes(text);
        File.WriteAllBytes(resolved, bytes);
        LastExportPath = resolved;
        LastExportBytes = bytes.Length;
        return (true, resolved, bytes.Length);
    }

    private void BuildHierarchyTraversalOrder()
    {
        _channelBodyOrder.Clear();
        CollectOrder(0);
    }

    private void CollectOrder(int bodyIdx)
    {
        _channelBodyOrder.Add(bodyIdx);
        for (int i = 0; i < EuphoriaRigTopology.BodyCount; i++)
        {
            if (EuphoriaRigTopology.Bodies[i].ParentBodyIndex == bodyIdx)
                CollectOrder(i);
        }
    }

    private static void WriteHierarchyNode(StringBuilder sb, int bodyIdx, int indent)
    {
        string pad = new(' ', indent * 2);
        var b = EuphoriaRigTopology.Bodies[bodyIdx];
        sb.AppendLine(bodyIdx == 0 ? $"{pad}ROOT {b.Name}" : $"{pad}JOINT {b.Name}");
        sb.AppendLine($"{pad}{{");
        Vector3 off = bodyIdx == 0 ? Vector3.Zero : b.DefaultLocalOffset * 100f;
        sb.AppendLine(string.Format(CultureInfo.InvariantCulture, "{0}  OFFSET {1:F3} {2:F3} {3:F3}", pad, off.X, off.Y, off.Z));
        sb.AppendLine(bodyIdx == 0
            ? $"{pad}  CHANNELS 6 Xposition Yposition Zposition Zrotation Xrotation Yrotation"
            : $"{pad}  CHANNELS 3 Zrotation Xrotation Yrotation");

        bool hasChild = false;
        for (int i = 0; i < EuphoriaRigTopology.BodyCount; i++)
        {
            if (EuphoriaRigTopology.Bodies[i].ParentBodyIndex == bodyIdx)
            {
                hasChild = true;
                WriteHierarchyNode(sb, i, indent + 1);
            }
        }
        if (!hasChild)
        {
            sb.AppendLine($"{pad}  End Site");
            sb.AppendLine($"{pad}  {{");
            sb.AppendLine($"{pad}    OFFSET 0.000 0.000 0.000");
            sb.AppendLine($"{pad}  }}");
        }
        sb.AppendLine($"{pad}}}");
    }

    public static Vector3 QuatToZxyEulerDeg(Quaternion q)
    {
        var basis = new Basis(q.Normalized());
        var rad = basis.GetEuler(EulerOrder.Zxy);
        return new Vector3(Mathf.RadToDeg(rad.X), Mathf.RadToDeg(rad.Y), Mathf.RadToDeg(rad.Z));
    }
}
