using System;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace Astra.Mcp;

/// <summary>
/// Pure .NET 10 MCP 2.0 (2026-07-28) JSON-RPC router.
/// </summary>
public sealed class AstraMcpRouter
{
    public static readonly JsonSerializerOptions CompactJson = new() { WriteIndented = false };

    private readonly AstraMcpToolRegistry _registry;
    private readonly AstraMcpTaskManager _tasks;
    private readonly AstraMcpSubscriptionHub _subscriptions;
    private Func<JsonObject> _nativeAbiProvider;

    public bool EnableCodeMode { get; set; } = true;
    public string ServerName { get; set; } = "Astra.Mcp";
    public string ServerVersion { get; set; } = "2.0.0";

    public AstraMcpToolRegistry Registry => _registry;
    public AstraMcpTaskManager Tasks => _tasks;
    public AstraMcpSubscriptionHub Subscriptions => _subscriptions;

    public AstraMcpRouter(
        AstraMcpToolRegistry registry,
        AstraMcpTaskManager tasks,
        AstraMcpSubscriptionHub subscriptions = null)
    {
        _registry = registry ?? throw new ArgumentNullException(nameof(registry));
        _tasks = tasks;
        _subscriptions = subscriptions ?? new AstraMcpSubscriptionHub();

        _registry.OnCatalogChanged += method =>
        {
            _subscriptions.PublishNotification(method, new JsonObject
            {
                ["catalogVersion"] = _registry.CatalogVersion,
            });
        };

        if (_tasks != null)
        {
            _tasks.OnTaskStatusChanged += rec =>
            {
                _subscriptions.PublishNotification("notifications/tasks/status", rec.ToJson(includeResult: false));
            };
        }
    }

    public void SetNativeAbiInfoProvider(Func<JsonObject> provider)
    {
        _nativeAbiProvider = provider;
    }

    public bool CanDispatchOffMainThread(JsonObject req)
    {
        string method = req?["method"]?.GetValue<string>() ?? "";
        switch (method)
        {
            case "server/discover":
            case "tools/list":
            case "resources/list":
            case "prompts/list":
            case "prompts/get":
            case "tasks/get":
            case "tasks/update":
            case "tasks/cancel":
                return true;
            case "resources/read":
            {
                string uri = req?["params"]?["uri"]?.GetValue<string>() ?? "";
                return _registry.TryGetResource(uri, out var r) && r.ThreadSafe;
            }
            case "tools/call":
            {
                string name = req?["params"]?["name"]?.GetValue<string>() ?? "";
                return _registry.TryGetCallable(name, out var t) && t.ThreadSafe;
            }
            default:
                return false;
        }
    }

    public JsonObject Dispatch(JsonObject req, AstraMcpProtocolContext protocol)
    {
        JsonNode idNode = req.ContainsKey("id") ? req["id"]?.DeepClone() : null;
        string method = req["method"]?.GetValue<string>() ?? "";
        JsonObject paramObj = req["params"] as JsonObject ?? new JsonObject();

        return method switch
        {
            "server/discover" => HandleDiscover(idNode),
            "tools/list" => HandleToolsList(idNode),
            "tools/call" => HandleToolsCall(idNode, paramObj, protocol),
            "tasks/get" => HandleTasksGet(idNode, paramObj),
            "tasks/update" => HandleTasksUpdate(idNode, paramObj),
            "tasks/cancel" => HandleTasksCancel(idNode, paramObj),
            "resources/list" => HandleResourcesList(idNode),
            "resources/read" => HandleResourcesRead(idNode, paramObj),
            "prompts/list" => HandlePromptsList(idNode),
            "prompts/get" => HandlePromptsGet(idNode, paramObj),
            _ => BuildErrorResponse(idNode, -32601, "Method not found: " + method),
        };
    }

    private JsonObject HandleDiscover(JsonNode idNode)
    {
        var result = new JsonObject
        {
            ["resultType"] = "complete",
            ["supportedVersions"] = AstraMcpProtocol.SupportedVersionsJson(),
            ["capabilities"] = BuildCapabilitiesJson(),
            ["instructions"] = "Stateless MCP 2.0 (2026-07-28) server. Use arch_search to discover operations, arch_execute for pipelines, tasks/* for async jobs, and subscriptions/listen for SSE notifications.",
            ["ttlMs"] = 30000,
            ["cacheScope"] = "private",
        };
        return BuildResultResponse(idNode, result);
    }

    private JsonObject HandleToolsList(JsonNode idNode)
    {
        var result = new JsonObject
        {
            ["tools"] = _registry.BuildToolsListJson(EnableCodeMode, modernProtocol: true),
            ["ttlMs"] = 30000,
            ["cacheScope"] = "private",
            ["_meta"] = new JsonObject
            {
                ["com.arch.ecs/catalogVersion"] = _registry.CatalogVersion,
                ["com.arch.ecs/operationCount"] = _registry.OperationCount,
            },
        };
        return BuildResultResponse(idNode, result);
    }

    private JsonObject HandleToolsCall(JsonNode idNode, JsonObject paramObj, AstraMcpProtocolContext protocol)
    {
        string toolName = paramObj["name"]?.GetValue<string>() ?? "";
        JsonObject toolArgs = paramObj["arguments"] as JsonObject ?? new JsonObject();

        if (!_registry.TryGetCallable(toolName, out var tool))
            return BuildErrorResponse(idNode, -32602, "Unknown tool or operation: " + toolName);

        // An approval counts only when this same call was gated first: the caller supplies
        // both the request and the consent, so the flag alone proves nothing.
        bool approvalCarried = HasApprovalFlag(toolArgs, protocol);
        bool approved = approvalCarried && _registry.Approvals.Consume(toolName, toolArgs);
        if (tool.RequiresApproval && !approved)
        {
            _registry.Approvals.Request(toolName, toolArgs);
            var approvalSchema = new JsonObject
            {
                ["type"] = "object",
                ["properties"] = new JsonObject
                {
                    ["_approved"] = new JsonObject
                    {
                        ["type"] = "boolean",
                        ["const"] = true,
                        ["description"] = "Re-send this exact call with _approved=true (or params._meta['com.arch.ecs/approved']=true) once a human has confirmed it.",
                    },
                },
                ["required"] = new JsonArray("_approved"),
            };

            var mrtr = AstraMcpToolResult.InputRequired(
                $"Tool '{toolName}' mutates engine or scene state and requires explicit approval.",
                approvalSchema,
                new JsonObject
                {
                    ["tool"] = toolName,
                    ["description"] = tool.Description,
                });
            return FormatToolResult(idNode, mrtr);
        }

        AstraMcpToolResult execResult;
        if (tool.RichHandler != null)
        {
            execResult = tool.RichHandler(toolArgs) ?? AstraMcpToolResult.Complete(new JsonObject());
        }
        else
        {
            JsonNode payload = tool.Handler(toolArgs) ?? new JsonObject();
            if (tool.IsAsyncTask && _tasks != null && payload is JsonObject po
                && po["taskId"] is JsonValue tv && tv.TryGetValue<string>(out string tid)
                && _tasks.TryGetTask(tid, out var taskRec))
            {
                execResult = AstraMcpToolResult.Task(taskRec);
            }
            else
            {
                execResult = AstraMcpToolResult.Complete(payload);
            }
        }

        return FormatToolResult(idNode, execResult);
    }

    /// <summary>
    /// Reports whether the caller claims approval. The claim is not sufficient on its own; the
    /// router only honours it together with a pending gate recorded by the server.
    /// </summary>
    private static bool HasApprovalFlag(JsonObject toolArgs, AstraMcpProtocolContext protocol)
    {
        if (toolArgs != null && toolArgs["_approved"] is JsonValue argVal && argVal.TryGetValue<bool>(out bool argOk) && argOk)
            return true;
        if (protocol.RequestMeta != null && protocol.RequestMeta[AstraMcpProtocol.ApprovalMetaKey] is JsonValue metaVal && metaVal.TryGetValue<bool>(out bool metaOk) && metaOk)
            return true;
        return false;
    }

    private JsonObject FormatToolResult(JsonNode idNode, AstraMcpToolResult execResult)
    {
        switch (execResult.Kind)
        {
            case AstraMcpResultKind.InputRequired:
            {
                var result = new JsonObject
                {
                    ["resultType"] = "input_required",
                    ["requestId"] = execResult.RequestId,
                    ["message"] = execResult.Message,
                    ["inputSchema"] = execResult.InputSchema.DeepClone(),
                    ["content"] = new JsonArray
                    {
                        new JsonObject
                        {
                            ["type"] = "text",
                            ["text"] = execResult.Message,
                        }
                    },
                    ["isError"] = false,
                };
                if (execResult.Context != null)
                {
                    result["context"] = execResult.Context.DeepClone();
                    result["structuredContent"] = execResult.Context.DeepClone();
                }
                return BuildResultResponse(idNode, result);
            }
            case AstraMcpResultKind.Task:
            {
                JsonObject taskJson = execResult.TaskRecord.ToJson(includeResult: false, execResult.PollIntervalMs);
                var result = new JsonObject
                {
                    ["resultType"] = "task",
                    ["task"] = taskJson,
                    ["content"] = new JsonArray
                    {
                        new JsonObject
                        {
                            ["type"] = "text",
                            ["text"] = taskJson.ToJsonString(CompactJson),
                        }
                    },
                    ["structuredContent"] = taskJson.DeepClone(),
                    ["isError"] = false,
                };
                return BuildResultResponse(idNode, result);
            }
            case AstraMcpResultKind.Image:
            {
                JsonNode metaPayload = execResult.Payload ?? new JsonObject();
                var result = new JsonObject
                {
                    ["resultType"] = "complete",
                    ["content"] = new JsonArray
                    {
                        new JsonObject
                        {
                            ["type"] = "image",
                            ["data"] = execResult.ImageBase64,
                            ["mimeType"] = execResult.ImageMimeType,
                        },
                        new JsonObject
                        {
                            ["type"] = "text",
                            ["text"] = metaPayload.ToJsonString(CompactJson),
                        },
                    },
                    ["structuredContent"] = metaPayload.DeepClone(),
                    ["isError"] = false,
                };
                return BuildResultResponse(idNode, result);
            }
            default:
            {
                JsonNode payload = execResult.Payload ?? new JsonObject();
                bool isErr = payload is JsonObject po
                    && po["ok"] is JsonValue success
                    && success.TryGetValue<bool>(out bool ok) && !ok;

                var result = new JsonObject
                {
                    ["resultType"] = "complete",
                    ["content"] = new JsonArray
                    {
                        new JsonObject
                        {
                            ["type"] = "text",
                            ["text"] = payload.ToJsonString(CompactJson),
                        }
                    },
                    ["structuredContent"] = payload.DeepClone(),
                    ["isError"] = isErr,
                };
                return BuildResultResponse(idNode, result);
            }
        }
    }

    private JsonObject HandleTasksGet(JsonNode idNode, JsonObject paramObj)
    {
        if (_tasks == null) return BuildErrorResponse(idNode, -32603, "Task manager is unavailable.");
        string taskId = paramObj["taskId"]?.GetValue<string>() ?? "";
        if (string.IsNullOrEmpty(taskId)) return BuildErrorResponse(idNode, -32602, "tasks/get requires a non-empty taskId.");
        if (_tasks.TryGetTask(taskId, out var rec)) return BuildResultResponse(idNode, rec.ToJson(includeResult: true));
        return BuildErrorResponse(idNode, -32602, "Unknown taskId: " + taskId);
    }

    private JsonObject HandleTasksUpdate(JsonNode idNode, JsonObject paramObj)
    {
        if (_tasks == null) return BuildErrorResponse(idNode, -32603, "Task manager is unavailable.");
        string taskId = paramObj["taskId"]?.GetValue<string>() ?? "";
        if (string.IsNullOrEmpty(taskId)) return BuildErrorResponse(idNode, -32602, "tasks/update requires a non-empty taskId.");

        JsonObject input = paramObj["input"] as JsonObject ?? new JsonObject();
        if (_tasks.UpdateTaskInput(taskId, input, out var rec, out string err))
            return BuildResultResponse(idNode, rec.ToJson(includeResult: true));
        return BuildErrorResponse(idNode, -32602, err ?? ("Unable to update taskId: " + taskId));
    }

    private JsonObject HandleTasksCancel(JsonNode idNode, JsonObject paramObj)
    {
        if (_tasks == null) return BuildErrorResponse(idNode, -32603, "Task manager is unavailable.");
        string taskId = paramObj["taskId"]?.GetValue<string>() ?? "";
        if (string.IsNullOrEmpty(taskId)) return BuildErrorResponse(idNode, -32602, "tasks/cancel requires a non-empty taskId.");
        bool cancelled = _tasks.CancelTask(taskId);
        _tasks.TryGetTask(taskId, out var rec);
        return BuildResultResponse(idNode, new JsonObject
        {
            ["taskId"] = taskId,
            ["cancelled"] = cancelled,
            ["status"] = rec != null ? AstraMcpTaskRecord.FormatStatus(rec.State) : "unknown",
        });
    }

    private JsonObject HandleResourcesList(JsonNode idNode)
    {
        return BuildResultResponse(idNode, new JsonObject
        {
            ["resources"] = _registry.BuildResourcesListJson(),
            ["ttlMs"] = 30000,
            ["cacheScope"] = "private",
        });
    }

    private JsonObject HandleResourcesRead(JsonNode idNode, JsonObject paramObj)
    {
        string uri = paramObj["uri"]?.GetValue<string>() ?? "";
        if (!_registry.TryGetResource(uri, out var resource))
            return BuildErrorResponse(idNode, -32602, "Unknown resource URI: " + uri);

        string text = resource.Reader();
        return BuildResultResponse(idNode, new JsonObject
        {
            ["contents"] = new JsonArray
            {
                new JsonObject
                {
                    ["uri"] = resource.Uri,
                    ["mimeType"] = resource.MimeType,
                    ["text"] = text ?? "",
                }
            },
            ["ttlMs"] = resource.CacheTtlMs,
            ["cacheScope"] = "private",
        });
    }

    private JsonObject HandlePromptsList(JsonNode idNode)
    {
        return BuildResultResponse(idNode, new JsonObject
        {
            ["prompts"] = _registry.BuildPromptsListJson(),
            ["ttlMs"] = 30000,
            ["cacheScope"] = "private",
        });
    }

    private JsonObject HandlePromptsGet(JsonNode idNode, JsonObject paramObj)
    {
        string name = paramObj["name"]?.GetValue<string>() ?? "";
        JsonObject arguments = paramObj["arguments"] as JsonObject ?? new JsonObject();
        if (!_registry.TryBuildPromptGet(name, arguments, out var promptResult))
            return BuildErrorResponse(idNode, -32602, "Unknown prompt/snippet: " + name);
        return BuildResultResponse(idNode, promptResult);
    }

    public JsonObject BuildServerInfoJson() => new()
    {
        ["name"] = ServerName,
        ["version"] = ServerVersion,
    };

    private JsonObject BuildCapabilitiesJson()
    {
        return new JsonObject
        {
            ["tools"] = new JsonObject { ["listChanged"] = true },
            ["resources"] = new JsonObject { ["subscribe"] = false, ["listChanged"] = true },
            ["prompts"] = new JsonObject { ["listChanged"] = true },
            ["subscriptions"] = new JsonObject { ["listen"] = true },
            ["extensions"] = new JsonObject
            {
                [AstraMcpProtocol.TasksExtensionId] = new JsonObject
                {
                    ["supportedMethods"] = new JsonArray("tasks/get", "tasks/update", "tasks/cancel"),
                    ["pollIntervalMs"] = 250,
                },
                [AstraMcpProtocol.CodeModeExtensionId] = new JsonObject
                {
                    ["enabled"] = EnableCodeMode,
                    ["searchTool"] = "arch_search",
                    ["executeTool"] = "arch_execute",
                },
                [AstraMcpProtocol.NativeAbiExtensionId] = _nativeAbiProvider?.Invoke() ?? new JsonObject { ["available"] = false },
            },
        };
    }

    private JsonObject BuildResultResponse(JsonNode id, JsonObject resultObject)
    {
        if (!resultObject.ContainsKey("resultType"))
            resultObject["resultType"] = "complete";

        JsonObject responseMeta = resultObject["_meta"] as JsonObject ?? new JsonObject();
        responseMeta[AstraMcpProtocol.ServerInfoMetaKey] = BuildServerInfoJson();
        resultObject["_meta"] = responseMeta;

        return new JsonObject
        {
            ["jsonrpc"] = "2.0",
            ["id"] = id,
            ["result"] = resultObject,
        };
    }

    public static JsonObject BuildErrorResponse(JsonNode id, int code, string message, JsonNode data = null)
    {
        var err = new JsonObject
        {
            ["code"] = code,
            ["message"] = message,
        };
        if (data != null)
            err["data"] = data.DeepClone();

        return new JsonObject
        {
            ["jsonrpc"] = "2.0",
            ["id"] = id,
            ["error"] = err,
        };
    }

    public static int GetRpcErrorCode(JsonObject response)
    {
        return response?["error"]?["code"] is JsonValue code && code.TryGetValue<int>(out int value)
            ? value
            : 0;
    }
}
