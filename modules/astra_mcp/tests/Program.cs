using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Net.Http;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;
using Astra.Mcp;

namespace Astra.Mcp.Tests;

internal enum EnemyFaction { Guard, Drone, Boss }

internal sealed class SpawnRequest
{
    [AstraParam("Enemy archetype identifier")]
    public string Archetype { get; set; } = "drone";

    [AstraParam("Number of units to spawn")]
    public int Count { get; set; } = 1;

    public Godot.Vector3 Origin { get; set; }
}

internal sealed record SpawnResponse(bool Spawned, string Archetype, int Count, float OriginX);

internal sealed class SampleGameController
{
    [AstraTool("unity_damage_target", Description = "Applies typed damage with enum + float parameters.", Category = "combat", Tags = new[] { "combat", "unity-style" })]
    public object ApplyDamage(
        [AstraParam("Target entity name")] string target,
        [AstraParam("Damage amount")] float amount,
        EnemyFaction faction = EnemyFaction.Guard)
    {
        return new { target, amount, faction = faction.ToString() };
    }

    [AstraResource("astra://game/wave", Name = "Wave State", Description = "Current wave state.", ThreadSafe = true, CacheTtlMs = 200)]
    public object ReadWave() => new { wave = 4, enemiesRemaining = 12 };
}

internal static class SampleStaticTools
{
    [AstraTool("unity_static_ping_state", Description = "Thread-safe static attribute tool.", Category = "debug", ThreadSafe = true)]
    public static int GetMagicNumber() => 777;
}

internal sealed class InteractiveDemoJob : IAstraInteractiveAsyncJob
{
    private int _step;
    private string _confirmedLabel;
    private bool _waiting;

    public string JobName => "interactive_demo_job";
    public float Progress01 => Math.Clamp(_step / 3f, 0f, 1f);
    public string StatusMessage => _waiting ? "Awaiting confirmation label" : $"Step {_step}/3";
    public bool IsWaitingForInput => _waiting;

    public JsonObject GetPendingInputRequest() => new()
    {
        ["message"] = "Provide a confirmation label to continue.",
        ["inputSchema"] = new JsonObject
        {
            ["type"] = "object",
            ["properties"] = new JsonObject { ["label"] = new JsonObject { ["type"] = "string" } },
            ["required"] = new JsonArray("label"),
        },
    };

    public bool TrySubmitInput(JsonObject input, out string error)
    {
        string lbl = input?["label"]?.ToString();
        if (string.IsNullOrWhiteSpace(lbl))
        {
            error = "label is required";
            return false;
        }
        _confirmedLabel = lbl;
        _waiting = false;
        error = null;
        return true;
    }

    public bool Step(float dt)
    {
        _step++;
        if (_step == 1 && string.IsNullOrEmpty(_confirmedLabel))
        {
            _waiting = true;
            return false;
        }
        return _step >= 3;
    }

    public JsonNode BuildResult() => new JsonObject
    {
        ["ok"] = true,
        ["confirmedLabel"] = _confirmedLabel ?? "",
        ["steps"] = _step,
    };

    public void OnCancel() { }
}

internal sealed class InfiniteJob : IAstraAsyncJob
{
    public string JobName => "infinite_job";
    public float Progress01 => 0.1f;
    public string StatusMessage => "Running";
    public bool Step(float dt) => false;
    public JsonNode BuildResult() => new JsonObject();
    public void OnCancel() { }
}

internal static partial class Program
{
    private const string Token = "astra_mcp_2026_07_28_test_token";

    public static async Task<int> Main()
    {
        string tempSnippetPath = Path.Combine(Path.GetTempPath(), $"astra_mcp_snippets_{Guid.NewGuid():N}.json");
        var server = new AstraMcpServer();
        RegisterDemoOperations(server);
        AstraPoseWarpingMcp.Register(server.Registry, () => null);

        if (!server.Start(new AstraMcpConfig
        {
            Port = 0,
            AuthToken = Token,
            RequireAuthToken = true,
            EnableCodeMode = true,
            SnippetPersistencePath = tempSnippetPath,
        }, out string startErr))
        {
            Console.Error.WriteLine("AstraMcpServer failed to start: " + startErr);
            return 1;
        }

        int pumpEnabled = 1;
        using var pumpCts = new CancellationTokenSource();
        var pumpTask = Task.Run(async () =>
        {
            while (!pumpCts.IsCancellationRequested)
            {
                if (Volatile.Read(ref pumpEnabled) == 1)
                    server.Tick(0.016f);
                await Task.Delay(10, pumpCts.Token).ConfigureAwait(false);
            }
        });

        using var http = new HttpClient { Timeout = TimeSpan.FromSeconds(10) };
        string url = server.EndpointUrl;

        try
        {
            await RunTest("1. Auth & Security", () => TestAuthAndSecurityAsync(http, url, server.ListenPort));
            await RunTest("2. Strict MCP 2026-07-28 Protocol", () => TestStrictProtocolAsync(http, url));
            await RunTest("3. server/discover Capabilities & Cache Hints", () => TestDiscoverAsync(http, url));
            await RunTest("4. Off-Main-Thread Fast Path", async () =>
            {
                Volatile.Write(ref pumpEnabled, 0);
                await TestOffMainThreadAsync(http, url);
                Volatile.Write(ref pumpEnabled, 1);
                await TestMainThreadExecutionAsync(http, url);
            });
            await RunTest("5. Code Mode 2.0, MRTR & Prompts Persistence", () => TestCodeModeAndPromptsAsync(http, url, tempSnippetPath));
            await RunTest("6. Official io.modelcontextprotocol/tasks Lifecycle", () => TestTasksExtensionAsync(http, url));
            await RunTest("7. Multimodal Image Content Block", () => TestImageContentAsync(http, url));
            await RunTest("8. subscriptions/listen SSE Stream", () => TestSubscriptionsSseAsync(http, url, server));
            await RunTest("9. Concurrent Multi-Agent Stress", () => TestConcurrencyAsync(http, url));
            await RunTest("10. C++ ABI Struct Layout Parity", () => { VerifyAbiStructs(); return Task.CompletedTask; });
            await RunTest("11. Unity-Style AstraMcp Strong API", () => TestUnityStyleStrongApiAsync(http));
            await RunTest("12. Pre-emptive approval refused (D2-F3)", () => TestPreemptiveApprovalRefusedAsync(http, url));

            Console.WriteLine("ALL 11 ASTRA.MCP 2.0 + ABI + UNITY-STYLE API SUITES PASSED.");
            return 0;
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine("TEST SUITE FAILED: " + ex);
            return 1;
        }
        finally
        {
            pumpCts.Cancel();
            try { await pumpTask; } catch { }
            server.Dispose();
            AstraMcpRuntime.Shutdown();
            try { if (File.Exists(tempSnippetPath)) File.Delete(tempSnippetPath); } catch { }
        }
    }

    private static async Task RunTest(string name, Func<Task> body)
    {
        Console.Write($"[RUN] {name}... ");
        await body();
        Console.WriteLine("PASS");
    }

    private static void RegisterDemoOperations(AstraMcpServer server)
    {
        server.RegisterTool(new AstraMcpToolDefinition(
            "demo_list_entities",
            "Lists sample entities with stamina and team fields.",
            AstraMcpToolDefinition.CreateEmptyObjectSchema(),
            _ => new JsonObject
            {
                ["ok"] = true,
                ["entities"] = new JsonArray
                {
                    new JsonObject { ["id"] = 1, ["name"] = "Alpha", ["team"] = "blue", ["stamina"] = 90 },
                    new JsonObject { ["id"] = 2, ["name"] = "Bravo", ["team"] = "red", ["stamina"] = 20 },
                    new JsonObject { ["id"] = 3, ["name"] = "Charlie", ["team"] = "red", ["stamina"] = 15 },
                },
            },
            category: "ecs",
            tags: new[] { "entities", "ecs", "demo" }
        ));

        server.RegisterTool(new AstraMcpToolDefinition(
            "demo_mutate_entity",
            "Mutating tool requiring user approval.",
            new JsonObject
            {
                ["type"] = "object",
                ["properties"] = new JsonObject { ["label"] = new JsonObject { ["type"] = "string" } },
            },
            args => new JsonObject
            {
                ["ok"] = true,
                ["appliedLabel"] = args["label"]?.ToString() ?? "",
            },
            category: "ecs",
            tags: new[] { "mutate", "approval" },
            requiresApproval: true
        ));

        server.RegisterTool(new AstraMcpToolDefinition(
            "demo_start_interactive_task",
            "Starts an interactive MCP task that requests mid-flight input.",
            AstraMcpToolDefinition.CreateEmptyObjectSchema(),
            _ => server.StartTask("demo_start_interactive_task", new InteractiveDemoJob()).ToJson(false),
            category: "tasks",
            isAsyncTask: true
        ));

        server.RegisterTool(new AstraMcpToolDefinition(
            "demo_start_infinite_task",
            "Starts a cancellable infinite background job.",
            AstraMcpToolDefinition.CreateEmptyObjectSchema(),
            _ => server.StartTask("demo_start_infinite_task", new InfiniteJob()).ToJson(false),
            category: "tasks",
            isAsyncTask: true
        ));

        server.RegisterTool(new AstraMcpToolDefinition(
            "demo_capture_image",
            "Returns a native multimodal image block.",
            AstraMcpToolDefinition.CreateEmptyObjectSchema(),
            _ => AstraMcpToolResult.Image(
                Convert.ToBase64String(new byte[] { 137, 80, 78, 71, 13, 10, 26, 10 }),
                "image/png",
                new JsonObject { ["ok"] = true, ["width"] = 1, ["height"] = 1 }),
            category: "editor",
            tags: new[] { "screenshot", "image" }
        ));

        server.RegisterTool(new AstraMcpToolDefinition(
            "demo_echo_nonascii_name_ü",
            "Tests RFC base64 Mcp-Name header decoding.",
            AstraMcpToolDefinition.CreateEmptyObjectSchema(),
            _ => new JsonObject { ["ok"] = true, ["unicode"] = true },
            category: "core"
        ));

        server.RegisterResource(new AstraMcpResourceDefinition(
            "arch://test/status",
            "Test Status",
            "Thread-safe test resource.",
            "application/json",
            () => "{\"status\":\"ok\"}",
            cacheTtlMs: 500,
            threadSafe: true
        ));
    }

    private static async Task TestAuthAndSecurityAsync(HttpClient http, string url, int port)
    {
        using (var r1 = await http.PostAsync(url, new StringContent("{}", Encoding.UTF8, "application/json")))
            Assert((int)r1.StatusCode == 401, $"Expected 401 without token, got {r1.StatusCode}");

        using (var reqWrong = BuildHttpRequest(url, BuildRpc("server/discover", 1), "wrong-token"))
        using (var rWrong = await http.SendAsync(reqWrong))
            Assert((int)rWrong.StatusCode == 401, $"Expected 401 on wrong token, got {rWrong.StatusCode}");

        using (var reqBearer = BuildHttpRequest(url, BuildRpc("server/discover", 2), useBearer: true))
        using (var rBearer = await http.SendAsync(reqBearer))
            Assert((int)rBearer.StatusCode == 200, $"Expected 200 with Bearer token, got {rBearer.StatusCode}");

        using (var reqOrigin = BuildHttpRequest(url, BuildRpc("server/discover", 3)))
        {
            reqOrigin.Headers.Add("Origin", "https://evil.example.com");
            using var rOrigin = await http.SendAsync(reqOrigin);
            Assert((int)rOrigin.StatusCode == 403, $"Expected 403 on bad Origin, got {rOrigin.StatusCode}");
        }

        using (var reqOkOrigin = BuildHttpRequest(url, BuildRpc("server/discover", 4)))
        {
            reqOkOrigin.Headers.Add("Origin", $"http://127.0.0.1:{port}");
            using var rOkOrigin = await http.SendAsync(reqOkOrigin);
            Assert((int)rOkOrigin.StatusCode == 200, $"Expected 200 on loopback Origin, got {rOkOrigin.StatusCode}");
        }

        using (var reqGet = new HttpRequestMessage(HttpMethod.Get, url))
        {
            reqGet.Headers.Add("X-Arch-Mcp-Token", Token);
            using var rGet = await http.SendAsync(reqGet);
            Assert((int)rGet.StatusCode == 405, $"Expected 405 on GET, got {rGet.StatusCode}");
        }
    }

    private static async Task TestStrictProtocolAsync(HttpClient http, string url)
    {
        var (statusInit, bodyInit) = await SendRpcAsync(http, url, BuildRpc("initialize", 10, new JsonObject { ["protocolVersion"] = "2025-11-25" }));
        Assert(statusInit == 404 && bodyInit["error"]?["code"]?.GetValue<int>() == -32601, "initialize rejected");

        var (statusPing, bodyPing) = await SendRpcAsync(http, url, BuildRpc("ping", 11));
        Assert(statusPing == 404 && bodyPing["error"]?["code"]?.GetValue<int>() == -32601, "ping rejected");

        var oldVerRpc = BuildRpc("tools/list", 12, protocolVersion: "2025-11-25");
        var (statusOld, bodyOld) = await SendRpcAsync(http, url, oldVerRpc, headerVersion: "2025-11-25");
        Assert(statusOld == 400 && bodyOld["error"]?["code"]?.GetValue<int>() == -32022, "2025-11-25 rejected");

        using (var reqNoMethod = BuildHttpRequest(url, BuildRpc("tools/list", 13), overrideMethodHeader: ""))
        using (var resp = await http.SendAsync(reqNoMethod))
        {
            JsonNode j = JsonNode.Parse(await resp.Content.ReadAsStringAsync());
            Assert((int)resp.StatusCode == 400 && j?["error"]?["code"]?.GetValue<int>() == -32020, "Missing Mcp-Method rejected");
        }

        var unicodeCall = BuildToolCallRpc("demo_echo_nonascii_name_ü", new JsonObject(), 14);
        var (statusUni, bodyUni) = await SendRpcAsync(http, url, unicodeCall);
        Assert(statusUni == 200 && bodyUni["result"]?["structuredContent"]?["unicode"]?.GetValue<bool>() == true, "Base64 Mcp-Name succeeds");
    }

    private static async Task TestDiscoverAsync(HttpClient http, string url)
    {
        var (status, body) = await SendRpcAsync(http, url, BuildRpc("server/discover", 20));
        Assert(status == 200, "discover 200");
        var res = body["result"] as JsonObject;
        Assert(res?["resultType"]?.ToString() == "complete", "discover resultType == complete");
        Assert(res?["ttlMs"]?.GetValue<int>() == 30000, "discover ttlMs == 30000");
        Assert(res?["cacheScope"]?.ToString() == "private", "discover cacheScope == private");
        var versions = res?["supportedVersions"] as JsonArray;
        Assert(versions != null && versions.Count == 1 && versions[0]?.ToString() == "2026-07-28", "only 2026-07-28 supported");
        var ext = res?["capabilities"]?["extensions"] as JsonObject;
        Assert(ext?[AstraMcpProtocol.TasksExtensionId] != null, "tasks extension advertised");
        Assert(ext?[AstraMcpProtocol.CodeModeExtensionId] != null, "code-mode extension advertised");
        Assert(ext?[AstraMcpProtocol.NativeAbiExtensionId] != null, "native-abi extension advertised");
    }

    private static async Task TestOffMainThreadAsync(HttpClient http, string url)
    {
        var (s1, _) = await SendRpcAsync(http, url, BuildRpc("server/discover", 30));
        var (s2, r2) = await SendRpcAsync(http, url, BuildRpc("tools/list", 31));
        var (s3, _) = await SendRpcAsync(http, url, BuildRpc("resources/list", 32));
        var (s4, _) = await SendRpcAsync(http, url, BuildRpc("prompts/list", 33));
        var (s5, r5) = await SendRpcAsync(http, url, BuildToolCallRpc("arch_search", new JsonObject { ["query"] = "entities" }, 34));
        var (s6, _) = await SendRpcAsync(http, url, BuildToolCallRpc("arch_task_status", new JsonObject { ["action"] = "list" }, 35));

        Assert(s1 == 200 && s2 == 200 && s3 == 200 && s4 == 200 && s5 == 200 && s6 == 200, "Off-main-thread fast path works");
        Assert(r2["result"]?["tools"] is JsonArray tools && tools.Count == 4, "Code mode exposes 4 meta tools");
        Assert(r5["result"]?["structuredContent"]?["operations"]?[0]?["name"]?.ToString() == "demo_list_entities", "arch_search scored match");
    }

    private static async Task TestMainThreadExecutionAsync(HttpClient http, string url)
    {
        var (status, body) = await SendRpcAsync(http, url, BuildToolCallRpc("demo_list_entities", new JsonObject(), 36));
        Assert(status == 200 && body["result"]?["structuredContent"]?["entities"] is JsonArray arr && arr.Count == 3, "Main thread execution succeeds");
    }

    private static async Task TestCodeModeAndPromptsAsync(HttpClient http, string url, string snippetFilePath)
    {
        var (poseSearchStatus, poseSearch) = await SendRpcAsync(http, url, BuildToolCallRpc("arch_search",
            new JsonObject { ["query"] = "pose warping", ["category"] = "animation" }, 39));
        Assert(poseSearchStatus == 200
            && poseSearch["result"]?["structuredContent"]?["operations"]?[0]?["name"]?.ToString() == "animation_get_pose_warping",
            "Pose warping is discoverable in Code Mode");

        var pipelineSteps = new JsonArray
        {
            new JsonObject { ["op"] = "demo_list_entities", ["saveAs"] = "raw" },
            new JsonObject { ["kind"] = "filter", ["fromVar"] = "raw", ["arrayPath"] = "entities", ["field"] = "team", ["cmp"] = "==", ["value"] = "red", ["saveAs"] = "reds" },
            new JsonObject { ["kind"] = "project", ["fromVar"] = "reds", ["arrayPath"] = "items", ["fields"] = new JsonArray("id", "heroName:name", "stamina"), ["saveAs"] = "proj" },
            new JsonObject { ["kind"] = "aggregate", ["fromVar"] = "proj", ["arrayPath"] = "items", ["field"] = "stamina", ["op"] = "sum", ["saveAs"] = "redStamina" },
            new JsonObject
            {
                ["kind"] = "branch",
                ["if"] = new JsonObject { ["fromVar"] = "redStamina", ["path"] = "value", ["cmp"] = ">", ["value"] = 30 },
                ["then"] = new JsonArray
                {
                    new JsonObject { ["op"] = "demo_mutate_entity", ["args"] = new JsonObject { ["label"] = "team_${vars.redStamina.value}" }, ["saveAs"] = "mutated" }
                },
            },
        };

        var (sGate, bodyGate) = await SendRpcAsync(http, url, BuildToolCallRpc("arch_execute", new JsonObject { ["steps"] = pipelineSteps.DeepClone() }, 40));
        Assert(sGate == 200 && bodyGate["result"]?["resultType"]?.ToString() == "input_required", "Mutating pipeline returns input_required");

        var (sExec, bodyExec) = await SendRpcAsync(http, url, BuildToolCallRpc("arch_execute", new JsonObject
        {
            ["steps"] = pipelineSteps.DeepClone(),
            ["returnVars"] = new JsonArray("redStamina", "mutated"),
            ["approved"] = true,
        }, 41));
        Assert(sExec == 200 && bodyExec["result"]?["resultType"]?.ToString() == "complete", "Approved pipeline completes");
        var varsObj = bodyExec["result"]?["structuredContent"]?["vars"] as JsonObject;
        Assert(varsObj?["redStamina"]?["value"]?.GetValue<double>() == 35.0, "Red stamina sum == 35");
        Assert(varsObj?["mutated"]?["appliedLabel"]?.ToString() == "team_35", "Interpolation resolved");

        var (sSave, _) = await SendRpcAsync(http, url, BuildToolCallRpc("arch_save_snippet", new JsonObject
        {
            ["name"] = "qa_red_team_check",
            ["description"] = "Checks red team stamina.",
            ["steps"] = new JsonArray { new JsonObject { ["op"] = "demo_list_entities" } },
            ["tags"] = new JsonArray("qa", "red"),
        }, 42));
        Assert(sSave == 200 && File.Exists(snippetFilePath), "Snippet persisted to disk");

        var freshReg = new AstraMcpToolRegistry();
        freshReg.ConfigureSnippetPersistence(snippetFilePath);
        Assert(freshReg.TryGetSnippet("qa_red_team_check", out _), "Snippet reloaded from disk");

        var (sPlist, bodyPlist) = await SendRpcAsync(http, url, BuildRpc("prompts/list", 43));
        Assert(sPlist == 200 && bodyPlist["result"]?["prompts"] is JsonArray pArr && pArr.Any(p => p?["name"]?.ToString() == "qa_red_team_check"), "prompts/list exposes saved snippet");

        var (sPget, bodyPget) = await SendRpcAsync(http, url, BuildRpc("prompts/get", 44, new JsonObject { ["name"] = "qa_red_team_check" }));
        Assert(sPget == 200 && bodyPget["result"]?["messages"] is JsonArray msgs && msgs.Count == 1, "prompts/get works");
    }

    private static async Task TestTasksExtensionAsync(HttpClient http, string url)
    {
        var (sStart, bodyStart) = await SendRpcAsync(http, url, BuildToolCallRpc("demo_start_interactive_task", new JsonObject(), 50));
        Assert(sStart == 200 && bodyStart["result"]?["resultType"]?.ToString() == "task", "Async tool returns task");
        string taskId = bodyStart["result"]?["task"]?["taskId"]?.ToString();

        JsonObject pollObj = null;
        for (int i = 0; i < 40; i++)
        {
            var (_, pollBody) = await SendRpcAsync(http, url, BuildRpc("tasks/get", 51, new JsonObject { ["taskId"] = taskId }));
            pollObj = pollBody["result"] as JsonObject;
            if (pollObj?["status"]?.ToString() == "input_required") break;
            await Task.Delay(25);
        }
        Assert(pollObj?["status"]?.ToString() == "input_required", "Task reached input_required");

        var (sUpd, bodyUpd) = await SendRpcAsync(http, url, BuildRpc("tasks/update", 52, new JsonObject
        {
            ["taskId"] = taskId,
            ["input"] = new JsonObject { ["label"] = "confirmed_42" },
        }));
        Assert(sUpd == 200 && bodyUpd["result"]?["status"]?.ToString() == "working", "tasks/update resumed task");

        for (int i = 0; i < 40; i++)
        {
            var (_, pollBody) = await SendRpcAsync(http, url, BuildRpc("tasks/get", 53, new JsonObject { ["taskId"] = taskId }));
            pollObj = pollBody["result"] as JsonObject;
            if (pollObj?["status"]?.ToString() == "completed") break;
            await Task.Delay(25);
        }
        Assert(pollObj?["status"]?.ToString() == "completed" && pollObj?["result"]?["confirmedLabel"]?.ToString() == "confirmed_42", "Interactive task completed with inline result");

        var (_, infBody) = await SendRpcAsync(http, url, BuildToolCallRpc("demo_start_infinite_task", new JsonObject(), 54));
        string infId = infBody["result"]?["task"]?["taskId"]?.ToString();
        var (sCancel, bodyCancel) = await SendRpcAsync(http, url, BuildRpc("tasks/cancel", 55, new JsonObject { ["taskId"] = infId }));
        Assert(sCancel == 200 && bodyCancel["result"]?["cancelled"]?.GetValue<bool>() == true, "tasks/cancel works");

        var (sWait, bodyWait) = await SendRpcAsync(http, url, BuildToolCallRpc("arch_execute", new JsonObject
        {
            ["steps"] = new JsonArray
            {
                new JsonObject { ["op"] = "demo_list_entities", ["saveAs"] = "before" },
                new JsonObject { ["kind"] = "wait_frames", ["frames"] = 2 },
                new JsonObject { ["op"] = "demo_list_entities", ["saveAs"] = "after" },
            },
            ["returnVars"] = new JsonArray("after"),
        }, 56));
        Assert(sWait == 200 && bodyWait["result"]?["resultType"]?.ToString() == "task", "wait_frames promoted to task");
        string pipeTaskId = bodyWait["result"]?["task"]?["taskId"]?.ToString();
        JsonObject pipeStatus = null;
        for (int i = 0; i < 40; i++)
        {
            var (_, pBody) = await SendRpcAsync(http, url, BuildRpc("tasks/get", 57, new JsonObject { ["taskId"] = pipeTaskId }));
            pipeStatus = pBody["result"] as JsonObject;
            if (pipeStatus?["status"]?.ToString() == "completed") break;
            await Task.Delay(25);
        }
        Assert(pipeStatus?["status"]?.ToString() == "completed", "wait_frames task completed");
    }

    private static async Task TestImageContentAsync(HttpClient http, string url)
    {
        var (status, body) = await SendRpcAsync(http, url, BuildToolCallRpc("demo_capture_image", new JsonObject(), 60));
        Assert(status == 200, "image tool 200");
        var content = body["result"]?["content"] as JsonArray;
        Assert(content != null && content.Count == 2 && content[0]?["type"]?.ToString() == "image" && content[0]?["mimeType"]?.ToString() == "image/png", "Multimodal image content returned");
    }

    private static async Task TestSubscriptionsSseAsync(HttpClient http, string url, AstraMcpServer server)
    {
        using var sseCts = new CancellationTokenSource(TimeSpan.FromSeconds(5));
        using var req = BuildHttpRequest(url, BuildRpc("subscriptions/listen", 70, new JsonObject
        {
            ["events"] = new JsonArray("tools/list_changed", "tasks/status"),
        }));

        using var resp = await http.SendAsync(req, HttpCompletionOption.ResponseHeadersRead, sseCts.Token);
        Assert((int)resp.StatusCode == 200 && resp.Content.Headers.ContentType?.MediaType == "text/event-stream", "SSE headers valid");

        await using Stream stream = await resp.Content.ReadAsStreamAsync(sseCts.Token);
        using var reader = new StreamReader(stream, Encoding.UTF8);

        string firstLine = await reader.ReadLineAsync(sseCts.Token);
        Assert(firstLine != null && firstLine.StartsWith(": connected", StringComparison.Ordinal), "SSE connected comment received");

        server.RegisterTool(new AstraMcpToolDefinition(
            "demo_sse_dynamic_tool",
            "Dynamically registered tool.",
            AstraMcpToolDefinition.CreateEmptyObjectSchema(),
            _ => new JsonObject { ["ok"] = true }));

        var t = server.StartTask("sse_task", new InfiniteJob());
        server.Tasks.CancelTask(t.TaskId);

        var receivedMethods = new List<string>();
        while (receivedMethods.Count < 2 && !sseCts.IsCancellationRequested)
        {
            string line = await reader.ReadLineAsync(sseCts.Token);
            if (line == null) break;
            if (line.StartsWith("data: ", StringComparison.Ordinal))
            {
                JsonNode ev = JsonNode.Parse(line.Substring(6));
                string m = ev?["method"]?.ToString();
                if (!string.IsNullOrEmpty(m))
                    receivedMethods.Add(m);
            }
        }

        Assert(receivedMethods.Contains("notifications/tools/list_changed"), "SSE delivered tools/list_changed");
        Assert(receivedMethods.Contains("notifications/tasks/status"), "SSE delivered tasks/status");
    }

    private static async Task TestConcurrencyAsync(HttpClient http, string url)
    {
        var jobs = new List<Task<(int Status, JsonNode Body)>>(20);
        for (int i = 0; i < 20; i++)
        {
            int id = 100 + i;
            JsonObject rpc = (i % 4) switch
            {
                0 => BuildRpc("server/discover", id),
                1 => BuildToolCallRpc("arch_search", new JsonObject { ["query"] = "demo" }, id),
                2 => BuildToolCallRpc("demo_list_entities", new JsonObject(), id),
                _ => BuildRpc("prompts/list", id),
            };
            jobs.Add(SendRpcAsync(http, url, rpc));
        }

        var results = await Task.WhenAll(jobs);
        Assert(results.All(r => r.Status == 200 && r.Body["result"] != null), "All 20 concurrent requests succeeded");
    }

    private static unsafe void VerifyAbiStructs()
    {
        Assert(sizeof(AstraMcpTelemetrySnapshot) == 120, $"sizeof(AstraMcpTelemetrySnapshot)={sizeof(AstraMcpTelemetrySnapshot)} != 120");
        Assert((int)Marshal.OffsetOf<AstraMcpTelemetrySnapshot>(nameof(AstraMcpTelemetrySnapshot.Fps)) == 8, "Fps offset 8");
        Assert((int)Marshal.OffsetOf<AstraMcpTelemetrySnapshot>(nameof(AstraMcpTelemetrySnapshot.BufferMemBytes)) == 112, "BufferMemBytes offset 112");
        Assert(sizeof(AstraMcpClassHistogramEntry) == 72, $"sizeof(AstraMcpClassHistogramEntry)={sizeof(AstraMcpClassHistogramEntry)} != 72");
        Assert(sizeof(AstraMcpViewportCaptureInfo) == 24, $"sizeof(AstraMcpViewportCaptureInfo)={sizeof(AstraMcpViewportCaptureInfo)} != 24");
    }

    private static async Task TestUnityStyleStrongApiAsync(HttpClient http)
    {
        AstraMcpRuntime.Shutdown();
        var srv = AstraMcp.Start(new AstraMcpConfig
        {
            Port = 0,
            AuthToken = Token,
            EnableCodeMode = false, // expose tools directly on tools/list to verify auto-generated schemas
        });
        Assert(AstraMcp.IsRunning, "AstraMcp.IsRunning");

        int regCount = AstraMcp.RegisterToolsFrom(new SampleGameController());
        int staticCount = AstraMcp.RegisterStaticTools(typeof(SampleStaticTools));
        Assert(regCount == 2 && staticCount == 1, $"Expected 2 instance + 1 static registrations, got {regCount}+{staticCount}");

        AstraMcp.RegisterTool<SpawnRequest, SpawnResponse>(
            "unity_spawn_npc",
            "Spawns an NPC from a strongly typed DTO.",
            req => new SpawnResponse(true, req.Archetype, req.Count, req.Origin.X),
            category: "spawning",
            requiresApproval: true);

        using var cts = new CancellationTokenSource();
        var pump = Task.Run(async () =>
        {
            while (!cts.IsCancellationRequested)
            {
                AstraMcp.Tick(0.016f);
                await Task.Delay(10, cts.Token).ConfigureAwait(false);
            }
        });

        try
        {
            string url = AstraMcp.EndpointUrl;

            // 1. Attribute tool with primitive + enum + defaults
            var (s1, b1) = await SendRpcAsync(http, url, BuildToolCallRpc("unity_damage_target", new JsonObject
            {
                ["target"] = "Sentry_01",
                ["amount"] = 42.5,
                ["faction"] = "Drone",
            }, 200));
            Assert(s1 == 200 && b1["result"]?["structuredContent"]?["faction"]?.ToString() == "Drone", "Attribute tool executed with typed enum + args");

            // 2. Static thread-safe tool
            var (s2, b2) = await SendRpcAsync(http, url, BuildToolCallRpc("unity_static_ping_state", new JsonObject(), 201));
            Assert(s2 == 200 && b2["result"]?["structuredContent"]?["value"]?.GetValue<int>() == 777, "Static attribute tool returned 777");

            // 3. Attribute resource
            var (s3, b3) = await SendRpcAsync(http, url, BuildRpc("resources/read", 202, new JsonObject { ["uri"] = "astra://game/wave" }));
            Assert(s3 == 200 && (b3["result"]?["contents"]?[0]?["text"]?.ToString() ?? "").Contains("\"wave\":4", StringComparison.Ordinal), "Attribute resource read");

            // 4. Generic DTO tool MRTR -> approved execution with Vector3 binding
            var (sGate, bGate) = await SendRpcAsync(http, url, BuildToolCallRpc("unity_spawn_npc", new JsonObject
            {
                ["archetype"] = "heavy_mech",
                ["count"] = 3,
                ["origin"] = new JsonObject { ["x"] = 12.5, ["y"] = 0, ["z"] = -4 },
            }, 203));
            Assert(sGate == 200 && bGate["result"]?["resultType"]?.ToString() == "input_required", "Generic DTO tool gated by MRTR");

            var (sSpawn, bSpawn) = await SendRpcAsync(http, url, BuildToolCallRpc("unity_spawn_npc", new JsonObject
            {
                ["_approved"] = true,
                ["archetype"] = "heavy_mech",
                ["count"] = 3,
                ["origin"] = new JsonObject { ["x"] = 12.5, ["y"] = 0, ["z"] = -4 },
            }, 204));
            var sc = bSpawn["result"]?["structuredContent"] as JsonObject;
            Assert(sSpawn == 200 && sc?["archetype"]?.ToString() == "heavy_mech" && sc?["count"]?.GetValue<int>() == 3 && Math.Abs((sc?["originX"]?.GetValue<float>() ?? 0f) - 12.5f) < 0.01f,
                "Generic DTO tool bound Vector3 + serialized SpawnResponse");

            // 5. AstraMcp.PublishEvent over SSE
            using var sseCts = new CancellationTokenSource(TimeSpan.FromSeconds(5));
            using var sseReq = BuildHttpRequest(url, BuildRpc("subscriptions/listen", 205, new JsonObject
            {
                ["events"] = new JsonArray("notifications/game/custom"),
            }));
            using var sseResp = await http.SendAsync(sseReq, HttpCompletionOption.ResponseHeadersRead, sseCts.Token);
            await using Stream sseStream = await sseResp.Content.ReadAsStreamAsync(sseCts.Token);
            using var reader = new StreamReader(sseStream, Encoding.UTF8);
            await reader.ReadLineAsync(sseCts.Token); // : connected

            AstraMcp.PublishEvent("notifications/game/custom", new { hp = 100 });

            string eventMethod = null;
            while (!sseCts.IsCancellationRequested)
            {
                string line = await reader.ReadLineAsync(sseCts.Token);
                if (line == null) break;
                if (line.StartsWith("data: ", StringComparison.Ordinal))
                {
                    eventMethod = JsonNode.Parse(line.Substring(6))?["method"]?.ToString();
                    break;
                }
            }
            Assert(eventMethod == "notifications/game/custom", "AstraMcp.PublishEvent delivered via SSE");
        }
        finally
        {
            cts.Cancel();
            try { await pump; } catch { }
            AstraMcp.Stop();
            Assert(!AstraMcp.IsRunning, "AstraMcp.Stop shuts down cleanly");
        }
    }

    private static JsonObject BuildToolCallRpc(string toolName, JsonObject args, int id) =>
        BuildRpc("tools/call", id, new JsonObject
        {
            ["name"] = toolName,
            ["arguments"] = args ?? new JsonObject(),
        });

    private static JsonObject BuildRpc(string method, int id, JsonObject parameters = null, string protocolVersion = AstraMcpProtocol.CurrentVersion)
    {
        parameters ??= new JsonObject();
        parameters["_meta"] = new JsonObject
        {
            [AstraMcpProtocol.ProtocolVersionMetaKey] = protocolVersion,
            [AstraMcpProtocol.ClientInfoMetaKey] = new JsonObject { ["name"] = "AstraMcpTests", ["version"] = "2.0.0" },
            [AstraMcpProtocol.ClientCapabilitiesMetaKey] = new JsonObject(),
        };
        return new JsonObject
        {
            ["jsonrpc"] = "2.0",
            ["id"] = id,
            ["method"] = method,
            ["params"] = parameters,
        };
    }

    private static HttpRequestMessage BuildHttpRequest(
        string url,
        JsonObject rpc,
        string tokenOverride = null,
        bool useBearer = false,
        string headerVersion = AstraMcpProtocol.CurrentVersion,
        string overrideMethodHeader = null)
    {
        var req = new HttpRequestMessage(HttpMethod.Post, url);
        string tok = tokenOverride ?? Token;
        if (useBearer)
            req.Headers.Add("Authorization", "Bearer " + tok);
        else
            req.Headers.Add("X-Arch-Mcp-Token", tok);

        string method = overrideMethodHeader ?? (rpc["method"]?.ToString() ?? "");
        req.Headers.Add("MCP-Protocol-Version", headerVersion);
        if (!string.IsNullOrEmpty(method))
            req.Headers.Add("Mcp-Method", method);

        string rpcMethod = rpc["method"]?.ToString() ?? "";
        if (rpcMethod == "tools/call" || rpcMethod == "prompts/get")
            req.Headers.Add("Mcp-Name", AstraMcpProtocol.EncodeHeaderName(rpc["params"]?["name"]?.ToString() ?? ""));
        else if (rpcMethod == "resources/read")
            req.Headers.Add("Mcp-Name", AstraMcpProtocol.EncodeHeaderName(rpc["params"]?["uri"]?.ToString() ?? ""));

        req.Content = new StringContent(rpc.ToJsonString(), Encoding.UTF8, "application/json");
        return req;
    }

    private static async Task<(int Status, JsonNode Body)> SendRpcAsync(
        HttpClient http,
        string url,
        JsonObject rpc,
        string headerVersion = AstraMcpProtocol.CurrentVersion)
    {
        using var req = BuildHttpRequest(url, rpc, headerVersion: headerVersion);
        using var resp = await http.SendAsync(req);
        string txt = await resp.Content.ReadAsStringAsync();
        return ((int)resp.StatusCode, string.IsNullOrWhiteSpace(txt) ? null : JsonNode.Parse(txt));
    }

    private static void Assert(bool cond, string message)
    {
        if (!cond) throw new InvalidOperationException("Assertion failed: " + message);
    }
}
