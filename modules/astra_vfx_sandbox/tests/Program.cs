using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Text.Json.Nodes;
using Astra.Mcp;
using Astra.VfxSandbox;

static void Assert(bool cond, string msg)
{
    if (!cond) throw new Exception("ASSERT FAILED: " + msg);
}

Assert(Marshal.SizeOf<VfxSandboxTelemetry>() == 64, $"Expected VfxSandboxTelemetry size 64, got {Marshal.SizeOf<VfxSandboxTelemetry>()}");
Assert(Marshal.SizeOf<VfxSandboxBakeConfig>() == 48, $"Expected VfxSandboxBakeConfig size 48, got {Marshal.SizeOf<VfxSandboxBakeConfig>()}");

var reg = new AstraMcpToolRegistry();
AstraVfxSandboxMcp.Register(reg);
Assert(reg.ToolCount >= 6, $"Expected >= 6 VFX sandbox MCP tools, got {reg.ToolCount}");
Assert(reg.ResourceCount >= 1, $"Expected >= 1 VFX sandbox MCP resource, got {reg.ResourceCount}");

Assert(reg.TryGetOperation("vfx_sandbox_get_telemetry", out var telOp), "Missing vfx_sandbox_get_telemetry");
var tres = telOp.RichHandler(new JsonObject());
Assert(tres.Kind == AstraMcpResultKind.Complete, "vfx_sandbox_get_telemetry failed");

Assert(reg.TryGetOperation("vfx_sandbox_reload_bundle", out var relOp), "Missing vfx_sandbox_reload_bundle");
var rres = relOp.RichHandler(new JsonObject { ["path"] = "res://arc_slash/effect.astravfx.json" });
Assert(rres.Kind == AstraMcpResultKind.Complete && rres.Payload["ok"]!.GetValue<bool>(), "vfx_sandbox_reload_bundle failed");

Assert(reg.TryGetOperation("vfx_sandbox_bake_flipbook", out var bakeOp), "Missing vfx_sandbox_bake_flipbook");
var bres = bakeOp.RichHandler(new JsonObject
{
    ["bundlePath"] = "res://arc_slash/effect.astravfx.json",
    ["outputPath"] = "user://arc_slash_flipbook.png",
    ["width"] = 128,
    ["height"] = 128,
    ["frameCount"] = 8,
});
Assert(bres.Kind == AstraMcpResultKind.Complete && bres.Payload["ok"]!.GetValue<bool>(), "vfx_sandbox_bake_flipbook failed");

string sdkExampleDir = Path.GetFullPath(Path.Combine(AppContext.BaseDirectory, "..", "..", "..", "..", "sdk", "examples", "arc_slash"));
if (!Directory.Exists(sdkExampleDir))
{
    sdkExampleDir = Path.GetFullPath("modules/astra_vfx_sandbox/sdk/examples/arc_slash");
}
Assert(reg.TryGetOperation("vfx_sandbox_run_cpp", out var cppOp), "Missing vfx_sandbox_run_cpp");
var cres = cppOp.RichHandler(new JsonObject
{
    ["sourceDir"] = sdkExampleDir,
    ["outputDir"] = Path.GetTempPath(),
});
Assert(cres.Kind == AstraMcpResultKind.Complete && cres.Payload["ok"]!.GetValue<bool>(), "vfx_sandbox_run_cpp failed");

Assert(reg.TryGetOperation("vfx_sandbox_list_bundles", out var listOp), "Missing vfx_sandbox_list_bundles");
var lres = listOp.RichHandler(new JsonObject { ["searchDir"] = sdkExampleDir });
Assert(lres.Kind == AstraMcpResultKind.Complete && lres.Payload["bundles"]!.AsArray().Count >= 1, "vfx_sandbox_list_bundles failed");

Console.WriteLine($"AstraVfxSandboxTests PASSED (tools={reg.ToolCount}, resources={reg.ResourceCount})");
