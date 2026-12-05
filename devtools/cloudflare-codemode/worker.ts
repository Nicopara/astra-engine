import { DynamicWorkerExecutor, runCode, truncateResult } from "@cloudflare/codemode";

const protocolVersion = "2026-07-28";
const poseWarpingTool = "animation_get_pose_warping";
const maxRequestBytes = 16 * 1024;
const encoder = new TextEncoder();

interface BridgeEnv extends Env {
  ASTRA_MCP_TOKEN?: string;
  ASTRA_MCP_URL?: string;
}

interface AstraReply {
  id?: string;
  error?: { message?: string };
  result?: { isError?: boolean; structuredContent?: { ok?: boolean; error?: string } };
}

function getAstraEndpoint(address = "http://127.0.0.1:8765/mcp"): URL {
  const endpoint = new URL(address);
  if (endpoint.protocol !== "http:" || endpoint.hostname !== "127.0.0.1"
      || endpoint.username || endpoint.password || endpoint.search || endpoint.hash) {
    throw new Error("ASTRA_MCP_URL must be an HTTP loopback MCP endpoint.");
  }
  return endpoint;
}

async function readCode(request: Request): Promise<string> {
  const reader = request.body?.getReader();
  if (!reader) throw new Error("Send a JSON body containing code.");

  const decoder = new TextDecoder("utf-8", { fatal: true, ignoreBOM: false });
  let bytes = 0;
  let body = "";
  try {
    for (let chunk = await reader.read(); !chunk.done; chunk = await reader.read()) {
      bytes += chunk.value.byteLength;
      if (bytes > maxRequestBytes) {
        await reader.cancel();
        throw new Error("Request body exceeds 16 KiB.");
      }
      body += decoder.decode(chunk.value, { stream: true });
    }
    const payload = JSON.parse(body + decoder.decode());
    if (typeof payload?.code !== "string" || !payload.code.trim()) {
      throw new Error("Send a nonempty code string.");
    }
    return payload.code;
  } finally {
    reader.releaseLock();
  }
}

async function getPoseWarping(endpoint: URL, token: string, nodePath: unknown): Promise<unknown> {
  if (nodePath !== undefined && (typeof nodePath !== "string" || !nodePath || nodePath.length > 1024)) {
    throw new Error("nodePath must be a nonempty string of at most 1024 characters.");
  }

  const id = crypto.randomUUID();
  let response: Response;
  try {
    response = await fetch(endpoint, {
      method: "POST",
      redirect: "error",
      signal: AbortSignal.timeout(3000),
      headers: {
        Authorization: `Bearer ${token}`,
        "Content-Type": "application/json",
        Accept: "application/json, text/event-stream",
        "MCP-Protocol-Version": protocolVersion,
        "Mcp-Method": "tools/call",
        "Mcp-Name": poseWarpingTool,
      },
      body: JSON.stringify({
        jsonrpc: "2.0",
        id,
        method: "tools/call",
        params: {
          name: poseWarpingTool,
          arguments: nodePath === undefined ? {} : { nodePath },
          _meta: {
            "io.modelcontextprotocol/protocolVersion": protocolVersion,
            "io.modelcontextprotocol/clientInfo": { name: "astra-cloudflare-codemode", version: "0.1.0" },
            "io.modelcontextprotocol/clientCapabilities": {},
          },
        },
      }),
    });
  } catch {
    throw new Error("Could not reach the local Astra MCP server.");
  }

  if (!response.ok) {
    await response.body?.cancel();
    throw new Error(`Astra MCP responded with HTTP ${response.status}.`);
  }
  const reply: AstraReply = await response.json();
  if (reply.id !== id) throw new Error("Astra MCP returned a mismatched request ID.");
  const snapshot = reply.result?.structuredContent;
  if (reply.error || reply.result?.isError || snapshot?.ok !== true) {
    throw new Error(reply.error?.message ?? snapshot?.error ?? "Astra MCP could not inspect PoseWarping.");
  }
  return snapshot;
}

export default {
  async fetch(request: Request, env: BridgeEnv): Promise<Response> {
    if (new URL(request.url).pathname !== "/execute") {
      return Response.json({ error: "Route not found." }, { status: 404 });
    }
    if (request.method !== "POST") {
      return Response.json({ error: "Use POST." }, { status: 405, headers: { Allow: "POST" } });
    }
    const token = env.ASTRA_MCP_TOKEN;
    if (!token) {
      return Response.json({ error: "Set ASTRA_MCP_TOKEN for the local bridge." }, { status: 503 });
    }
    const expected = encoder.encode(`Bearer ${token}`);
    const provided = encoder.encode(request.headers.get("Authorization") ?? "");
    if (provided.length !== expected.length || !crypto.subtle.timingSafeEqual(provided, expected)) {
      return Response.json({ error: "Unauthorized." }, { status: 401 });
    }

    let endpoint: URL;
    try {
      endpoint = getAstraEndpoint(env.ASTRA_MCP_URL);
    } catch {
      return Response.json({ error: "Set ASTRA_MCP_URL to an HTTP endpoint on 127.0.0.1." }, { status: 503 });
    }
    let code: string;
    try {
      code = await readCode(request);
    } catch (error) {
      return Response.json({ error: String(error) }, { status: 400 });
    }

    const executor = new DynamicWorkerExecutor({ loader: env.LOADER, timeout: 5000, globalOutbound: null });
    let remainingCalls = 8;
    try {
      const result = await runCode({
        code,
        executor,
        providers: [{
          name: "astra",
          fns: {
            getPoseWarping: async (nodePath?: unknown) => {
              if (remainingCalls-- <= 0) throw new Error("PoseWarping tool call limit reached.");
              return getPoseWarping(endpoint, token, nodePath);
            },
          },
        }],
      });
      return Response.json(truncateResult(result));
    } catch (error) {
      return Response.json(truncateResult({ error: String(error) }), { status: 422 });
    }
  },
};
