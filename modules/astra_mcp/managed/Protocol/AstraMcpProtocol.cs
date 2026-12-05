using System;
using System.Collections.Generic;
using System.Globalization;
using System.Numerics;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json.Nodes;

namespace Astra.Mcp;

/// <summary>
/// Stateless per-request protocol context for MCP 2.0 (2026-07-28).
/// </summary>
public readonly record struct AstraMcpProtocolContext(
    string Version,
    JsonObject ClientInfo,
    JsonObject ClientCapabilities,
    JsonObject RequestMeta);

public sealed record AstraMcpProtocolError(int Code, string Message, JsonNode Data = null, int HttpStatusCode = 400);

/// <summary>
/// Pure stateless Model Context Protocol 2.0 (2026-07-28) validator and header codec.
/// </summary>
public static class AstraMcpProtocol
{
    public const string CurrentVersion = "2026-07-28";

    public const string ProtocolVersionMetaKey = "io.modelcontextprotocol/protocolVersion";
    public const string ClientInfoMetaKey = "io.modelcontextprotocol/clientInfo";
    public const string ClientCapabilitiesMetaKey = "io.modelcontextprotocol/clientCapabilities";
    public const string ServerInfoMetaKey = "io.modelcontextprotocol/serverInfo";

    public const string TasksExtensionId = "io.modelcontextprotocol/tasks";
    public const string CodeModeExtensionId = "com.arch.ecs/code-mode";
    public const string NativeAbiExtensionId = "com.arch.astra/native-abi";
    public const string ApprovalMetaKey = "com.arch.ecs/approved";

    private static readonly HashSet<string> RemovedLegacyMethods = new(StringComparer.Ordinal)
    {
        "initialize",
        "notifications/initialized",
        "ping",
        "logging/setLevel",
        "tasks/list",
        "tasks/result",
        "resources/subscribe",
        "resources/unsubscribe",
    };

    public static bool TryResolveRequest(
        JsonObject request,
        string httpProtocolVersion,
        string httpMethod,
        string httpName,
        out AstraMcpProtocolContext context,
        out AstraMcpProtocolError error)
    {
        context = default;
        error = null;

        if (request == null || GetString(request["jsonrpc"]) != "2.0" || string.IsNullOrEmpty(GetString(request["method"])))
        {
            error = new AstraMcpProtocolError(-32600, "Invalid JSON-RPC 2.0 request.");
            return false;
        }

        if (request.ContainsKey("params") && request["params"] is not JsonObject)
        {
            error = new AstraMcpProtocolError(-32600, "MCP request params must be a JSON object.");
            return false;
        }

        if (!request.ContainsKey("id") || !IsValidRequestId(request))
        {
            error = new AstraMcpProtocolError(-32600, $"MCP {CurrentVersion} requests require a non-null string or integer request ID.");
            return false;
        }

        string method = GetString(request["method"]);
        if (RemovedLegacyMethods.Contains(method))
        {
            error = new AstraMcpProtocolError(
                -32601,
                $"Method '{method}' was removed in MCP {CurrentVersion}. Use stateless requests (server/discover, tools/*, resources/*, prompts/*, tasks/get|update|cancel, subscriptions/listen).",
                HttpStatusCode: 404);
            return false;
        }

        JsonObject parameters = request["params"] as JsonObject ?? new JsonObject();
        JsonObject meta = parameters["_meta"] as JsonObject;
        if (meta == null)
        {
            error = new AstraMcpProtocolError(-32602, $"MCP {CurrentVersion} requests require params._meta with protocolVersion and clientCapabilities.");
            return false;
        }

        string requestedVersion = GetString(meta[ProtocolVersionMetaKey]);
        if (string.IsNullOrWhiteSpace(requestedVersion) || meta[ClientCapabilitiesMetaKey] is not JsonObject clientCaps)
        {
            error = new AstraMcpProtocolError(
                -32602,
                $"params._meta requires '{ProtocolVersionMetaKey}' and object '{ClientCapabilitiesMetaKey}'.");
            return false;
        }

        string headerVersion = httpProtocolVersion?.Trim() ?? "";
        if (!string.Equals(headerVersion, requestedVersion, StringComparison.Ordinal))
        {
            error = new AstraMcpProtocolError(
                -32020,
                "MCP-Protocol-Version header is missing or does not match params._meta protocolVersion.",
                new JsonObject
                {
                    ["headerVersion"] = headerVersion,
                    ["bodyVersion"] = requestedVersion,
                });
            return false;
        }

        if (!string.Equals(requestedVersion, CurrentVersion, StringComparison.Ordinal))
        {
            error = new AstraMcpProtocolError(
                -32022,
                "Unsupported protocol version.",
                new JsonObject
                {
                    ["supported"] = SupportedVersionsJson(),
                    ["requested"] = requestedVersion,
                });
            return false;
        }

        if (!TryValidateStandardHeaders(method, parameters, httpMethod, httpName, out error))
            return false;

        JsonObject clientInfo = meta[ClientInfoMetaKey] as JsonObject;
        context = new AstraMcpProtocolContext(CurrentVersion, clientInfo, clientCaps, meta);
        return true;
    }

    public static JsonObject CreateClientRequestMeta(string clientName, string clientVersion, JsonObject capabilities = null)
    {
        return new JsonObject
        {
            [ProtocolVersionMetaKey] = CurrentVersion,
            [ClientInfoMetaKey] = new JsonObject
            {
                ["name"] = string.IsNullOrWhiteSpace(clientName) ? "Astra.Mcp" : clientName,
                ["version"] = string.IsNullOrWhiteSpace(clientVersion) ? "2.0.0" : clientVersion,
            },
            [ClientCapabilitiesMetaKey] = capabilities != null ? capabilities.DeepClone() as JsonObject : new JsonObject(),
        };
    }

    public static JsonArray SupportedVersionsJson() => new(CurrentVersion);

    public static string EncodeHeaderName(string name)
    {
        if (string.IsNullOrEmpty(name)) return "";
        foreach (char c in name)
        {
            if (c < 0x20 || c > 0x7e)
            {
                byte[] utf8 = Encoding.UTF8.GetBytes(name);
                return "=?base64?" + Convert.ToBase64String(utf8) + "?=";
            }
        }
        return name;
    }

    public static bool VerifyAuthToken(string headerToken, string authorizationHeader, string requiredToken)
    {
        if (string.IsNullOrEmpty(requiredToken))
            return true;

        string candidate = null;
        if (!string.IsNullOrWhiteSpace(headerToken))
        {
            candidate = headerToken.Trim();
        }
        else if (!string.IsNullOrWhiteSpace(authorizationHeader))
        {
            const string bearerPrefix = "Bearer ";
            if (authorizationHeader.StartsWith(bearerPrefix, StringComparison.OrdinalIgnoreCase))
                candidate = authorizationHeader.Substring(bearerPrefix.Length).Trim();
        }

        if (string.IsNullOrEmpty(candidate))
            return false;

        byte[] expectedHash = SHA256.HashData(Encoding.UTF8.GetBytes(requiredToken));
        byte[] actualHash = SHA256.HashData(Encoding.UTF8.GetBytes(candidate));
        return CryptographicOperations.FixedTimeEquals(expectedHash, actualHash);
    }

    private static bool TryValidateStandardHeaders(
        string method,
        JsonObject parameters,
        string httpMethod,
        string httpName,
        out AstraMcpProtocolError error)
    {
        if (!string.Equals(httpMethod?.Trim(), method, StringComparison.Ordinal))
        {
            error = new AstraMcpProtocolError(-32020, "Mcp-Method header is missing or does not match the request method.");
            return false;
        }

        string expectedName = method switch
        {
            "tools/call" => GetString(parameters["name"]),
            "resources/read" => GetString(parameters["uri"]),
            "prompts/get" => GetString(parameters["name"]),
            _ => "",
        };

        if (string.IsNullOrEmpty(expectedName))
        {
            if (method == "tools/call" || method == "resources/read" || method == "prompts/get")
            {
                error = new AstraMcpProtocolError(-32602, method + " requires a non-empty name or URI parameter.");
                return false;
            }
            if (!string.IsNullOrEmpty(httpName))
            {
                error = new AstraMcpProtocolError(-32020, "Mcp-Name header was supplied for a request without a target name/URI.");
                return false;
            }
            error = null;
            return true;
        }

        if (!TryDecodeName(httpName, out string decodedName)
            || !string.Equals(decodedName, expectedName, StringComparison.Ordinal))
        {
            error = new AstraMcpProtocolError(-32020, "Mcp-Name header is missing or does not match the target name/URI.");
            return false;
        }

        error = null;
        return true;
    }

    private static bool TryDecodeName(string headerName, out string decodedName)
    {
        decodedName = headerName ?? "";
        const string prefix = "=?base64?";
        const string suffix = "?=";
        bool hasPrefix = decodedName.StartsWith(prefix, StringComparison.Ordinal);
        bool hasSuffix = decodedName.EndsWith(suffix, StringComparison.Ordinal);
        if (!hasPrefix && !hasSuffix)
        {
            if (string.IsNullOrEmpty(decodedName) || decodedName.Trim() != decodedName)
                return false;
            foreach (char character in decodedName)
            {
                if (character < 0x20 || character > 0x7e)
                    return false;
            }
            return true;
        }
        if (!hasPrefix || !hasSuffix)
            return false;

        string encoded = decodedName.Substring(prefix.Length, decodedName.Length - prefix.Length - suffix.Length);
        try
        {
            decodedName = new UTF8Encoding(false, true).GetString(Convert.FromBase64String(encoded));
            return true;
        }
        catch (Exception ex) when (ex is FormatException || ex is DecoderFallbackException)
        {
            decodedName = "";
            return false;
        }
    }

    private static string GetString(JsonNode value)
    {
        return value is JsonValue jsonValue && jsonValue.TryGetValue<string>(out string result)
            ? result
            : "";
    }

    private static bool IsValidRequestId(JsonObject request)
    {
        if (!request.TryGetPropertyValue("id", out JsonNode idNode) || idNode is not JsonValue id)
            return false;

        if (id.TryGetValue<string>(out string strId))
            return !string.IsNullOrEmpty(strId);

        return BigInteger.TryParse(id.ToJsonString(), NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out _);
    }
}
