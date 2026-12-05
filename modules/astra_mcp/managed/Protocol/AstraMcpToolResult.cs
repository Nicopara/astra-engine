using System;
using System.Text.Json.Nodes;

namespace Astra.Mcp;

public enum AstraMcpResultKind : byte
{
    Complete = 0,
    InputRequired = 1,
    Task = 2,
    Image = 3,
}

/// <summary>
/// Rich MCP 2.0 (2026-07-28) tool execution result supporting standard complete responses,
/// Multi Round-Trip Request (MRTR) input_required prompts, io.modelcontextprotocol/tasks handles,
/// and native multimodal image content blocks.
/// </summary>
public sealed class AstraMcpToolResult
{
    public AstraMcpResultKind Kind { get; private init; }
    public JsonNode Payload { get; private init; }
    public string Message { get; private init; }
    public JsonObject InputSchema { get; private init; }
    public JsonObject Context { get; private init; }
    public string RequestId { get; private init; }
    public AstraMcpTaskRecord TaskRecord { get; private init; }
    public int PollIntervalMs { get; private init; }
    public string ImageBase64 { get; private init; }
    public string ImageMimeType { get; private init; }

    public static AstraMcpToolResult Complete(JsonNode payload)
    {
        return new AstraMcpToolResult
        {
            Kind = AstraMcpResultKind.Complete,
            Payload = payload ?? new JsonObject(),
        };
    }

    public static AstraMcpToolResult InputRequired(
        string message,
        JsonObject inputSchema,
        JsonObject context = null,
        string requestId = null)
    {
        return new AstraMcpToolResult
        {
            Kind = AstraMcpResultKind.InputRequired,
            Message = string.IsNullOrWhiteSpace(message) ? "Additional input or approval required." : message,
            InputSchema = inputSchema ?? AstraMcpToolDefinition.CreateEmptyObjectSchema(),
            Context = context,
            RequestId = string.IsNullOrWhiteSpace(requestId)
                ? "mrtr_" + Guid.NewGuid().ToString("N").Substring(0, 10)
                : requestId,
        };
    }

    public static AstraMcpToolResult Task(AstraMcpTaskRecord task, int pollIntervalMs = 250)
    {
        if (task == null) throw new ArgumentNullException(nameof(task));
        return new AstraMcpToolResult
        {
            Kind = AstraMcpResultKind.Task,
            TaskRecord = task,
            PollIntervalMs = Math.Clamp(pollIntervalMs, 25, 10000),
        };
    }

    public static AstraMcpToolResult Image(string base64Data, string mimeType, JsonObject structuredMetadata = null)
    {
        return new AstraMcpToolResult
        {
            Kind = AstraMcpResultKind.Image,
            ImageBase64 = base64Data ?? "",
            ImageMimeType = string.IsNullOrWhiteSpace(mimeType) ? "image/png" : mimeType,
            Payload = structuredMetadata ?? new JsonObject(),
        };
    }
}
