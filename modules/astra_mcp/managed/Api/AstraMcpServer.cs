using System;
using System.Reflection;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace Astra.Mcp;

/// <summary>
/// Self-contained MCP 2.0 (2026-07-28) server instance exposing Unity-style strongly typed
/// tool/resource registration, automatic schema generation, Code Mode 2.0, tasks, and SSE events.
/// </summary>
public sealed class AstraMcpServer : IDisposable
{
    public AstraMcpToolRegistry Registry { get; } = new();
    public AstraMcpTaskManager Tasks { get; } = new();
    public AstraMcpSubscriptionHub Subscriptions { get; } = new();
    public AstraMcpRouter Router { get; }
    public AstraMcpCodeMode CodeMode { get; }

    private AstraMcpHttpHost _host;
    private AstraMcpConfig _config;

    public bool IsRunning => _host != null && _host.IsListening;
    public int ListenPort => _host?.ListenPort ?? (_config?.Port ?? 0);
    public string EndpointUrl => _host?.EndpointUrl ?? "";
    public int CompletedRequestCount => _host?.CompletedRequestCount ?? 0;

    public AstraMcpServer()
    {
        Router = new AstraMcpRouter(Registry, Tasks, Subscriptions);
        Router.SetNativeAbiInfoProvider(AstraMcpNativeAbi.DescribeCapability);
        CodeMode = new AstraMcpCodeMode(Registry, Tasks);
        CodeMode.RegisterMetaTools();
        AstraSystemMonitorMcp.Register(Registry);
    }

    public bool Start(AstraMcpConfig config, out string error)
    {
        error = null;
        _config = config ?? new AstraMcpConfig();

        if (!string.IsNullOrWhiteSpace(_config.SnippetPersistencePath))
            Registry.ConfigureSnippetPersistence(_config.SnippetPersistencePath);

        Router.EnableCodeMode = _config.EnableCodeMode;
        Router.ServerName = string.IsNullOrWhiteSpace(_config.ServerName) ? "Astra.Mcp" : _config.ServerName;
        Router.ServerVersion = string.IsNullOrWhiteSpace(_config.ServerVersion) ? "2.0.0" : _config.ServerVersion;

        if (_host != null && _host.IsListening)
            return true;

        _host = new AstraMcpHttpHost(Router)
        {
            EndpointPath = _config.EndpointPath,
            RequiredAuthToken = _config.AuthToken ?? "",
            RequireAuthToken = _config.RequireAuthToken,
        };

        if (!_host.Start(_config.Port, out error))
        {
            _host.Dispose();
            _host = null;
            return false;
        }
        return true;
    }

    public void Stop()
    {
        if (_host == null) return;
        _host.Stop();
        _host.Dispose();
        _host = null;
    }

    public void Dispose() => Stop();

    public int DrainMainThreadQueue(int maxCommands = -1)
    {
        if (_host == null) return 0;
        int limit = maxCommands > 0 ? maxCommands : (_config?.MaxCommandsPerFrame ?? 16);
        return _host.DrainMainThreadQueue(limit);
    }

    public void Tick(float dt)
    {
        DrainMainThreadQueue();
        Tasks.TickBudgeted(dt, _config?.TaskBudgetMs ?? 2.5);
    }

    public void RegisterTool(AstraMcpToolDefinition tool) => Registry.RegisterTool(tool);
    public void RegisterResource(AstraMcpResourceDefinition resource) => Registry.RegisterResource(resource);

    public void RegisterTool<TArgs, TResult>(
        string name,
        string description,
        Func<TArgs, TResult> handler,
        string category = "game",
        string[] tags = null,
        bool requiresApproval = false,
        bool threadSafe = false)
    {
        if (handler == null) throw new ArgumentNullException(nameof(handler));
        JsonObject schema = AstraMcpSchemaGenerator.GenerateTypeSchema(typeof(TArgs));
        Registry.RegisterTool(new AstraMcpToolDefinition(
            name,
            description,
            schema,
            args =>
            {
                var typedArgs = (TArgs)AstraMcpSchemaGenerator.BindValue(args, typeof(TArgs));
                TResult res = handler(typedArgs);
                return AstraMcpSchemaGenerator.SerializeResult(res);
            },
            category: category,
            tags: tags,
            requiresApproval: requiresApproval,
            threadSafe: threadSafe));
    }

    public void RegisterTool<TResult>(
        string name,
        string description,
        Func<TResult> handler,
        string category = "game",
        string[] tags = null,
        bool requiresApproval = false,
        bool threadSafe = false)
    {
        if (handler == null) throw new ArgumentNullException(nameof(handler));
        Registry.RegisterTool(new AstraMcpToolDefinition(
            name,
            description,
            AstraMcpToolDefinition.CreateEmptyObjectSchema(),
            _ => AstraMcpSchemaGenerator.SerializeResult(handler()),
            category: category,
            tags: tags,
            requiresApproval: requiresApproval,
            threadSafe: threadSafe));
    }

    public int RegisterToolsFrom(object target)
    {
        if (target == null) throw new ArgumentNullException(nameof(target));
        return ScanAndRegister(target.GetType(), target);
    }

    public int RegisterStaticTools(Type type)
    {
        if (type == null) throw new ArgumentNullException(nameof(type));
        return ScanAndRegister(type, null);
    }

    private int ScanAndRegister(Type type, object instance)
    {
        BindingFlags flags = BindingFlags.Public | BindingFlags.NonPublic |
            (instance != null ? BindingFlags.Instance | BindingFlags.Static : BindingFlags.Static);

        int count = 0;
        foreach (MethodInfo method in type.GetMethods(flags))
        {
            object targetObj = method.IsStatic ? null : instance;

            var toolAttr = method.GetCustomAttribute<AstraToolAttribute>();
            if (toolAttr != null && !string.IsNullOrWhiteSpace(toolAttr.Name))
            {
                JsonObject schema = AstraMcpSchemaGenerator.GenerateMethodInputSchema(method);
                MethodInfo captured = method;
                Registry.RegisterTool(new AstraMcpToolDefinition(
                    toolAttr.Name,
                    toolAttr.Description,
                    schema,
                    args =>
                    {
                        object[] callArgs = AstraMcpSchemaGenerator.BindMethodParameters(captured, args);
                        object ret = captured.Invoke(targetObj, callArgs);
                        return AstraMcpSchemaGenerator.SerializeResult(ret);
                    },
                    category: toolAttr.Category,
                    tags: toolAttr.Tags,
                    isAsyncTask: toolAttr.IsAsyncTask,
                    requiresApproval: toolAttr.RequiresApproval,
                    threadSafe: toolAttr.ThreadSafe));
                count++;
            }

            var resAttr = method.GetCustomAttribute<AstraResourceAttribute>();
            if (resAttr != null && !string.IsNullOrWhiteSpace(resAttr.Uri) && method.GetParameters().Length == 0)
            {
                MethodInfo captured = method;
                Registry.RegisterResource(new AstraMcpResourceDefinition(
                    resAttr.Uri,
                    string.IsNullOrWhiteSpace(resAttr.Name) ? resAttr.Uri : resAttr.Name,
                    resAttr.Description,
                    resAttr.MimeType,
                    () =>
                    {
                        object ret = captured.Invoke(targetObj, null);
                        if (ret is string s) return s;
                        if (ret is JsonNode jn) return jn.ToJsonString();
                        return JsonSerializer.Serialize(ret, AstraMcpSchemaGenerator.DtoJsonOptions);
                    },
                    cacheTtlMs: resAttr.CacheTtlMs,
                    threadSafe: resAttr.ThreadSafe));
                count++;
            }
        }
        return count;
    }

    public AstraMcpTaskRecord StartTask(string operationName, IAstraAsyncJob job) => Tasks.StartTask(operationName, job);

    public void PublishEvent(string notificationMethod, object payload = null)
    {
        JsonObject obj = payload switch
        {
            null => new JsonObject(),
            JsonObject jo => jo,
            _ => JsonSerializer.SerializeToNode(payload, AstraMcpSchemaGenerator.DtoJsonOptions) as JsonObject ?? new JsonObject(),
        };
        Subscriptions.PublishNotification(notificationMethod, obj);
    }
}
