using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using System.Text.Json.Nodes;
using Astra.Mcp;

namespace Astra.Particles
{
    /// <summary>
    /// Engine-level MCP 2.0 (2026-07-28) &amp; Code Mode 2.0 provider for Astra.Particles:
    /// emitter/behavior auditing, live burst spawning, solo/mute/pause toggles, quality-tier
    /// switching, real-time telemetry, and per-emitter step/render timing.
    /// </summary>
    public static class AstraParticlesMcp
    {
        private static bool _hooked;

        [ModuleInitializer]
        internal static void AutoHook()
        {
            if (_hooked) return;
            _hooked = true;
            AstraMcpRuntime.OnServerCreated += srv =>
            {
                if (srv?.Registry != null)
                {
                    Register(srv.Registry);
                }
            };
            if (AstraMcpRuntime.Server?.Registry != null)
            {
                Register(AstraMcpRuntime.Server.Registry);
            }
        }

        public static void PublishBudgetAlert(double cpuSimUs, double thresholdUs = 1000.0)
        {
            if (cpuSimUs > thresholdUs && AstraMcpRuntime.IsAvailable)
            {
                AstraMcp.PublishEvent("notifications/particles/budget_exceeded", new
                {
                    cpu_sim_us = cpuSimUs,
                    threshold_us = thresholdUs,
                });
            }
        }
        private static JsonObject Schema(JsonObject props, params string[] required)
        {
            var req = new JsonArray();
            foreach (var r in required)
            {
                req.Add(r);
            }
            return new JsonObject
            {
                ["type"] = "object",
                ["properties"] = props,
                ["required"] = req,
                ["additionalProperties"] = false,
            };
        }

        public static void Register(AstraMcpToolRegistry registry)
        {
            if (registry == null) return;

            registry.RegisterTool(new AstraMcpToolDefinition(
                "particles_profile_frame",
                "Read Astra.Particles ECS telemetry: active emitters, particle counts, stage microseconds, collisions, sub-spawns, and memory.",
                Schema(new JsonObject()),
                _ => AstraMcpToolResult.Complete(BuildTelemetryJson()),
                category: "particles",
                tags: new[] { "particles", "ecs", "vfx", "telemetry", "audit" }
            ));

            registry.RegisterTool(new AstraMcpToolDefinition(
                "particles_list_emitters",
                "List all active ECS particle emitters with per-stage timing, behavior flags, and Solo/Mute/Pause state for Code Mode filtering.",
                Schema(new JsonObject()),
                _ => AstraMcpToolResult.Complete(BuildEmittersJson()),
                category: "particles",
                tags: new[] { "particles", "ecs", "audit", "codemode" }
            ));

            registry.RegisterTool(new AstraMcpToolDefinition(
                "particles_emitter_timings",
                "Read per-emitter particle timing to find bottlenecks: last and smoothed average simulation-step and indirect "
                + "render-submission microseconds plus live particle counts for every emitter, slowest average step first.",
                Schema(new JsonObject()),
                _ => AstraMcpToolResult.Complete(BuildEmitterTimingsJson()),
                category: "particles",
                tags: new[] { "particles", "ecs", "vfx", "telemetry", "audit", "codemode" }
            ));

            registry.RegisterTool(new AstraMcpToolDefinition(
                "particles_create_emitter",
                "Create a new ECS particle emitter with behavior flags and emission rate.",
                Schema(new JsonObject
                {
                    ["name"] = new JsonObject { ["type"] = "string", ["description"] = "Emitter name" },
                    ["max_particles"] = new JsonObject { ["type"] = "integer", ["minimum"] = 16, ["maximum"] = 1000000 },
                    ["behavior_mask"] = new JsonObject { ["type"] = "integer", ["description"] = "Bitmask of ParticleBehaviorFlags" },
                    ["emission_rate"] = new JsonObject { ["type"] = "number", ["minimum"] = 0 },
                }, "name"),
                args =>
                {
                    string name = args?["name"]?.GetValue<string>() ?? "mcp_emitter";
                    uint maxP = (uint)(args?["max_particles"]?.GetValue<int>() ?? 2048);
                    uint mask = (uint)(args?["behavior_mask"]?.GetValue<long>() ?? (long)(ParticleBehaviorFlags.SpawnRate | ParticleBehaviorFlags.ForceGravity));
                    float rate = args?["emission_rate"]?.GetValue<float>() ?? 120f;
                    uint id = AstraParticles.CreateEmitter(name, maxP, (ParticleBehaviorFlags)mask, rate);
                    return AstraMcpToolResult.Complete(new JsonObject
                    {
                        ["ok"] = id > 0,
                        ["emitter_id"] = (int)id,
                        ["name"] = name,
                    });
                },
                category: "particles",
                tags: new[] { "particles", "ecs", "spawn" }
            ));

            registry.RegisterTool(new AstraMcpToolDefinition(
                "particles_spawn_burst",
                "Emit an immediate burst of particles from an ECS emitter.",
                Schema(new JsonObject
                {
                    ["emitter_id"] = new JsonObject { ["type"] = "integer", ["minimum"] = 1 },
                    ["count"] = new JsonObject { ["type"] = "integer", ["minimum"] = 1, ["maximum"] = 100000 },
                    ["x"] = new JsonObject { ["type"] = "number" },
                    ["y"] = new JsonObject { ["type"] = "number" },
                    ["z"] = new JsonObject { ["type"] = "number" },
                }, "emitter_id", "count"),
                args =>
                {
                    uint id = (uint)(args?["emitter_id"]?.GetValue<int>() ?? 0);
                    uint count = (uint)(args?["count"]?.GetValue<int>() ?? 32);
                    float x = args?["x"]?.GetValue<float>() ?? 0f;
                    float y = args?["y"]?.GetValue<float>() ?? 0f;
                    float z = args?["z"]?.GetValue<float>() ?? 0f;
                    bool ok = AstraParticles.EmitBurst(id, count, x, y, z);
                    return AstraMcpToolResult.Complete(new JsonObject
                    {
                        ["ok"] = ok,
                        ["emitter_id"] = (int)id,
                        ["count"] = (int)count,
                    });
                },
                category: "particles",
                tags: new[] { "particles", "burst", "vfx" }
            ));

            registry.RegisterTool(new AstraMcpToolDefinition(
                "particles_set_audit_flags",
                "Toggle active, paused, muted, or solo audit flags on an ECS emitter.",
                Schema(new JsonObject
                {
                    ["emitter_id"] = new JsonObject { ["type"] = "integer", ["minimum"] = 1 },
                    ["active"] = new JsonObject { ["type"] = "boolean" },
                    ["paused"] = new JsonObject { ["type"] = "boolean" },
                    ["muted"] = new JsonObject { ["type"] = "boolean" },
                    ["solo"] = new JsonObject { ["type"] = "boolean" },
                }, "emitter_id"),
                args =>
                {
                    uint id = (uint)(args?["emitter_id"]?.GetValue<int>() ?? 0);
                    bool active = args?["active"]?.GetValue<bool>() ?? true;
                    bool paused = args?["paused"]?.GetValue<bool>() ?? false;
                    bool muted = args?["muted"]?.GetValue<bool>() ?? false;
                    bool solo = args?["solo"]?.GetValue<bool>() ?? false;
                    bool ok = AstraParticles.SetFlags(id, active, paused, muted, solo);
                    return AstraMcpToolResult.Complete(new JsonObject
                    {
                        ["ok"] = ok,
                        ["emitter_id"] = (int)id,
                        ["active"] = active,
                        ["paused"] = paused,
                        ["muted"] = muted,
                        ["solo"] = solo,
                    });
                },
                category: "particles",
                tags: new[] { "particles", "audit", "solo", "mute" }
            ));

            registry.RegisterTool(new AstraMcpToolDefinition(
                "particles_set_quality_tier",
                "Set global particle quality tier (0=Low, 1=Medium, 2=High, 3=Epic).",
                Schema(new JsonObject
                {
                    ["tier"] = new JsonObject { ["type"] = "integer", ["minimum"] = 0, ["maximum"] = 3 },
                }, "tier"),
                args =>
                {
                    int tier = Math.Clamp(args?["tier"]?.GetValue<int>() ?? 2, 0, 3);
                    AstraParticles.SetQualityTier((ParticleQualityTier)tier);
                    return AstraMcpToolResult.Complete(new JsonObject
                    {
                        ["ok"] = true,
                        ["quality_tier"] = tier,
                    });
                },
                category: "particles",
                tags: new[] { "particles", "quality", "scalability" }
            ));

            registry.RegisterTool(new AstraMcpToolDefinition(
                "slang_hot_reload",
                "Invalidate compiled Slang GPU compute/render particle shader caches and trigger recompilation.",
                Schema(new JsonObject
                {
                    ["tier"] = new JsonObject { ["type"] = "integer", ["minimum"] = 0, ["maximum"] = 3 },
                }),
                args =>
                {
                    int tier = Math.Clamp(args?["tier"]?.GetValue<int>() ?? (int)AstraParticles.GetTelemetry().QualityTier, 0, 3);
                    AstraParticles.SetQualityTier((ParticleQualityTier)tier);
                    if (AstraMcpRuntime.IsAvailable)
                    {
                        AstraMcp.PublishEvent("notifications/slang/reloaded", new { quality_tier = tier });
                    }
                    return AstraMcpToolResult.Complete(new JsonObject
                    {
                        ["ok"] = true,
                        ["reloaded"] = true,
                        ["quality_tier"] = tier,
                    });
                },
                category: "slang",
                tags: new[] { "slang", "shader", "particles", "hot_reload" }
            ));

            registry.RegisterResource(new AstraMcpResourceDefinition(
                "astra://particles/telemetry",
                "Astra Particles Telemetry",
                "Live ECS particle simulation metrics, stage timings, and memory footprint.",
                "application/json",
                () => BuildTelemetryJson().ToJsonString(),
                threadSafe: true,
                cacheTtlMs: 100
            ));

            registry.RegisterResource(new AstraMcpResourceDefinition(
                "astra://particles/emitters",
                "Astra Particles Emitter Audits",
                "Per-emitter particle counts, behavior masks, and stage timings.",
                "application/json",
                () => BuildEmittersJson().ToJsonString(),
                threadSafe: true,
                cacheTtlMs: 100
            ));
        }

        private static JsonObject BuildTelemetryJson()
        {
            ParticleTelemetry t = AstraParticles.GetTelemetry();
            return new JsonObject
            {
                ["using_native_abi"] = AstraParticles.UsingNativeAbi,
                ["active_emitters"] = (int)t.ActiveEmitters,
                ["active_particles"] = (int)t.ActiveParticles,
                ["total_capacity"] = (int)t.TotalCapacity,
                ["culled_emitters"] = (int)t.CulledEmitters,
                ["gpu_emitters"] = (int)t.GpuEmitters,
                ["collision_events"] = (int)t.CollisionEvents,
                ["sub_emitter_spawns"] = (int)t.SubEmitterSpawns,
                ["quality_tier"] = (int)t.QualityTier,
                ["cpu_sim_us"] = t.CpuSimUs,
                ["gpu_sim_us"] = t.GpuSimUs,
                ["spawn_us"] = t.SpawnUs,
                ["force_us"] = t.ForceUs,
                ["collide_us"] = t.CollideUs,
                ["render_sync_us"] = t.RenderSyncUs,
                ["memory_bytes"] = (long)t.MemoryBytes,
            };
        }

        private static JsonObject BuildEmittersJson()
        {
            AstraParticles.TryGetEmitterTimings(out List<ParticleEmitterTimingInfo> timings);
            var items = new JsonArray();
            foreach (var e in AstraParticles.GetEmitterAudits())
            {
                var item = new JsonObject
                {
                    ["emitter_id"] = (int)e.EmitterId,
                    ["name"] = e.Name,
                    ["active_particles"] = (int)e.ActiveParticles,
                    ["max_particles"] = (int)e.MaxParticles,
                    ["behavior_mask"] = (long)e.Behaviors,
                    ["render_mode"] = (int)e.RenderMode,
                    ["active"] = e.Active,
                    ["paused"] = e.Paused,
                    ["muted"] = e.Muted,
                    ["solo"] = e.Solo,
                    ["culled"] = e.Culled,
                    ["gpu_active"] = e.GpuActive,
                    ["spawn_us"] = e.SpawnUs,
                    ["force_us"] = e.ForceUs,
                    ["collide_us"] = e.CollideUs,
                    ["render_us"] = e.RenderUs,
                    ["total_us"] = e.TotalUs,
                    ["memory_bytes"] = (long)e.MemoryBytes,
                };
                // The timings come from a separate engine read and are matched to the audit by emitter id.
                ParticleEmitterTimingInfo timing = timings?.Find(t => t.Id == e.EmitterId);
                if (timing != null)
                {
                    AddTimingFields(item, timing);
                }
                items.Add(item);
            }
            return new JsonObject
            {
                ["count"] = items.Count,
                ["items"] = items,
            };
        }

        private static JsonObject BuildEmitterTimingsJson()
        {
            bool readOk = AstraParticles.TryGetEmitterTimings(out List<ParticleEmitterTimingInfo> timings);
            var items = new JsonArray();
            double totalStepUs = 0.0;
            double totalRenderUs = 0.0;
            if (timings != null)
            {
                // Slowest emitter first, so that the bottleneck is the first item a reader sees.
                timings.Sort((a, b) => b.AvgStepUs.CompareTo(a.AvgStepUs));
                foreach (ParticleEmitterTimingInfo t in timings)
                {
                    totalStepUs += t.AvgStepUs;
                    totalRenderUs += t.AvgRenderUs;
                    var item = new JsonObject
                    {
                        ["id"] = (int)t.Id,
                        ["particles"] = (int)t.Particles,
                    };
                    AddTimingFields(item, t);
                    items.Add(item);
                }
            }
            var result = new JsonObject
            {
                ["using_native_abi"] = AstraParticles.UsingNativeAbi,
                ["ok"] = readOk,
                ["count"] = items.Count,
                ["total_step_us"] = totalStepUs,
                ["total_render_us"] = totalRenderUs,
                ["items"] = items,
            };
            if (!readOk)
            {
                result["error"] = "Emitter timings could not be read from the engine.";
            }
            return result;
        }

        private static void AddTimingFields(JsonObject item, ParticleEmitterTimingInfo t)
        {
            item["last_step_us"] = (long)t.LastStepUs;
            item["avg_step_us"] = t.AvgStepUs;
            item["last_render_us"] = (long)t.LastRenderUs;
            item["avg_render_us"] = t.AvgRenderUs;
        }
    }
}
