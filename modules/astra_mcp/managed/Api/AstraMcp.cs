using System;
using Godot;

namespace Astra.Mcp;

/// <summary>
/// Unity-style strongly typed static engine API for Astra MCP 2.0 (2026-07-28)
/// and native C++ engine telemetry/capture ABI.
/// </summary>
public static class AstraMcp
{
    public static bool IsRunning => AstraMcpRuntime.IsAvailable;
    public static string EndpointUrl => AstraMcpRuntime.Server?.EndpointUrl ?? "";
    public static bool IsNativeAbiAvailable => AstraMcpNativeAbi.IsAvailable;
    public static uint NativeAbiVersion => AstraMcpNativeAbi.Version;

    public static AstraMcpServer Server => AstraMcpRuntime.EnsureCreated();

    public static AstraTelemetry Telemetry => AstraMcpNativeAbi.GetTelemetryStruct();

    public static AstraObjectClassStat[] ObjectHistogram(int maxEntries = 32) =>
        AstraMcpNativeAbi.GetObjectDbHistogramArray(maxEntries, out _, out _);

    public static AstraSubtreeStats SubtreeStats(Node root) =>
        AstraMcpNativeAbi.GetSubtreeStatsStruct(root);

    public static AstraImageCapture CaptureViewport(Viewport viewport, AstraImageFormat format = AstraImageFormat.Png, float quality = 0.85f)
    {
        bool webp = format == AstraImageFormat.WebP;
        if (!AstraMcpNativeAbi.TryCaptureViewport(viewport, webp, quality, out byte[] bytes, out int w, out int h, out bool usedNative, out string err))
            throw new InvalidOperationException("Viewport capture failed: " + err);
        return new AstraImageCapture(bytes, w, h, webp ? "image/webp" : "image/png", usedNative);
    }

    public static AstraMcpServer Start(AstraMcpConfig config = null) => AstraMcpRuntime.EnsureInitialized(config);

    public static void Stop() => AstraMcpRuntime.Shutdown();

    public static void Tick(float dt) => AstraMcpRuntime.Server?.Tick(dt);

    public static int RegisterToolsFrom(object target) => Server.RegisterToolsFrom(target);

    public static int RegisterStaticTools(Type type) => Server.RegisterStaticTools(type);

    public static void RegisterTool<TArgs, TResult>(
        string name,
        string description,
        Func<TArgs, TResult> handler,
        string category = "game",
        string[] tags = null,
        bool requiresApproval = false,
        bool threadSafe = false) =>
        Server.RegisterTool(name, description, handler, category, tags, requiresApproval, threadSafe);

    public static void RegisterTool<TResult>(
        string name,
        string description,
        Func<TResult> handler,
        string category = "game",
        string[] tags = null,
        bool requiresApproval = false,
        bool threadSafe = false) =>
        Server.RegisterTool(name, description, handler, category, tags, requiresApproval, threadSafe);

    public static AstraMcpTaskRecord StartTask(string operationName, IAstraAsyncJob job) =>
        Server.StartTask(operationName, job);

    public static void PublishEvent(string notificationMethod, object payload = null) =>
        AstraMcpRuntime.Server?.PublishEvent(notificationMethod, payload);
}
