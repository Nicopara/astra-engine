using System;
using System.Text.Json.Nodes;

namespace Astra.Mcp;

public enum AstraImageFormat
{
    Png = 0,
    WebP = 1,
}

public sealed class AstraMcpConfig
{
    public int Port { get; set; } = 8765;
    public string EndpointPath { get; set; } = "/mcp";
    public string AuthToken { get; set; } = "";
    public bool RequireAuthToken { get; set; } = true;
    public bool EnableCodeMode { get; set; } = true;
    public int MaxCommandsPerFrame { get; set; } = 16;
    public double TaskBudgetMs { get; set; } = 2.5;
    public string SnippetPersistencePath { get; set; }
    public string ServerName { get; set; } = "Astra.Mcp";
    public string ServerVersion { get; set; } = "2.0.0";
}

public readonly record struct AstraTelemetry(
    double Fps,
    ulong ProcessFrames,
    ulong PhysicsFrames,
    ulong ObjectCount,
    ulong NodeCount,
    ulong OrphanNodeCount,
    ulong StaticMemBytes,
    ulong StaticMemMaxBytes,
    ulong DrawCallsInFrame,
    ulong PrimitivesInFrame,
    ulong ObjectsInFrame,
    ulong VideoMemBytes,
    ulong TextureMemBytes,
    ulong BufferMemBytes,
    bool UsedNativeAbi)
{
    public JsonObject ToJson() => new()
    {
        ["ok"] = true,
        ["abiMode"] = UsedNativeAbi ? "native_v1" : "managed_fallback",
        ["fps"] = Math.Round(Fps, 2),
        ["processFrames"] = ProcessFrames,
        ["physicsFrames"] = PhysicsFrames,
        ["objectCount"] = ObjectCount,
        ["nodeCount"] = NodeCount,
        ["orphanNodeCount"] = OrphanNodeCount,
        ["staticMemBytes"] = StaticMemBytes,
        ["staticMemMaxBytes"] = StaticMemMaxBytes,
        ["drawCallsInFrame"] = DrawCallsInFrame,
        ["primitivesInFrame"] = PrimitivesInFrame,
        ["objectsInFrame"] = ObjectsInFrame,
        ["videoMemBytes"] = VideoMemBytes,
        ["textureMemBytes"] = TextureMemBytes,
        ["bufferMemBytes"] = BufferMemBytes,
    };
}

public readonly record struct AstraObjectClassStat(string ClassName, uint InstanceCount, uint OrphanCount);

public readonly record struct AstraSubtreeStats(
    string RootName,
    uint TotalNodes,
    uint MaxDepth,
    uint HiddenNodes,
    bool UsedNativeAbi)
{
    public JsonObject ToJson() => new()
    {
        ["ok"] = true,
        ["abiMode"] = UsedNativeAbi ? "native_v1" : "managed_fallback",
        ["rootName"] = RootName,
        ["totalNodes"] = TotalNodes,
        ["maxDepth"] = MaxDepth,
        ["hiddenNodes"] = HiddenNodes,
    };
}

public readonly record struct AstraImageCapture(
    byte[] Bytes,
    int Width,
    int Height,
    string MimeType,
    bool UsedNativeAbi);
