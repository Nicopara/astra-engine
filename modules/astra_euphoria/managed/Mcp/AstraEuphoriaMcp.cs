using System;
using System.Collections.Generic;
using System.IO;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;
using Astra.Animation;
using Astra.Mcp;
using Godot;

namespace Astra.Euphoria;

public interface IAstraEuphoriaHost
{
    string BuildStatusJson();
    string AuditDependenciesJson();
    string BuildJointTelemetryJson(string? jointName);
    string ApplyBehaviorOverridesJson(JsonObject args);
    string ApplyJointOverrideJson(JsonObject args);
    string ApplyHitOrPushJson(JsonObject args);
    string TriggerThreatOrSurfaceJson(JsonObject args);
    CustomBoneRigInstance? GetBoneRigInstance();
    EuphoriaBvhRecorder? GetBvhRecorder();
}

/// <summary>
/// Engine-level MCP 2.0 (2026-07-28) + Code Mode 2.0 pack for Astra.Euphoria and Astra.Animation bone rigs.
/// Registers 11 tools (including MRTR-approved config save & async BVH export task), resource arch://euphoria/telemetry,
/// and 2 Code Mode snippets.
/// </summary>
public static class AstraEuphoriaMcp
{
    public static IAstraEuphoriaHost? ActiveHost { get; set; }

    public static void Register(AstraMcpToolRegistry registry, AstraMcpTaskManager? taskManager = null)
    {
        if (registry == null) return;

        RegisterHostForwarder(registry, "euphoria_get_status",
            "Returns whole-body mass, COM, Capture-Point error, Fall phase, surface friction, active stacked behaviors, and drive backend name.",
            new JsonObject(), new[] { "euphoria", "ragdoll", "balance", "status" },
            (h, _) => h.BuildStatusJson());

        RegisterHostForwarder(registry, "euphoria_audit_dependencies",
            "Audits bound vs fallback Euphoria dependencies (ECS, PoseProvider, PhysxDriveBackend, ThreatProvider, SurfaceContactProvider, McpRegistrar).",
            new JsonObject(), new[] { "euphoria", "dependencies", "audit" },
            (h, _) => h.AuditDependenciesJson());

        RegisterHostForwarder(registry, "euphoria_get_joint_telemetry",
            "Returns live Swing-Twist actual vs desired degrees, strength/damping, opposeGravity, and applied torque (Nm) for 1 or all 20 joints.",
            new JsonObject { ["jointName"] = Prop("string", "Optional single joint name (e.g. hip_left, spine_0).") },
            new[] { "euphoria", "joints", "telemetry" },
            (h, a) => h.BuildJointTelemetryJson(a["jointName"]?.GetValue<string>()));

        RegisterHostForwarder(registry, "euphoria_set_behaviors",
            "Enable/disable or tune stacked Euphoria behaviors (Balance, Stumble, Writhe, ArmWindmill, AvoidBrace, HeadLook, PointGun, ReachGrab).",
            new JsonObject
            {
                ["balance"] = Prop("boolean", "Enable Balance behavior"),
                ["stumble"] = Prop("boolean", "Enable Stumble behavior"),
                ["writhe"] = Prop("boolean", "Enable Writhe behavior"),
                ["windmill"] = Prop("boolean", "Enable ArmWindmill behavior"),
                ["avoidBrace"] = Prop("boolean", "Enable AvoidBrace behavior"),
                ["headLook"] = Prop("boolean", "Enable HeadLook behavior"),
                ["pointGun"] = Prop("boolean", "Enable PointGun behavior"),
                ["reachGrab"] = Prop("boolean", "Enable ReachGrab behavior"),
                ["muscleScale"] = Prop("number", "Global muscle scale multiplier")
            },
            new[] { "euphoria", "behaviors", "control" },
            (h, a) => h.ApplyBehaviorOverridesJson(a));

        RegisterHostForwarder(registry, "euphoria_set_joint_override",
            "Override a single Euphoria joint's target Swing-Twist angles (degrees), strength, damping, or opposeGravity.",
            new JsonObject
            {
                ["jointName"] = Prop("string", "Target joint name (e.g. spine_0, shoulder_left, hip_right)"),
                ["lean1Deg"] = Prop("number", "Target lean1 in degrees"),
                ["lean2Deg"] = Prop("number", "Target lean2 in degrees"),
                ["twistDeg"] = Prop("number", "Target twist in degrees"),
                ["strength"] = Prop("number", "Override strength"),
                ["damping"] = Prop("number", "Override damping"),
                ["opposeGravity"] = Prop("number", "Override opposeGravity 0..1")
            },
            new[] { "euphoria", "joint", "override" },
            (h, a) => h.ApplyJointOverrideJson(a));

        RegisterHostForwarder(registry, "euphoria_apply_hit_or_push",
            "Apply a physics impulse hit or stumble push to a Euphoria body part (e.g. Spine_2, Head, Thigh_Left).",
            new JsonObject
            {
                ["bodyName"] = Prop("string", "Target body name (default Spine_2)"),
                ["impulseX"] = Prop("number", "Impulse X (N*s)"),
                ["impulseY"] = Prop("number", "Impulse Y (N*s)"),
                ["impulseZ"] = Prop("number", "Impulse Z (N*s)")
            },
            new[] { "euphoria", "impulse", "hit" },
            (h, a) => h.ApplyHitOrPushJson(a));

        RegisterHostForwarder(registry, "euphoria_trigger_threat_or_surface",
            "Inject a synthetic threat vector or surface friction override into EuphoriaSensorBus.",
            new JsonObject
            {
                ["threatX"] = Prop("number", "Threat world X"),
                ["threatY"] = Prop("number", "Threat world Y"),
                ["threatZ"] = Prop("number", "Threat world Z"),
                ["friction"] = Prop("number", "Surface friction 0.05..2.0")
            },
            new[] { "euphoria", "sensor", "threat", "surface" },
            (h, a) => h.TriggerThreatOrSurfaceJson(a));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "euphoria_inspect_bone_rig",
            "Inspect the shared Astra.Animation data-based bone rig (CustomSkeletonAsset & CustomBoneRigInstance) and native ABI status.",
            new JsonObject
            {
                ["type"] = "object",
                ["properties"] = new JsonObject(),
                ["required"] = new JsonArray()
            },
            _ =>
            {
                var boneRig = ActiveHost?.GetBoneRigInstance();
                var payload = new JsonObject
                {
                    ["ok"] = true,
                    ["euphoriaAbiMode"] = AstraEuphoriaNativeAbi.AbiMode,
                    ["euphoriaNativeVersion"] = AstraEuphoriaNativeAbi.NativeVersion,
                    ["animationAbiMode"] = AstraAnimationAbi.AbiMode,
                    ["animationAbiVersion"] = AstraAnimationAbi.Version,
                    ["supportsNativeSlerp"] = AstraAnimationAbi.SupportsNativeSlerp,
                    ["hostBound"] = ActiveHost != null,
                    ["boneRigBound"] = boneRig != null
                };
                if (boneRig != null)
                {
                    payload["boneCount"] = boneRig.Asset.BoneCount;
                    payload["drivenBoneCount"] = boneRig.DrivenBoneCount;
                    payload["severedBoneCount"] = boneRig.SeveredBoneCount;
                    payload["poseSubmissionCount"] = boneRig.AstraPoseSubmissionCount;
                    payload["lastPoseError"] = boneRig.LastAstraPoseError?.ToString() ?? "";
                }
                return payload;
            },
            category: "euphoria",
            tags: new[] { "euphoria", "animation", "bone", "rig", "inspect" },
            threadSafe: true));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "euphoria_list_configs",
            "List EuphoriaConfigAsset .tres files under a res:// directory (default res://Packages/ArchEuphoriaCore/DataAssets).",
            new JsonObject
            {
                ["type"] = "object",
                ["properties"] = new JsonObject
                {
                    ["rootPath"] = Prop("string", "res:// directory to scan")
                },
                ["required"] = new JsonArray()
            },
            args =>
            {
                string root = args["rootPath"]?.GetValue<string>() ?? "res://Packages/ArchEuphoriaCore/DataAssets";
                var files = new JsonArray();
                try
                {
                    string globalRoot = ProjectSettings.GlobalizePath(root);
                    if (Directory.Exists(globalRoot))
                    {
                        foreach (string f in Directory.GetFiles(globalRoot, "*.tres", SearchOption.AllDirectories))
                        {
                            string rel = Path.GetRelativePath(globalRoot, f).Replace('\\', '/');
                            files.Add($"{root.TrimEnd('/')}/{rel}");
                        }
                    }
                }
                catch { }
                return new JsonObject
                {
                    ["ok"] = true,
                    ["rootPath"] = root,
                    ["count"] = files.Count,
                    ["configs"] = files
                };
            },
            category: "euphoria",
            tags: new[] { "euphoria", "config", "assets" },
            threadSafe: true));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "euphoria_save_config",
            "Save or update an Euphoria config JSON/tres snapshot to disk (requires MRTR approval).",
            new JsonObject
            {
                ["type"] = "object",
                ["properties"] = new JsonObject
                {
                    ["outputPath"] = Prop("string", "Target res://, user://, or absolute path"),
                    ["configJson"] = Prop("string", "JSON configuration payload to persist")
                },
                ["required"] = new JsonArray("outputPath", "configJson")
            },
            args =>
            {
                string outPath = args["outputPath"]?.GetValue<string>() ?? "";
                string cfgJson = args["configJson"]?.GetValue<string>() ?? "{}";
                if (string.IsNullOrWhiteSpace(outPath))
                    return new JsonObject { ["ok"] = false, ["error"] = "outputPath is required." };

                string resolved = outPath.StartsWith("res://", StringComparison.OrdinalIgnoreCase) || outPath.StartsWith("user://", StringComparison.OrdinalIgnoreCase)
                    ? ProjectSettings.GlobalizePath(outPath)
                    : Path.GetFullPath(outPath);
                string? dir = Path.GetDirectoryName(resolved);
                if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
                File.WriteAllText(resolved, cfgJson);
                return new JsonObject
                {
                    ["ok"] = true,
                    ["path"] = resolved,
                    ["bytes"] = cfgJson.Length
                };
            },
            category: "euphoria",
            tags: new[] { "euphoria", "config", "save" },
            requiresApproval: true,
            threadSafe: false));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "euphoria_export_bvh_task",
            "Asynchronously export recorded Euphoria rig motion to a standard ZXY .bvh file (MRTR-approved, io.modelcontextprotocol/tasks).",
            new JsonObject
            {
                ["type"] = "object",
                ["properties"] = new JsonObject
                {
                    ["outputPath"] = Prop("string", "Target res://, user://, or absolute .bvh file path")
                },
                ["required"] = new JsonArray("outputPath")
            },
            args =>
            {
                string outPath = args["outputPath"]?.GetValue<string>() ?? "";
                if (string.IsNullOrWhiteSpace(outPath))
                    return new JsonObject { ["ok"] = false, ["error"] = "outputPath is required." };

                var recorder = ActiveHost?.GetBvhRecorder() ?? new EuphoriaBvhRecorder();
                if (taskManager == null)
                {
                    var (ok, path, bytes) = recorder.ExportToFile(outPath);
                    return new JsonObject
                    {
                        ["ok"] = ok,
                        ["path"] = path,
                        ["bytes"] = bytes,
                        ["frames"] = recorder.RecordedFrameCount
                    };
                }

                string bvhText = recorder.BuildBvhText();
                int frameCount = recorder.RecordedFrameCount;
                var job = new BvhExportJob(outPath, bvhText, frameCount);
                string taskId = taskManager.StartTask("euphoria_export_bvh", job).TaskId;
                return new JsonObject
                {
                    ["ok"] = true,
                    ["taskId"] = taskId,
                    ["status"] = "working",
                    ["frames"] = frameCount
                };
            },
            category: "euphoria",
            tags: new[] { "euphoria", "bvh", "export", "task" },
            requiresApproval: true,
            threadSafe: false));

        registry.RegisterResource(new AstraMcpResourceDefinition(
            "arch://euphoria/telemetry",
            "Euphoria Telemetry & Bone Rig",
            "Live Astra.Euphoria ABI mode, 21-body/20-joint rig status, and Astra.Animation bone rig metrics.",
            "application/json",
            () =>
            {
                var obj = new JsonObject
                {
                    ["ok"] = true,
                    ["euphoriaAbiMode"] = AstraEuphoriaNativeAbi.AbiMode,
                    ["euphoriaNativeVersion"] = AstraEuphoriaNativeAbi.NativeVersion,
                    ["animationAbiMode"] = AstraAnimationAbi.AbiMode,
                    ["animationAbiVersion"] = AstraAnimationAbi.Version,
                    ["hostBound"] = ActiveHost != null
                };
                if (ActiveHost != null)
                {
                    try { obj["status"] = JsonNode.Parse(ActiveHost.BuildStatusJson()); }
                    catch { }
                }
                return obj.ToJsonString();
            }));
    }

    private static void RegisterHostForwarder(
        AstraMcpToolRegistry registry,
        string name,
        string description,
        JsonObject props,
        string[] tags,
        Func<IAstraEuphoriaHost, JsonObject, string> invoke)
    {
        registry.RegisterTool(new AstraMcpToolDefinition(
            name,
            description,
            new JsonObject
            {
                ["type"] = "object",
                ["properties"] = props,
                ["required"] = new JsonArray()
            },
            args =>
            {
                if (ActiveHost == null)
                    return new JsonObject { ["ok"] = false, ["error"] = "No active IAstraEuphoriaHost bound." };
                return JsonNode.Parse(invoke(ActiveHost, args)) ?? new JsonObject();
            },
            category: "euphoria",
            tags: tags,
            threadSafe: false));
    }

    private static JsonObject Prop(string type, string desc) => new()
    {
        ["type"] = type,
        ["description"] = desc
    };

    private sealed class BvhExportJob : IAstraAsyncJob
    {
        private readonly string _outputPath;
        private readonly string _bvhText;
        private readonly int _frames;
        private string? _resolvedPath;
        private bool _done;
        private bool _cancelled;

        public BvhExportJob(string outputPath, string bvhText, int frames)
        {
            _outputPath = outputPath;
            _bvhText = bvhText;
            _frames = frames;
        }

        public string JobName => "euphoria_export_bvh";
        public float Progress01 => _done ? 1f : 0.25f;
        public string StatusMessage => _cancelled ? "Cancelled" : (_done ? "BVH exported" : "Writing BVH");

        public bool Step(float dt)
        {
            if (_cancelled || _done) return true;
            _resolvedPath = _outputPath.StartsWith("res://", StringComparison.OrdinalIgnoreCase) || _outputPath.StartsWith("user://", StringComparison.OrdinalIgnoreCase)
                ? ProjectSettings.GlobalizePath(_outputPath)
                : Path.GetFullPath(_outputPath);
            string? dir = Path.GetDirectoryName(_resolvedPath);
            if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
            File.WriteAllText(_resolvedPath, _bvhText);
            _done = true;
            return true;
        }

        public JsonNode BuildResult() => new JsonObject
        {
            ["ok"] = _done && !_cancelled,
            ["path"] = _resolvedPath ?? _outputPath,
            ["bytes"] = _bvhText.Length,
            ["frames"] = _frames
        };

        public void OnCancel() => _cancelled = true;
    }
}
