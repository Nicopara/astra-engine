using System;
using System.Buffers;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json.Nodes;
using Godot;

namespace Astra.Mcp;

public enum AstraMcpNativeResult
{
    Ok = 0,
    WrongThread = 1,
    InvalidArgument = 2,
    InvalidObject = 3,
    BufferTooSmall = 4,
    Unavailable = 5,
    EncodeFailed = 6,
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraMcpTelemetrySnapshot
{
    public uint StructSize;
    public uint Reserved;
    public double Fps;
    public ulong ProcessFrames;
    public ulong PhysicsFrames;
    public ulong ObjectCount;
    public ulong NodeCount;
    public ulong OrphanNodeCount;
    public ulong StaticMemBytes;
    public ulong StaticMemMaxBytes;
    public ulong DrawCallsInFrame;
    public ulong PrimitivesInFrame;
    public ulong ObjectsInFrame;
    public ulong VideoMemBytes;
    public ulong TextureMemBytes;
    public ulong BufferMemBytes;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct AstraMcpClassHistogramEntry
{
    public fixed byte ClassName[64];
    public uint InstanceCount;
    public uint OrphanCount;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraMcpViewportCaptureInfo
{
    public int Width;
    public int Height;
    public uint ByteLength;
    public uint Format;
    public ulong Reserved;
}

/// <summary>
/// Optional in-process C ABI loader for modules/astra_mcp/ (astra_mcp_* exports).
/// Automatically falls back to managed GodotSharp APIs when native symbols are unavailable
/// or when ASTRA_DISABLE_MCP_NATIVE_ABI=1 is set.
/// </summary>
public static unsafe class AstraMcpNativeAbi
{
    private static readonly delegate* unmanaged[Cdecl]<uint> AbiVersionFn;
    private static readonly delegate* unmanaged[Cdecl]<AstraMcpTelemetrySnapshot*, int> GetTelemetryFn;
    private static readonly delegate* unmanaged[Cdecl]<AstraMcpClassHistogramEntry*, int, int*, ulong*, int> GetHistogramFn;
    private static readonly delegate* unmanaged[Cdecl]<ulong, uint, float, byte*, uint, AstraMcpViewportCaptureInfo*, int> CaptureViewportFn;
    private static readonly delegate* unmanaged[Cdecl]<ulong, uint*, uint*, uint*, int> SubtreeStatsFn;

    public static uint Version { get; }
    public static bool IsAvailable => Version == 1 && GetTelemetryFn != null;

    static AstraMcpNativeAbi()
    {
        if (System.Environment.GetEnvironmentVariable("ASTRA_DISABLE_MCP_NATIVE_ABI") == "1"
            || sizeof(AstraMcpTelemetrySnapshot) != 120
            || sizeof(AstraMcpClassHistogramEntry) != 72
            || sizeof(AstraMcpViewportCaptureInfo) != 24)
        {
            return;
        }

        nint executable = NativeLibrary.GetMainProgramHandle();
        if (executable == 0 || !NativeLibrary.TryGetExport(executable, "astra_mcp_abi_version", out nint verAddr))
            return;

        uint ver = ((delegate* unmanaged[Cdecl]<uint>)verAddr)();
        if (ver != 1) return;

        if (!NativeLibrary.TryGetExport(executable, "astra_mcp_get_telemetry", out nint telAddr)
            || !NativeLibrary.TryGetExport(executable, "astra_mcp_get_class_histogram", out nint histAddr)
            || !NativeLibrary.TryGetExport(executable, "astra_mcp_capture_viewport", out nint capAddr)
            || !NativeLibrary.TryGetExport(executable, "astra_mcp_get_node_subtree_stats", out nint subAddr))
        {
            return;
        }

        Version = ver;
        AbiVersionFn = (delegate* unmanaged[Cdecl]<uint>)verAddr;
        GetTelemetryFn = (delegate* unmanaged[Cdecl]<AstraMcpTelemetrySnapshot*, int>)telAddr;
        GetHistogramFn = (delegate* unmanaged[Cdecl]<AstraMcpClassHistogramEntry*, int, int*, ulong*, int>)histAddr;
        CaptureViewportFn = (delegate* unmanaged[Cdecl]<ulong, uint, float, byte*, uint, AstraMcpViewportCaptureInfo*, int>)capAddr;
        SubtreeStatsFn = (delegate* unmanaged[Cdecl]<ulong, uint*, uint*, uint*, int>)subAddr;
    }

    public static JsonObject DescribeCapability() => new()
    {
        ["available"] = IsAvailable,
        ["abiVersion"] = Version,
        ["mode"] = IsAvailable ? "native_v1" : "managed_fallback",
    };

    public static AstraTelemetry GetTelemetryStruct()
    {
        if (IsAvailable)
        {
            AstraMcpTelemetrySnapshot snap = default;
            snap.StructSize = (uint)sizeof(AstraMcpTelemetrySnapshot);
            if (GetTelemetryFn(&snap) == (int)AstraMcpNativeResult.Ok)
            {
                return new AstraTelemetry(
                    snap.Fps,
                    snap.ProcessFrames,
                    snap.PhysicsFrames,
                    snap.ObjectCount,
                    snap.NodeCount,
                    snap.OrphanNodeCount,
                    snap.StaticMemBytes,
                    snap.StaticMemMaxBytes,
                    snap.DrawCallsInFrame,
                    snap.PrimitivesInFrame,
                    snap.ObjectsInFrame,
                    snap.VideoMemBytes,
                    snap.TextureMemBytes,
                    snap.BufferMemBytes,
                    UsedNativeAbi: true);
            }
        }

        return new AstraTelemetry(
            Engine.GetFramesPerSecond(),
            Engine.GetProcessFrames(),
            Engine.GetPhysicsFrames(),
            (ulong)Performance.GetMonitor(Performance.Monitor.ObjectCount),
            (ulong)Performance.GetMonitor(Performance.Monitor.ObjectNodeCount),
            (ulong)Performance.GetMonitor(Performance.Monitor.ObjectOrphanNodeCount),
            (ulong)Performance.GetMonitor(Performance.Monitor.MemoryStatic),
            (ulong)Performance.GetMonitor(Performance.Monitor.MemoryStaticMax),
            (ulong)Performance.GetMonitor(Performance.Monitor.RenderTotalDrawCallsInFrame),
            (ulong)Performance.GetMonitor(Performance.Monitor.RenderTotalPrimitivesInFrame),
            (ulong)Performance.GetMonitor(Performance.Monitor.RenderTotalObjectsInFrame),
            (ulong)Performance.GetMonitor(Performance.Monitor.RenderVideoMemUsed),
            (ulong)Performance.GetMonitor(Performance.Monitor.RenderTextureMemUsed),
            (ulong)Performance.GetMonitor(Performance.Monitor.RenderBufferMemUsed),
            UsedNativeAbi: false);
    }

    public static JsonObject GetTelemetry(out bool usedNative)
    {
        AstraTelemetry snap = GetTelemetryStruct();
        usedNative = snap.UsedNativeAbi;
        return snap.ToJson();
    }

    public static AstraObjectClassStat[] GetObjectDbHistogramArray(int maxEntries, out ulong totalObjects, out bool usedNative)
    {
        int cap = Math.Clamp(maxEntries <= 0 ? 32 : maxEntries, 1, 256);
        if (IsAvailable && GetHistogramFn != null)
        {
            var entries = new AstraMcpClassHistogramEntry[cap];
            int written = 0;
            ulong total = 0;
            int rc;
            fixed (AstraMcpClassHistogramEntry* ptr = entries)
            {
                rc = GetHistogramFn(ptr, cap, &written, &total);
            }

            if (rc == (int)AstraMcpNativeResult.Ok)
            {
                usedNative = true;
                totalObjects = total;
                var result = new AstraObjectClassStat[written];
                for (int i = 0; i < written; i++)
                {
                    fixed (byte* namePtr = entries[i].ClassName)
                    {
                        result[i] = new AstraObjectClassStat(
                            DecodeFixedUtf8(namePtr, 64),
                            entries[i].InstanceCount,
                            entries[i].OrphanCount);
                    }
                }
                return result;
            }
        }

        usedNative = false;
        totalObjects = (ulong)Performance.GetMonitor(Performance.Monitor.ObjectCount);
        return Array.Empty<AstraObjectClassStat>();
    }

    public static JsonObject GetObjectDbHistogram(int maxEntries, out bool usedNative)
    {
        AstraObjectClassStat[] stats = GetObjectDbHistogramArray(maxEntries, out ulong totalObjects, out usedNative);
        if (usedNative)
        {
            var classes = new JsonArray();
            for (int i = 0; i < stats.Length; i++)
            {
                classes.Add(new JsonObject
                {
                    ["className"] = stats[i].ClassName,
                    ["instanceCount"] = stats[i].InstanceCount,
                    ["orphanCount"] = stats[i].OrphanCount,
                });
            }
            return new JsonObject
            {
                ["ok"] = true,
                ["abiMode"] = "native_v1",
                ["totalObjects"] = totalObjects,
                ["returnedClasses"] = stats.Length,
                ["classes"] = classes,
            };
        }

        return new JsonObject
        {
            ["ok"] = true,
            ["abiMode"] = "managed_fallback",
            ["totalObjects"] = totalObjects,
            ["nodeCount"] = (ulong)Performance.GetMonitor(Performance.Monitor.ObjectNodeCount),
            ["orphanNodeCount"] = (ulong)Performance.GetMonitor(Performance.Monitor.ObjectOrphanNodeCount),
            ["returnedClasses"] = 0,
            ["classes"] = new JsonArray(),
            ["note"] = "Full per-class ObjectDB histogram activates automatically once modules/astra_mcp is compiled into the engine binary via scons.",
        };
    }

    public static bool TryCaptureViewport(
        Viewport viewport,
        bool webp,
        float webpQuality,
        out byte[] bytes,
        out int width,
        out int height,
        out bool usedNative,
        out string error)
    {
        bytes = null;
        width = 0;
        height = 0;
        usedNative = false;
        error = null;

        if (!GodotObject.IsInstanceValid(viewport))
        {
            error = "Viewport is null or invalid.";
            return false;
        }

        uint fmt = webp ? 1u : 0u;
        float q = Math.Clamp(webpQuality, 0.1f, 1.0f);

        if (IsAvailable && CaptureViewportFn != null)
        {
            byte[] pooled = ArrayPool<byte>.Shared.Rent(512 * 1024);
            try
            {
                AstraMcpViewportCaptureInfo info = default;
                int rc;
                fixed (byte* bufPtr = pooled)
                {
                    rc = CaptureViewportFn(viewport.GetInstanceId(), fmt, q, bufPtr, (uint)pooled.Length, &info);
                }

                if (rc == (int)AstraMcpNativeResult.BufferTooSmall && info.ByteLength > 0 && info.ByteLength <= 32 * 1024 * 1024)
                {
                    ArrayPool<byte>.Shared.Return(pooled);
                    pooled = ArrayPool<byte>.Shared.Rent((int)info.ByteLength);
                    fixed (byte* bufPtr = pooled)
                    {
                        rc = CaptureViewportFn(viewport.GetInstanceId(), fmt, q, bufPtr, (uint)pooled.Length, &info);
                    }
                }

                if (rc == (int)AstraMcpNativeResult.Ok && info.ByteLength > 0)
                {
                    bytes = new byte[info.ByteLength];
                    Buffer.BlockCopy(pooled, 0, bytes, 0, (int)info.ByteLength);
                    width = info.Width;
                    height = info.Height;
                    usedNative = true;
                    return true;
                }
            }
            finally
            {
                ArrayPool<byte>.Shared.Return(pooled);
            }
        }

        Image img = viewport.GetTexture()?.GetImage();
        if (img == null || img.IsEmpty())
        {
            error = "Viewport texture image unavailable.";
            return false;
        }

        width = img.GetWidth();
        height = img.GetHeight();
        bytes = webp ? img.SaveWebpToBuffer(true, q) : img.SavePngToBuffer();
        if (bytes == null || bytes.Length == 0)
        {
            error = "Failed to encode viewport image.";
            return false;
        }
        return true;
    }

    public static AstraSubtreeStats GetSubtreeStatsStruct(Node root)
    {
        if (!GodotObject.IsInstanceValid(root))
            throw new ArgumentException("Target root node is null or invalid.", nameof(root));

        if (IsAvailable && SubtreeStatsFn != null)
        {
            uint total = 0, maxDepth = 0, hidden = 0;
            if (SubtreeStatsFn(root.GetInstanceId(), &total, &maxDepth, &hidden) == (int)AstraMcpNativeResult.Ok)
                return new AstraSubtreeStats(root.Name.ToString(), total, maxDepth, hidden, UsedNativeAbi: true);
        }

        var stack = new Stack<(Node Node, uint Depth)>();
        stack.Push((root, 0));
        uint mTotal = 0, mDepth = 0, mHidden = 0;

        while (stack.Count > 0)
        {
            var (cur, depth) = stack.Pop();
            mTotal++;
            if (depth > mDepth) mDepth = depth;
            if (cur is Node3D n3d && !n3d.IsVisibleInTree()) mHidden++;
            else if (cur is CanvasItem ci && !ci.IsVisibleInTree()) mHidden++;

            int count = cur.GetChildCount(false);
            for (int i = count - 1; i >= 0; i--)
            {
                Node child = cur.GetChild(i, false);
                if (child != null) stack.Push((child, depth + 1));
            }
        }

        return new AstraSubtreeStats(root.Name.ToString(), mTotal, mDepth, mHidden, UsedNativeAbi: false);
    }

    public static JsonObject GetSubtreeStats(Node root, out bool usedNative)
    {
        if (!GodotObject.IsInstanceValid(root))
        {
            usedNative = false;
            return new JsonObject
            {
                ["ok"] = false,
                ["errorCode"] = "INVALID_NODE",
                ["error"] = "Target root node is invalid.",
            };
        }

        AstraSubtreeStats stats = GetSubtreeStatsStruct(root);
        usedNative = stats.UsedNativeAbi;
        return stats.ToJson();
    }

    private static string DecodeFixedUtf8(byte* ptr, int maxBytes)
    {
        int len = 0;
        while (len < maxBytes && ptr[len] != 0) len++;
        return len == 0 ? "" : Encoding.UTF8.GetString(ptr, len);
    }
}
