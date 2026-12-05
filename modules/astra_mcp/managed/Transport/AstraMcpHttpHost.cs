using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;

namespace Astra.Mcp;

/// <summary>
/// Loopback-only Streamable HTTP + SSE host for MCP 2.0 (2026-07-28).
/// </summary>
public sealed class AstraMcpHttpHost : IDisposable
{
    private sealed class PendingMcpCommand
    {
        public JsonObject Request;
        public AstraMcpProtocolContext Protocol;
        public TaskCompletionSource<JsonObject> Completion;
    }

    private readonly AstraMcpRouter _router;
    private readonly ConcurrentQueue<PendingMcpCommand> _mainThreadQueue = new();

    private HttpListener _listener;
    private CancellationTokenSource _cts;
    private int _completedRequests;

    public int ListenPort { get; private set; }
    public string EndpointPath { get; set; } = "/mcp";
    public string RequiredAuthToken { get; set; } = "";
    public bool RequireAuthToken { get; set; } = true;
    public bool IsListening { get; private set; }
    public int CompletedRequestCount => Volatile.Read(ref _completedRequests);
    public string EndpointUrl => "http://127.0.0.1:" + ListenPort + NormalizePath(EndpointPath);

    public AstraMcpHttpHost(AstraMcpRouter router)
    {
        _router = router ?? throw new ArgumentNullException(nameof(router));
    }

    public bool Start(int port, out string error)
    {
        error = null;
        if (IsListening) return true;
        if (RequireAuthToken && string.IsNullOrWhiteSpace(RequiredAuthToken))
        {
            error = "RequiredAuthToken is empty.";
            return false;
        }

        int resolvedPort = port == 0 ? AllocateEphemeralLoopbackPort() : port;
        try
        {
            string prefix = "http://127.0.0.1:" + resolvedPort + "/";
            _listener = new HttpListener();
            _listener.Prefixes.Add(prefix);
            _listener.Start();

            ListenPort = resolvedPort;
            _cts = new CancellationTokenSource();
            IsListening = true;

            HttpListener listener = _listener;
            CancellationToken ct = _cts.Token;
            _ = Task.Run(() => AcceptLoopAsync(listener, ct));
            return true;
        }
        catch (Exception ex)
        {
            error = ex.Message;
            IsListening = false;
            try { _listener?.Close(); } catch { }
            _listener = null;
            return false;
        }
    }

    public void Stop()
    {
        if (!IsListening && _listener == null) return;
        IsListening = false;
        try { _cts?.Cancel(); } catch { }
        _router.Subscriptions.CompleteAll();
        try { _listener?.Stop(); _listener?.Close(); } catch { }
        _cts?.Dispose();
        _listener = null;
        _cts = null;

        while (_mainThreadQueue.TryDequeue(out var pending))
            pending.Completion.TrySetCanceled();
    }

    public void Dispose() => Stop();

    public int DrainMainThreadQueue(int maxPerFrame = 16)
    {
        int processed = 0;
        int limit = Math.Clamp(maxPerFrame, 1, 128);
        while (processed < limit && _mainThreadQueue.TryDequeue(out var cmd))
        {
            processed++;
            if (cmd.Completion.Task.IsCompleted) continue;
            try
            {
                JsonObject resp = _router.Dispatch(cmd.Request, cmd.Protocol);
                Interlocked.Increment(ref _completedRequests);
                cmd.Completion.TrySetResult(resp);
            }
            catch (Exception ex)
            {
                JsonNode idNode = cmd.Request != null && cmd.Request.ContainsKey("id")
                    ? cmd.Request["id"]?.DeepClone()
                    : null;
                cmd.Completion.TrySetResult(AstraMcpRouter.BuildErrorResponse(idNode, -32603, "Internal error: " + ex.Message));
            }
        }
        return processed;
    }

    private async Task AcceptLoopAsync(HttpListener listener, CancellationToken ct)
    {
        while (!ct.IsCancellationRequested && listener.IsListening)
        {
            HttpListenerContext ctx;
            try
            {
                ctx = await listener.GetContextAsync().ConfigureAwait(false);
            }
            catch
            {
                break;
            }

            _ = Task.Run(() => HandleHttpContextAsync(ctx, ct), ct);
        }
    }

    private async Task HandleHttpContextAsync(HttpListenerContext ctx, CancellationToken ct)
    {
        var req = ctx.Request;
        var res = ctx.Response;
        bool closeOutputStream = true;
        res.ContentType = "application/json; charset=utf-8";

        try
        {
            string origin = req.Headers["Origin"];
            if (origin != null && !IsAllowedLoopbackOrigin(origin, ListenPort))
            {
                res.StatusCode = 403;
                await WriteJsonAsync(res, new JsonObject { ["error"] = "Origin not allowed" }.ToJsonString(AstraMcpRouter.CompactJson)).ConfigureAwait(false);
                return;
            }

            string path = req.Url != null ? req.Url.AbsolutePath : "";
            string expectedPath = NormalizePath(EndpointPath);
            if (!string.Equals(path, expectedPath, StringComparison.OrdinalIgnoreCase))
            {
                res.StatusCode = 404;
                await WriteJsonAsync(res, new JsonObject { ["error"] = "Not found. Use POST " + expectedPath }.ToJsonString(AstraMcpRouter.CompactJson)).ConfigureAwait(false);
                return;
            }

            if (RequireAuthToken && !AstraMcpProtocol.VerifyAuthToken(req.Headers["X-Arch-Mcp-Token"], req.Headers["Authorization"], RequiredAuthToken))
            {
                res.StatusCode = 401;
                await WriteJsonAsync(res, new JsonObject { ["error"] = "Missing or invalid authentication token" }.ToJsonString(AstraMcpRouter.CompactJson)).ConfigureAwait(false);
                return;
            }

            if (!string.Equals(req.HttpMethod, "POST", StringComparison.OrdinalIgnoreCase))
            {
                res.StatusCode = 405;
                res.Headers["Allow"] = "POST";
                await WriteJsonAsync(res, new JsonObject { ["error"] = "Method not allowed" }.ToJsonString(AstraMcpRouter.CompactJson)).ConfigureAwait(false);
                return;
            }

            JsonObject rpcObj;
            try
            {
                const int maxRequestBytes = 2 * 1024 * 1024;
                using var buffer = new MemoryStream();
                var scratch = new byte[8192];
                int count;
                while ((count = await req.InputStream.ReadAsync(scratch.AsMemory(), ct).ConfigureAwait(false)) > 0)
                {
                    if (buffer.Length + count > maxRequestBytes)
                    {
                        res.StatusCode = 413;
                        return;
                    }
                    buffer.Write(scratch, 0, count);
                }
                buffer.Position = 0;
                rpcObj = JsonNode.Parse(buffer) as JsonObject;
            }
            catch (Exception parseEx)
            {
                res.StatusCode = 400;
                await WriteJsonAsync(res, AstraMcpRouter.BuildErrorResponse(null, -32700, "Parse error: " + parseEx.Message).ToJsonString(AstraMcpRouter.CompactJson)).ConfigureAwait(false);
                return;
            }

            if (rpcObj == null)
            {
                res.StatusCode = 400;
                await WriteJsonAsync(res, AstraMcpRouter.BuildErrorResponse(null, -32600, "Invalid JSON-RPC request object").ToJsonString(AstraMcpRouter.CompactJson)).ConfigureAwait(false);
                return;
            }

            if (!AstraMcpProtocol.TryResolveRequest(
                    rpcObj,
                    req.Headers["MCP-Protocol-Version"],
                    req.Headers["Mcp-Method"],
                    req.Headers["Mcp-Name"],
                    out AstraMcpProtocolContext protocol,
                    out AstraMcpProtocolError protocolError))
            {
                res.StatusCode = protocolError.HttpStatusCode;
                await WriteJsonAsync(res, AstraMcpRouter.BuildErrorResponse(
                    rpcObj["id"]?.DeepClone(),
                    protocolError.Code,
                    protocolError.Message,
                    protocolError.Data).ToJsonString(AstraMcpRouter.CompactJson)).ConfigureAwait(false);
                return;
            }

            res.Headers["MCP-Protocol-Version"] = protocol.Version;

            string method = rpcObj["method"]?.GetValue<string>() ?? "";
            if (method == "subscriptions/listen")
            {
                closeOutputStream = false;
                await StreamSubscriptionsAsync(res, rpcObj, ct).ConfigureAwait(false);
                return;
            }

            JsonObject rpcResp;
            if (_router.CanDispatchOffMainThread(rpcObj))
            {
                rpcResp = _router.Dispatch(rpcObj, protocol);
                Interlocked.Increment(ref _completedRequests);
            }
            else
            {
                var tcs = new TaskCompletionSource<JsonObject>(TaskCreationOptions.RunContinuationsAsynchronously);
                _mainThreadQueue.Enqueue(new PendingMcpCommand
                {
                    Request = rpcObj,
                    Protocol = protocol,
                    Completion = tcs,
                });

                using var timeoutCts = CancellationTokenSource.CreateLinkedTokenSource(ct);
                timeoutCts.CancelAfter(TimeSpan.FromSeconds(15));
                using (timeoutCts.Token.Register(() => tcs.TrySetCanceled()))
                {
                    rpcResp = await tcs.Task.ConfigureAwait(false);
                }
            }

            res.StatusCode = AstraMcpRouter.GetRpcErrorCode(rpcResp) == -32601 ? 404 : 200;
            await WriteJsonAsync(res, rpcResp.ToJsonString(AstraMcpRouter.CompactJson)).ConfigureAwait(false);
        }
        catch (TaskCanceledException)
        {
            if (closeOutputStream)
            {
                res.StatusCode = 504;
                await WriteJsonAsync(res, new JsonObject { ["error"] = "Main-thread MCP dispatch timed out" }.ToJsonString(AstraMcpRouter.CompactJson)).ConfigureAwait(false);
            }
        }
        catch (Exception ex)
        {
            if (closeOutputStream)
            {
                try
                {
                    res.StatusCode = 500;
                    await WriteJsonAsync(res, AstraMcpRouter.BuildErrorResponse(null, -32603, ex.Message).ToJsonString(AstraMcpRouter.CompactJson)).ConfigureAwait(false);
                }
                catch { }
            }
        }
        finally
        {
            if (closeOutputStream)
            {
                try { res.OutputStream.Close(); } catch { }
            }
        }
    }

    private async Task StreamSubscriptionsAsync(HttpListenerResponse res, JsonObject rpcObj, CancellationToken ct)
    {
        var filters = new List<string>();
        if (rpcObj["params"]?["events"] is JsonArray eventsArr)
        {
            foreach (JsonNode n in eventsArr)
            {
                string s = n?.ToString();
                if (!string.IsNullOrWhiteSpace(s))
                    filters.Add(s);
            }
        }

        res.StatusCode = 200;
        res.ContentType = "text/event-stream; charset=utf-8";
        res.Headers["Cache-Control"] = "no-cache";
        res.SendChunked = true;

        using AstraMcpSubscriptionHub.SubscriptionStream stream = _router.Subscriptions.Subscribe(filters);
        try
        {
            byte[] hello = Encoding.UTF8.GetBytes(": connected\n\n");
            await res.OutputStream.WriteAsync(hello, ct).ConfigureAwait(false);
            await res.OutputStream.FlushAsync(ct).ConfigureAwait(false);

            while (!ct.IsCancellationRequested)
            {
                using var heartbeatCts = CancellationTokenSource.CreateLinkedTokenSource(ct);
                heartbeatCts.CancelAfter(TimeSpan.FromSeconds(15));

                try
                {
                    if (await stream.Reader.WaitToReadAsync(heartbeatCts.Token).ConfigureAwait(false))
                    {
                        while (stream.Reader.TryRead(out string frame))
                        {
                            byte[] bytes = Encoding.UTF8.GetBytes(frame);
                            await res.OutputStream.WriteAsync(bytes, ct).ConfigureAwait(false);
                        }
                        await res.OutputStream.FlushAsync(ct).ConfigureAwait(false);
                    }
                    else
                    {
                        break;
                    }
                }
                catch (OperationCanceledException) when (!ct.IsCancellationRequested)
                {
                    byte[] ping = Encoding.UTF8.GetBytes(": keepalive\n\n");
                    await res.OutputStream.WriteAsync(ping, ct).ConfigureAwait(false);
                    await res.OutputStream.FlushAsync(ct).ConfigureAwait(false);
                }
            }
        }
        catch { }
        finally
        {
            try { res.OutputStream.Close(); } catch { }
        }
    }

    private static bool IsAllowedLoopbackOrigin(string origin, int port) =>
        string.Equals(origin, "http://127.0.0.1:" + port, StringComparison.OrdinalIgnoreCase)
        || string.Equals(origin, "http://localhost:" + port, StringComparison.OrdinalIgnoreCase);

    private static int AllocateEphemeralLoopbackPort()
    {
        using var tcp = new TcpListener(IPAddress.Loopback, 0);
        tcp.Start();
        return ((IPEndPoint)tcp.LocalEndpoint).Port;
    }

    private static async Task WriteJsonAsync(HttpListenerResponse res, string json)
    {
        byte[] bytes = Encoding.UTF8.GetBytes(json);
        res.ContentLength64 = bytes.Length;
        await res.OutputStream.WriteAsync(bytes, 0, bytes.Length).ConfigureAwait(false);
    }

    private static string NormalizePath(string p)
    {
        if (string.IsNullOrEmpty(p)) return "/mcp";
        return p.StartsWith("/") ? p : "/" + p;
    }
}
