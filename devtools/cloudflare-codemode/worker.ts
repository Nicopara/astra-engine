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
  result?: {
    isError?: boolean;
    structuredContent?: Record<string, unknown>;
    content?: Array<{ type?: string; text?: string }>;
  };
}

function getAstraEndpoint(address = "http://127.0.0.1:8765/mcp"): URL {
  const endpoint = new URL(address);
  if (
    endpoint.protocol !== "http:" ||
    endpoint.hostname !== "127.0.0.1" ||
    endpoint.username ||
    endpoint.password ||
    endpoint.search ||
    endpoint.hash
  ) {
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

function assertEntityId(entityId: unknown): number {
  if (typeof entityId !== "number" || !Number.isInteger(entityId) || entityId < 0) {
    throw new Error("entityId must be a non-negative integer.");
  }
  return entityId;
}

function assertNonEmptyStr(val: unknown, name: string, maxLen = 256): string {
  if (typeof val !== "string" || !val.trim() || val.length > maxLen) {
    throw new Error(`${name} must be a nonempty string (<= ${maxLen} chars).`);
  }
  return val.trim();
}

async function callAstraTool(
  endpoint: URL,
  token: string,
  toolName: string,
  args: Record<string, unknown> = {},
): Promise<Record<string, unknown>> {
  const id = crypto.randomUUID();
  let response: Response;
  try {
    response = await fetch(endpoint, {
      method: "POST",
      redirect: "manual",
      signal: AbortSignal.timeout(3000),
      headers: {
        Authorization: `Bearer ${token}`,
        "X-Arch-Mcp-Token": token,
        "Content-Type": "application/json",
        Accept: "application/json, text/event-stream",
        "MCP-Protocol-Version": protocolVersion,
        "Mcp-Method": "tools/call",
        "Mcp-Name": toolName,
      },
      body: JSON.stringify({
        jsonrpc: "2.0",
        id,
        method: "tools/call",
        params: {
          name: toolName,
          arguments: args,
          _meta: {
            "io.modelcontextprotocol/protocolVersion": protocolVersion,
            "io.modelcontextprotocol/clientInfo": { name: "astra-cloudflare-codemode", version: "0.2.0" },
            "io.modelcontextprotocol/clientCapabilities": {},
          },
        },
      }),
    });
  } catch {
    throw new Error(`Could not reach the local Astra MCP server for ${toolName}.`);
  }

  if (!response.ok) {
    await response.body?.cancel();
    throw new Error(`Astra MCP responded with HTTP ${response.status} for ${toolName}.`);
  }

  const reply: AstraReply = await response.json();
  if (reply.id !== id) throw new Error("Astra MCP returned a mismatched request ID.");

  let snapshot = reply.result?.structuredContent;
  if (!snapshot) {
    const rawText = reply.result?.content?.[0]?.text;
    if (typeof rawText === "string" && rawText.trim().startsWith("{")) {
      try {
        snapshot = JSON.parse(rawText) as Record<string, unknown>;
      } catch {
        // Leave undefined to surface error below.
      }
    }
  }

  if (reply.error || reply.result?.isError || snapshot?.ok === false || snapshot?.err === true) {
    const msg =
      reply.error?.message ??
      (typeof snapshot?.message === "string" ? snapshot.message : undefined) ??
      (typeof snapshot?.error === "string" ? snapshot.error : undefined) ??
      `Astra MCP tool ${toolName} failed.`;
    throw new Error(msg);
  }
  if (!snapshot) {
    throw new Error(`Astra MCP returned empty payload for ${toolName}.`);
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

    const executor = new DynamicWorkerExecutor({ loader: env.LOADER, timeout: 15000, globalOutbound: null });
    let remainingCalls = 32;
    const guard = () => {
      if (remainingCalls-- <= 0) throw new Error("Code Mode MCP tool call limit (32) reached.");
    };

    try {
      const result = await runCode({
        code,
        executor,
        providers: [
          {
            name: "astra",
            fns: {
              getPoseWarping: async (nodePath?: unknown) => {
                guard();
                if (nodePath !== undefined && (typeof nodePath !== "string" || !nodePath || nodePath.length > 1024)) {
                  throw new Error("nodePath must be a nonempty string of at most 1024 characters.");
                }
                return callAstraTool(endpoint, token, poseWarpingTool, nodePath === undefined ? {} : { nodePath });
              },
            },
          },
          {
            name: "ecs",
            fns: {
              summary: async () => {
                guard();
                return callAstraTool(endpoint, token, "ecs_get_summary");
              },
              query: async (componentFilter?: unknown, limit?: unknown) => {
                guard();
                const args: Record<string, unknown> = {};
                if (componentFilter !== undefined) {
                  if (typeof componentFilter !== "string" || componentFilter.length > 128) {
                    throw new Error("componentFilter must be a string <= 128 chars.");
                  }
                  args.componentFilter = componentFilter;
                }
                if (limit !== undefined) {
                  if (typeof limit !== "number" || !Number.isInteger(limit) || limit < 1 || limit > 200) {
                    throw new Error("limit must be an integer between 1 and 200.");
                  }
                  args.limit = limit;
                }
                return callAstraTool(endpoint, token, "ecs_query_entities", args);
              },
              inspect: async (entityId: unknown) => {
                guard();
                return callAstraTool(endpoint, token, "ecs_inspect_entity", { entityId: assertEntityId(entityId) });
              },
              setField: async (entityId: unknown, componentType: unknown, fieldName: unknown, value: unknown) => {
                guard();
                return callAstraTool(endpoint, token, "ecs_set_component_field", {
                  entityId: assertEntityId(entityId),
                  componentType: assertNonEmptyStr(componentType, "componentType"),
                  fieldName: assertNonEmptyStr(fieldName, "fieldName"),
                  value,
                });
              },
              listComponentTypes: async () => {
                guard();
                return callAstraTool(endpoint, token, "ecs_list_component_types");
              },
              addComponent: async (entityId: unknown, componentType: unknown) => {
                guard();
                return callAstraTool(endpoint, token, "ecs_add_component", {
                  entityId: assertEntityId(entityId),
                  componentType: assertNonEmptyStr(componentType, "componentType"),
                });
              },
              removeComponent: async (entityId: unknown, componentType: unknown) => {
                guard();
                return callAstraTool(endpoint, token, "ecs_remove_component", {
                  entityId: assertEntityId(entityId),
                  componentType: assertNonEmptyStr(componentType, "componentType"),
                });
              },
              spawn: async () => {
                guard();
                return callAstraTool(endpoint, token, "ecs_spawn_entity");
              },
              clone: async (entityId: unknown) => {
                guard();
                return callAstraTool(endpoint, token, "ecs_clone_entity", { entityId: assertEntityId(entityId) });
              },
              destroy: async (entityId: unknown) => {
                guard();
                return callAstraTool(endpoint, token, "ecs_destroy_entity", { entityId: assertEntityId(entityId) });
              },
              focus: async (entityId: unknown) => {
                guard();
                return callAstraTool(endpoint, token, "ecs_focus_entity", { entityId: assertEntityId(entityId) });
              },
              worldControl: async (action: unknown) => {
                guard();
                const act = assertNonEmptyStr(action, "action", 16).toLowerCase();
                if (!["pause", "resume", "step", "status"].includes(act)) {
                  throw new Error("action must be one of: pause, resume, step, status.");
                }
                return callAstraTool(endpoint, token, "ecs_world_control", { action: act });
              },
            },
          },
          {
            name: "net",
            fns: {
              telemetry: async () => {
                guard();
                return callAstraTool(endpoint, token, "net_get_telemetry");
              },
              setSimProfile: async (latencyMs: unknown, jitterMs?: unknown, lossPercent?: unknown) => {
                guard();
                if (typeof latencyMs !== "number" || !Number.isFinite(latencyMs) || latencyMs < 0 || latencyMs > 2000) {
                  throw new Error("latencyMs must be a number in [0, 2000].");
                }
                const jit = jitterMs === undefined ? 0 : jitterMs;
                const loss = lossPercent === undefined ? 0 : lossPercent;
                if (typeof jit !== "number" || !Number.isFinite(jit) || jit < 0 || jit > 500) {
                  throw new Error("jitterMs must be a number in [0, 500].");
                }
                if (typeof loss !== "number" || !Number.isFinite(loss) || loss < 0 || loss > 100) {
                  throw new Error("lossPercent must be a number in [0, 100].");
                }
                return callAstraTool(endpoint, token, "net_set_sim_profile", {
                  latencyMs,
                  jitterMs: jit,
                  lossPercent: loss,
                });
              },
              listEntities: async () => {
                guard();
                return callAstraTool(endpoint, token, "net_list_replicated_entities");
              },
              forceFullSnapshot: async () => {
                guard();
                return callAstraTool(endpoint, token, "net_force_full_snapshot");
              },
            },
          },
          {
            name: "lod",
            fns: {
              telemetry: async () => {
                guard();
                return callAstraTool(endpoint, token, "lod_get_telemetry");
              },
              setBias: async (bias: unknown) => {
                guard();
                if (typeof bias !== "number" || !Number.isFinite(bias) || bias < 0.35 || bias > 2.0) {
                  throw new Error("bias must be a number in [0.35, 2.0].");
                }
                return callAstraTool(endpoint, token, "lod_set_bias", { bias, auto: false });
              },
              clearBias: async () => {
                guard();
                return callAstraTool(endpoint, token, "lod_set_bias", { auto: true });
              },
              sampleTerrain: async (x: unknown, z: unknown) => {
                guard();
                if (typeof x !== "number" || !Number.isFinite(x) || typeof z !== "number" || !Number.isFinite(z)) {
                  throw new Error("x and z must be finite numbers.");
                }
                return callAstraTool(endpoint, token, "lod_sample_terrain", { x, z });
              },
              sampleConcealment: async (x: unknown, z: unknown, maxConcealment?: unknown) => {
                guard();
                if (typeof x !== "number" || !Number.isFinite(x) || typeof z !== "number" || !Number.isFinite(z)) {
                  throw new Error("x and z must be finite numbers.");
                }
                const maxC = maxConcealment === undefined ? 1.0 : maxConcealment;
                if (typeof maxC !== "number" || !Number.isFinite(maxC) || maxC < 0 || maxC > 1) {
                  throw new Error("maxConcealment must be a number in [0, 1].");
                }
                return callAstraTool(endpoint, token, "lod_sample_foliage_concealment", { x, z, maxConcealment: maxC });
              },
            },
          },
          {
            name: "atmosphere",
            fns: {
              telemetry: async () => {
                guard();
                return callAstraTool(endpoint, token, "atmo_get_telemetry");
              },
              sample: async (x: unknown, y: unknown, z: unknown, vx?: unknown, vy?: unknown, vz?: unknown) => {
                guard();
                if (typeof x !== "number" || !Number.isFinite(x) ||
                    typeof y !== "number" || !Number.isFinite(y) ||
                    typeof z !== "number" || !Number.isFinite(z)) {
                  throw new Error("x, y, z must be finite numbers.");
                }
                const payload: Record<string, unknown> = { x, y, z };
                if (typeof vx === "number" && Number.isFinite(vx)) payload.vx = vx;
                if (typeof vy === "number" && Number.isFinite(vy)) payload.vy = vy;
                if (typeof vz === "number" && Number.isFinite(vz)) payload.vz = vz;
                return callAstraTool(endpoint, token, "atmo_sample_point", payload);
              },
              setPlanet: async (preset: unknown, options?: unknown) => {
                guard();
                if (preset !== "Earth" && preset !== "Mars" && preset !== "Titan" && preset !== "Moon") {
                  throw new Error("preset must be Earth, Mars, Titan, or Moon.");
                }
                const payload: Record<string, unknown> = { preset };
                if (options && typeof options === "object") {
                  const o = options as Record<string, unknown>;
                  if (typeof o.centerX === "number" && Number.isFinite(o.centerX)) payload.centerX = o.centerX;
                  if (typeof o.centerY === "number" && Number.isFinite(o.centerY)) payload.centerY = o.centerY;
                  if (typeof o.centerZ === "number" && Number.isFinite(o.centerZ)) payload.centerZ = o.centerZ;
                  if (typeof o.radiusM === "number" && Number.isFinite(o.radiusM) && o.radiusM >= 100) payload.radiusM = o.radiusM;
                  if (typeof o.qualityTier === "number" && Number.isInteger(o.qualityTier) && o.qualityTier >= 0 && o.qualityTier <= 3) {
                    payload.qualityTier = o.qualityTier;
                  }
                }
                return callAstraTool(endpoint, token, "atmo_set_planet", payload);
              },
            },
          },
          {
            name: "voxel",
            fns: {
              telemetry: async () => {
                guard();
                return callAstraTool(endpoint, token, "voxel_get_telemetry");
              },
              carveSphere: async (x: unknown, y: unknown, z: unknown, radiusM: unknown) => {
                guard();
                if (typeof x !== "number" || !Number.isFinite(x) ||
                    typeof y !== "number" || !Number.isFinite(y) ||
                    typeof z !== "number" || !Number.isFinite(z) ||
                    typeof radiusM !== "number" || !Number.isFinite(radiusM) || radiusM < 0.5 || radiusM > 250) {
                  throw new Error("x, y, z must be finite numbers and radiusM in [0.5, 250].");
                }
                return callAstraTool(endpoint, token, "voxel_carve_sphere", { x, y, z, radiusM });
              },
              saveRegion: async (directory: unknown) => {
                guard();
                if (typeof directory !== "string" || directory.length === 0) {
                  throw new Error("directory must be a non-empty string.");
                }
                return callAstraTool(endpoint, token, "voxel_save_region", { directory });
              },
              loadRegion: async (directory: unknown) => {
                guard();
                if (typeof directory !== "string" || directory.length === 0) {
                  throw new Error("directory must be a non-empty string.");
                }
                return callAstraTool(endpoint, token, "voxel_load_region", { directory });
              },
            },
          },
          {
            name: "animation",
            fns: {
              telemetry: async () => {
                guard();
                return callAstraTool(endpoint, token, "anim_get_telemetry");
              },
              solveTraversal: async (mode: unknown, vx?: unknown, vy?: unknown, vz?: unknown, ledgeHeightM?: unknown) => {
                guard();
                if (typeof mode !== "string" || mode.length === 0) {
                  throw new Error("mode must be a traversal mode string.");
                }
                const payload: Record<string, unknown> = { mode };
                if (typeof vx === "number" && Number.isFinite(vx)) payload.vx = vx;
                if (typeof vy === "number" && Number.isFinite(vy)) payload.vy = vy;
                if (typeof vz === "number" && Number.isFinite(vz)) payload.vz = vz;
                if (typeof ledgeHeightM === "number" && Number.isFinite(ledgeHeightM)) payload.ledgeHeightM = ledgeHeightM;
                return callAstraTool(endpoint, token, "anim_solve_traversal", payload);
              },
              readPoseBuffer: async (actorId: unknown) => {
                guard();
                if (typeof actorId !== "number" || !Number.isInteger(actorId) || actorId < 1) {
                  throw new Error("actorId must be a positive integer.");
                }
                return callAstraTool(endpoint, token, "anim_read_pose_buffer", { actorId });
              },
            },
          },
          {
            name: "ai",
            fns: {
              telemetry: async () => {
                guard();
                return callAstraTool(endpoint, token, "ai_get_telemetry");
              },
              evaluateUtility: async (value01: unknown, weight?: unknown, curveType?: unknown) => {
                guard();
                if (typeof value01 !== "number" || !Number.isFinite(value01) || value01 < 0 || value01 > 1) {
                  throw new Error("value01 must be a finite number in [0, 1].");
                }
                const payload: Record<string, unknown> = { value01 };
                if (typeof weight === "number" && Number.isFinite(weight) && weight >= 0) payload.weight = weight;
                if (typeof curveType === "number" && Number.isInteger(curveType) && curveType >= 0 && curveType <= 3) payload.curveType = curveType;
                return callAstraTool(endpoint, token, "ai_evaluate_utility", payload);
              },
              queryEqs: async (originX: unknown, originY: unknown, originZ: unknown, threatX: unknown, threatY: unknown, threatZ: unknown, options?: unknown) => {
                guard();
                if (typeof originX !== "number" || typeof originY !== "number" || typeof originZ !== "number" ||
                    typeof threatX !== "number" || typeof threatY !== "number" || typeof threatZ !== "number") {
                  throw new Error("origin and threat coordinates must be numbers.");
                }
                const payload: Record<string, unknown> = { originX, originY, originZ, threatX, threatY, threatZ };
                if (options && typeof options === "object") {
                  const o = options as Record<string, unknown>;
                  if (typeof o.hazardX === "number") payload.hazardX = o.hazardX;
                  if (typeof o.hazardY === "number") payload.hazardY = o.hazardY;
                  if (typeof o.hazardZ === "number") payload.hazardZ = o.hazardZ;
                  if (typeof o.preferredDistM === "number") payload.preferredDistM = o.preferredDistM;
                  if (typeof o.is3dSpherical === "boolean") payload.is3dSpherical = o.is3dSpherical;
                }
                return callAstraTool(endpoint, token, "ai_query_eqs", payload);
              },
              inspectCollective: async (collectiveId: unknown) => {
                guard();
                if (typeof collectiveId !== "number" || !Number.isInteger(collectiveId) || collectiveId < 1) {
                  throw new Error("collectiveId must be a positive integer.");
                }
                return callAstraTool(endpoint, token, "ai_inspect_collective", { collectiveId });
              },
            },
          },
          {
            name: "abp",
            fns: {
              telemetry: async () => {
                guard();
                return callAstraTool(endpoint, token, "abp_get_telemetry");
              },
              getGraph: async () => {
                guard();
                return callAstraTool(endpoint, token, "abp_get_graph");
              },
              createGraph: async (name: unknown, blank?: unknown) => {
                guard();
                if (typeof name !== "string" || name.length === 0) throw new Error("name must be a non-empty string.");
                return callAstraTool(endpoint, token, "abp_create_graph", { name, blank: Boolean(blank) });
              },
              addNode: async (id: unknown, kind: unknown, title?: unknown, x?: unknown, y?: unknown) => {
                guard();
                if (typeof id !== "string" || typeof kind !== "string") throw new Error("id and kind must be strings.");
                return callAstraTool(endpoint, token, "abp_add_node", { id, kind, title, x, y });
              },
              connectPins: async (fromNodeId: unknown, toNodeId: unknown, fromPort = 0, toPort = 0) => {
                guard();
                if (typeof fromNodeId !== "string" || typeof toNodeId !== "string") throw new Error("fromNodeId and toNodeId must be strings.");
                return callAstraTool(endpoint, token, "abp_connect_pins", { fromNodeId, fromPort, toNodeId, toPort });
              },
              setParam: async (name: unknown, value: unknown) => {
                guard();
                if (typeof name !== "string" || typeof value !== "number") throw new Error("name must be string and value must be number.");
                return callAstraTool(endpoint, token, "abp_set_param", { name, value });
              },
              triggerMontage: async (slotName: unknown, durationSec = 0.6) => {
                guard();
                if (typeof slotName !== "string") throw new Error("slotName must be a string.");
                return callAstraTool(endpoint, token, "abp_trigger_montage_slot", { slotName, durationSec });
              },
            },
          },
          {
            name: "world",
            fns: {
              telemetry: async () => {
                guard();
                return callAstraTool(endpoint, token, "world_get_telemetry");
              },
              scatterSector: async (sectorX: unknown, sectorZ: unknown, gridDim = 4, worldSeed = 1337) => {
                guard();
                if (typeof sectorX !== "number" || typeof sectorZ !== "number") {
                  throw new Error("sectorX and sectorZ must be integers.");
                }
                return callAstraTool(endpoint, token, "world_scatter_sector", { sectorX, sectorZ, gridDim, worldSeed });
              },
            },
          },
          {
            name: "feel",
            fns: {
              telemetry: async () => {
                guard();
                return callAstraTool(endpoint, token, "feel_get_telemetry");
              },
              triggerTrauma: async (amount01: unknown) => {
                guard();
                if (typeof amount01 !== "number" || amount01 < 0 || amount01 > 1) throw new Error("amount01 must be in [0, 1].");
                return callAstraTool(endpoint, token, "feel_trigger_trauma", { amount01 });
              },
              triggerHitstop: async (durationSec: unknown, timeScale = 0.05) => {
                guard();
                if (typeof durationSec !== "number" || durationSec <= 0) throw new Error("durationSec must be > 0.");
                return callAstraTool(endpoint, token, "feel_trigger_hitstop", { durationSec, timeScale });
              },
              playCue: async (cue: unknown) => {
                guard();
                return callAstraTool(endpoint, token, "feel_play_cue", (cue && typeof cue === "object" ? cue : {}) as Record<string, unknown>);
              },
            },
          },
        ],
      });
      return Response.json(truncateResult(result));
    } catch (error) {
      return Response.json(truncateResult({ error: String(error) }), { status: 422 });
    }
  },
};
