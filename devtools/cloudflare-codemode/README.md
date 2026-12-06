# Astra Cloudflare Code Mode

Run JavaScript for live pose-warping diagnostics using Cloudflare's
[`DynamicWorkerExecutor`](https://developers.cloudflare.com/agents/tools/codemode/api-reference/#dynamicworkerexecutor).
The local Worker calls Astra over stateless MCP `2026-07-28`. The sandbox
has network access disabled and exposes `astra.getPoseWarping(nodePath?)`.
The optional argument is a scene-relative Godot node path.

1. Start a game or editor with an authenticated Astra MCP host and the
   [PoseWarping provider registered](../../modules/astra_mcp/README.md#pose-warping-in-code-mode).
2. In this directory, create an ignored `.dev.vars` file with the same MCP
   bearer token. Use port `8766` for the game project's editor host.

   ```dotenv
   ASTRA_MCP_TOKEN=<development MCP bearer token>
   ASTRA_MCP_URL=http://127.0.0.1:8765/mcp
   ```

3. Install the pinned dependencies and start the local Worker.

   ```sh
   npm ci
   npm run dev
   ```

4. Send a JavaScript snippet to the bridge. This PowerShell example uses the
   token already supplied to the game in `ARCH_GODOT_RUNTIME_MCP_TOKEN`.

   ```powershell
   $body = @{ code = 'const pose = await astra.getPoseWarping(); return pose.modifiers.flatMap(m => m.legs.filter(leg => leg.footLocked));' } | ConvertTo-Json
   Invoke-RestMethod http://127.0.0.1:8787/execute -Method Post `
     -Headers @{ Authorization = "Bearer $env:ARCH_GODOT_RUNTIME_MCP_TOKEN" } `
     -ContentType application/json -Body $body
   ```

`POST /execute` returns the snippet result and any captured logs. MCP clients
continue to use the Astra host's `/mcp` endpoint for discovery and
`arch_execute`. The bridge binds to loopback and uses a loopback MCP endpoint.
