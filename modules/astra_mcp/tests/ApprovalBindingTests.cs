using System;
using System.Net.Http;
using System.Text.Json.Nodes;
using System.Threading.Tasks;

namespace Astra.Mcp.Tests;

// Added for audit finding D2-F3. Purely additive: no existing assertion is touched.
// A caller must not be able to grant itself approval inside the very first request.
// The server must emit input_required first, so a compliant client gets its chance
// to ask a human before the mutating tool runs.
internal static partial class Program
{
    private static async Task TestPreemptiveApprovalRefusedAsync(HttpClient http, string url)
    {
        // demo_mutate_entity is registered on this server with requiresApproval: true.
        // The unique label keeps this call from matching any pending gate left by a
        // previous suite, so it must be treated as a first request.
        string probe = "d2f3-" + Guid.NewGuid().ToString("N");
        var preemptive = new JsonObject
        {
            ["_approved"] = true,
            ["label"] = probe,
        };

        var (status, body) = await SendRpcAsync(http, url, BuildToolCallRpc("demo_mutate_entity", preemptive, 901));
        Assert(status == 200, "Pre-emptive approval call returned HTTP " + status);
        Assert(body?["error"] == null, "RPC error instead of a tool result: " + body?["error"]?.ToJsonString());

        string resultType = body?["result"]?["resultType"]?.ToString() ?? "<missing>";
        Assert(resultType == "input_required",
            "A first-request _approved=true must be refused with input_required, but the server answered (resultType="
            + resultType + ")");

        // The mutating handler returns {ok, appliedLabel}; its presence proves execution.
        bool executed = body?["result"]?["structuredContent"]?["appliedLabel"] != null;
        Assert(!executed, "Mutating tool executed on a self-asserted first-request approval");

        // The gate must still work for a caller that follows the two-step handshake:
        // this same call is recorded, so re-sending it with the approval now executes.
        var (status2, body2) = await SendRpcAsync(http, url, BuildToolCallRpc("demo_mutate_entity", new JsonObject
        {
            ["_approved"] = true,
            ["label"] = probe,
        }, 902));
        Assert(status2 == 200, "Follow-up approval call returned HTTP " + status2);
        string resultType2 = body2?["result"]?["resultType"]?.ToString() ?? "<missing>";
        Assert(resultType2 == "complete",
            "After the gate, the same call with approval must complete (resultType=" + resultType2 + ")");

        // Single-use: the consumed record must not authorise a third execution.
        var (status3, body3) = await SendRpcAsync(http, url, BuildToolCallRpc("demo_mutate_entity", new JsonObject
        {
            ["_approved"] = true,
            ["label"] = probe,
        }, 903));
        Assert(status3 == 200, "Repeat approval call returned HTTP " + status3);
        string resultType3 = body3?["result"]?["resultType"]?.ToString() ?? "<missing>";
        Assert(resultType3 == "input_required",
            "A consumed approval must not authorise a repeat execution (resultType=" + resultType3 + ")");
    }
}
