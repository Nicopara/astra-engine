using System;
using System.Text.Json.Nodes;
using Astra.Mcp;
using Astra.Particles;

static void Assert(bool cond, string msg)
{
    if (!cond) throw new Exception("ASSERT FAILED: " + msg);
}

static AstraMcpToolResult Call(AstraMcpToolRegistry reg, string name, JsonObject args)
{
    Assert(reg.TryGetOperation(name, out var op), $"Missing tool {name}");
    return op.RichHandler != null ? op.RichHandler(args) : AstraMcpToolResult.Complete(op.Handler(args));
}

var registry = new AstraMcpToolRegistry();
AstraParticlesMcp.Register(registry);

// 1. Verify MCP tool + resource registration and Code Mode catalog search
Assert(registry.ToolCount >= 6, $"Expected >= 6 particle MCP tools, got {registry.ToolCount}");
Assert(registry.ResourceCount >= 2, $"Expected >= 2 particle MCP resources, got {registry.ResourceCount}");
var search = registry.SearchCatalog("particles", "particles", includeSchemas: true, limit: 10);
Assert(search["matchedOperations"]!.GetValue<int>() >= 6, "Code Mode SearchCatalog should find particle tools");

// 2. Create emitter via MCP tool
var createRes = Call(registry, "particles_create_emitter", new JsonObject
{
    ["name"] = "explosion_core",
    ["max_particles"] = 4096,
    ["emission_rate"] = 250f,
});
Assert(createRes.Kind == AstraMcpResultKind.Complete, "particles_create_emitter failed");
int eid = createRes.Payload["emitter_id"]!.GetValue<int>();
Assert(eid > 0, "Expected valid emitter_id");

// 3. Burst via MCP tool
var burstRes = Call(registry, "particles_spawn_burst", new JsonObject
{
    ["emitter_id"] = eid,
    ["count"] = 128,
});
Assert(burstRes.Kind == AstraMcpResultKind.Complete, "particles_spawn_burst failed");

// 4. List emitters & telemetry
var listRes = Call(registry, "particles_list_emitters", new JsonObject());
Assert(listRes.Kind == AstraMcpResultKind.Complete && listRes.Payload["count"]!.GetValue<int>() >= 1, "particles_list_emitters failed");

var telemRes = Call(registry, "particles_profile_frame", new JsonObject());
Assert(telemRes.Kind == AstraMcpResultKind.Complete && telemRes.Payload["active_particles"]!.GetValue<int>() == 128, "Expected 128 active particles");

// 5. Audit flags + quality tier
var flagRes = Call(registry, "particles_set_audit_flags", new JsonObject
{
    ["emitter_id"] = eid,
    ["active"] = true,
    ["paused"] = false,
    ["muted"] = false,
    ["solo"] = true,
});
Assert(flagRes.Kind == AstraMcpResultKind.Complete, "particles_set_audit_flags failed");

var tierRes = Call(registry, "particles_set_quality_tier", new JsonObject { ["tier"] = 3 });
Assert(tierRes.Kind == AstraMcpResultKind.Complete && tierRes.Payload["quality_tier"]!.GetValue<int>() == 3, "particles_set_quality_tier failed");

Console.WriteLine($"AstraParticlesTests PASSED (tools={registry.ToolCount}, resources={registry.ResourceCount}, emitter_id={eid}, active_particles=128)");
