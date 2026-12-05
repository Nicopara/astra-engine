# Astra MCP (`Astra.Mcp` — MCP 2.0 `2026-07-28`)

Unified engine-level **Model Context Protocol 2.0 (`2026-07-28`)** SDK, Code Mode 2.0 runtime, and native C++ engine introspection ABI for Astra Engine.

## Layout

- `astra_mcp_abi.h` / `astra_mcp_abi.cpp`: C++ engine module compiled into debug/editor builds (`env.debug_features`), exporting `astra_mcp_*` symbols for single-call ObjectDB/RenderingServer telemetry, class histograms, fast viewport PNG/WebP encoding, and subtree traversal.
- `managed/Astra.Mcp.csproj`: .NET 10 managed engine library (`Astra.Mcp`) referenced by game projects via `<ProjectReference>`.
- `tests/AstraMcpTests.csproj`: Standalone MCP 2.0 compliance, SSE, concurrency, ABI struct layout, and Unity-style API test suite.

## Unity-Style C# API (`using Astra.Mcp;`)

```csharp
AstraMcp.Start(new AstraMcpConfig { Port = 8765, AuthToken = token });

// Attribute-driven registration (auto-generates JSON Schemas from C# parameters)
AstraMcp.RegisterToolsFrom(this);
AstraMcp.RegisterStaticTools(typeof(MyCheatTools));

// Generic typed tool registration
AstraMcp.RegisterTool<SpawnArgs, SpawnResult>(
    "spawn_npc", "Spawns an NPC at world coordinates.",
    args => new SpawnResult(true, args.Count),
    requiresApproval: true);

// Native telemetry & viewport capture (automatic managed fallback if scons not rebuilt yet)
AstraTelemetry snap = AstraMcp.Telemetry;
AstraImageCapture shot = AstraMcp.CaptureViewport(GetViewport(), AstraImageFormat.WebP);

// Broadcast real-time events to subscriptions/listen SSE clients
AstraMcp.PublishEvent("notifications/game/wave_started", new { wave = 3 });
```

## Pose warping in Code Mode

Register the read-only scene inspector with
`AstraPoseWarpingMcp.Register(registry, () => GetTree().CurrentScene)`.
For an editor host, pass a callback that returns the edited scene root.
The operation reports modifier settings and the current lock state for each leg.
Use `arch_search` with `pose warping` to discover the operation, then pass
arguments like these to `arch_execute`.

```json
{
  "steps": [
    { "op": "animation_get_pose_warping", "saveAs": "pose" }
  ],
  "returnVars": ["pose"]
}
```

Pass `{"nodePath":"Armature/Mesh/Skeleton3D/AstraPoseWarping"}` as a step's
`args` to inspect a particular scene-relative path.

The optional [Cloudflare Code Mode bridge](../../devtools/cloudflare-codemode/README.md)
runs JavaScript in a local Dynamic Worker and calls the same MCP operation.
