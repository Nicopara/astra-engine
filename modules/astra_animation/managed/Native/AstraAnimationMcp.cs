#nullable enable
using System;
using System.Numerics;
using System.Runtime.CompilerServices;
using System.Text.Json.Nodes;
using Astra.Mcp;

namespace Astra.Animation;

public static class AstraAnimationMcp
{
    private static bool _hooked;

#pragma warning disable CA2255
    [ModuleInitializer]
#pragma warning restore CA2255
    internal static void AutoHook()
    {
        if (_hooked) return;
        _hooked = true;
        AstraMcpRuntime.OnServerCreated += srv => { if (srv?.Registry != null) Register(srv.Registry); };
        if (AstraMcpRuntime.Server?.Registry != null) Register(AstraMcpRuntime.Server.Registry);
    }

    private static JsonObject Schema(JsonObject props, params string[] required)
    {
        var req = new JsonArray();
        foreach (string r in required) req.Add(r);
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
            "anim_get_telemetry",
            "Read Astra.Animation ABI status (v2 pose batching + v3 kinematics/retargeting/spring/traversal).",
            Schema(new JsonObject()),
            _ => AstraMcpToolResult.Complete(new JsonObject
            {
                ["ok"] = true,
                ["abiVersion"] = AstraAnimationAbi.Version,
                ["poseBatchAvailable"] = AstraAnimationAbi.IsAvailable,
                ["kinematicsAvailable"] = AstraAnimationKinematics.IsNativeAvailable,
            }),
            category: "animation",
            tags: new[] { "animation", "kinematics", "retarget", "euphoria", "telemetry" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "anim_solve_traversal",
            "Evaluate traversal kinematics and Euphoria active-ragdoll stiffness/damping modulation for a given traversal mode.",
            Schema(new JsonObject
            {
                ["mode"] = new JsonObject { ["type"] = "string", ["enum"] = new JsonArray { "Locomotion", "LedgeMantle", "WallKick", "SlideRoll", "Shootdodge", "AnthemFlight" } },
                ["vx"] = new JsonObject { ["type"] = "number" },
                ["vy"] = new JsonObject { ["type"] = "number" },
                ["vz"] = new JsonObject { ["type"] = "number" },
                ["ledgeHeightM"] = new JsonObject { ["type"] = "number" },
            }, "mode"),
            args =>
            {
                string modeStr = args?["mode"]?.GetValue<string>() ?? "Locomotion";
                if (!Enum.TryParse<AstraTraversalMode>(modeStr, ignoreCase: true, out var mode))
                    mode = AstraTraversalMode.Locomotion;
                var inp = new AstraTraversalKinematicsInput
                {
                    Mode = (int)mode,
                    VelX = args?["vx"]?.GetValue<float>() ?? 0f,
                    VelY = args?["vy"]?.GetValue<float>() ?? 0f,
                    VelZ = args?["vz"]?.GetValue<float>() ?? 0f,
                    LedgeHeightM = args?["ledgeHeightM"]?.GetValue<float>() ?? 1.2f,
                    Dt = 0.016f,
                };
                var o = AstraAnimationKinematics.SolveTraversalKinematics(in inp);
                return AstraMcpToolResult.Complete(new JsonObject
                {
                    ["ok"] = true,
                    ["mode"] = mode.ToString(),
                    ["pelvisOffsetY"] = o.PelvisOffsetY,
                    ["spinePitchRad"] = o.SpinePitchRad,
                    ["spineRollRad"] = o.SpineRollRad,
                    ["euphoriaStiffnessScale"] = o.EuphoriaStiffnessScale,
                    ["euphoriaDampingScale"] = o.EuphoriaDampingScale,
                    ["hitImpulseGain"] = o.HitImpulseGain,
                });
            },
            category: "animation",
            tags: new[] { "animation", "traversal", "euphoria", "kinematics" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "anim_read_pose_buffer",
            "Read the latest shared Animation <-> Euphoria pose buffer bone count and root bone transform for an actorId.",
            Schema(new JsonObject
            {
                ["actorId"] = new JsonObject { ["type"] = "integer", ["minimum"] = 1 },
            }, "actorId"),
            args =>
            {
                ulong actorId = (ulong)(args?["actorId"]?.GetValue<long>() ?? 0);
                Span<Vector3> pos = stackalloc Vector3[128];
                Span<Quaternion> rot = stackalloc Quaternion[128];
                int count = AstraAnimationKinematics.ReadPoseBuffer(actorId, pos, rot);
                return AstraMcpToolResult.Complete(new JsonObject
                {
                    ["ok"] = true,
                    ["actorId"] = (long)actorId,
                    ["boneCount"] = count,
                    ["rootPos"] = count > 0 ? new JsonArray { pos[0].X, pos[0].Y, pos[0].Z } : null,
                });
            },
            category: "animation",
            tags: new[] { "animation", "pose", "euphoria" }
        ));
    }
}
