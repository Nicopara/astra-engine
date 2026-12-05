using System;
using System.Text.Json.Nodes;
using Astra.Fire;
using Astra.Mcp;

static void Assert(bool cond, string msg)
{
    if (!cond) throw new Exception("ASSERT FAILED: " + msg);
}

var reg = new AstraMcpToolRegistry();
AstraFireMcp.Register(reg);
Assert(reg.ToolCount >= 3, $"Expected >= 3 fire MCP tools, got {reg.ToolCount}");

uint id = AstraFire.RegisterCell("test_bush", 1f, 0f, 0f, 1.5f, 100f, false);
Assert(id > 0, "RegisterCell failed");

Assert(reg.TryGetOperation("fire_ignite", out var ign), "Missing fire_ignite");
var res = ign.RichHandler(new JsonObject { ["x"] = 1f, ["y"] = 0f, ["z"] = 0f, ["radius"] = 2f });
Assert(res.Kind == AstraMcpResultKind.Complete && res.Payload["ignited"]!.GetValue<int>() >= 1, "fire_ignite failed");

Assert(reg.TryGetOperation("fire_get_telemetry", out var tel), "Missing fire_get_telemetry");
var tres = tel.RichHandler(new JsonObject());
Assert(tres.Payload["burning_cells"]!.GetValue<int>() >= 1, "Expected burning_cells >= 1");

Console.WriteLine($"AstraFireTests PASSED (tools={reg.ToolCount}, resources={reg.ResourceCount})");
