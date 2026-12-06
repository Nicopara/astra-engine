#nullable enable
using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.CompilerServices;
using System.Text.Json.Nodes;
using Astra.Mcp;

namespace Astra.Animation;

public interface IAstraAbpEditorBridge
{
    void OnBlueprintMutated(AstraAnimBlueprint blueprint);
}

public static class AstraAbpMcp
{
    private static bool _hooked;
    public static AstraAnimBlueprint? ActiveBlueprint { get; set; }
    public static AstraAbpRuntimeInstance? ActiveRuntime { get; set; }
    public static IAstraAbpEditorBridge? EditorBridge { get; set; }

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

    private static AstraAnimBlueprint EnsureBp()
    {
        if (ActiveBlueprint == null)
        {
            ActiveBlueprint = AstraAnimBlueprint.CreateDefaultTemplate();
            ActiveRuntime = new AstraAbpRuntimeInstance(ActiveBlueprint);
        }
        ActiveRuntime ??= new AstraAbpRuntimeInstance(ActiveBlueprint);
        return ActiveBlueprint;
    }

    private static void NotifyMutated(AstraAnimBlueprint bp)
    {
        ActiveRuntime = new AstraAbpRuntimeInstance(bp);
        EditorBridge?.OnBlueprintMutated(bp);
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
            "abp_create_graph",
            "Create a new Animation Blueprint (.abp.json) graph from template or blank.",
            Schema(new JsonObject
            {
                ["name"] = new JsonObject { ["type"] = "string" },
                ["blank"] = new JsonObject { ["type"] = "boolean" },
            }, "name"),
            args =>
            {
                string name = args?["name"]?.GetValue<string>() ?? "NewAnimBlueprint";
                bool blank = args?["blank"]?.GetValue<bool>() ?? false;
                var bp = blank ? new AstraAnimBlueprint { Name = name } : AstraAnimBlueprint.CreateDefaultTemplate(name);
                ActiveBlueprint = bp;
                NotifyMutated(bp);
                return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true, ["name"] = bp.Name, ["nodeCount"] = bp.Nodes.Count });
            },
            category: "abp",
            tags: new[] { "abp", "animation", "blueprint", "create" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "abp_load_graph",
            "Load an Animation Blueprint from a .abp.json file path.",
            Schema(new JsonObject { ["path"] = new JsonObject { ["type"] = "string" } }, "path"),
            args =>
            {
                string path = args?["path"]?.GetValue<string>() ?? "";
                if (!File.Exists(path))
                    return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = false, ["error"] = "File not found." });
                var bp = AstraAnimBlueprint.LoadJson(path);
                ActiveBlueprint = bp;
                NotifyMutated(bp);
                return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true, ["name"] = bp.Name, ["nodeCount"] = bp.Nodes.Count });
            },
            category: "abp",
            tags: new[] { "abp", "load", "json" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "abp_save_graph",
            "Save the active Animation Blueprint to a .abp.json file path.",
            Schema(new JsonObject { ["path"] = new JsonObject { ["type"] = "string" } }, "path"),
            args =>
            {
                var bp = EnsureBp();
                string path = args?["path"]?.GetValue<string>() ?? "";
                bp.SaveJson(path);
                return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true, ["path"] = path, ["nodeCount"] = bp.Nodes.Count });
            },
            category: "abp",
            tags: new[] { "abp", "save", "json" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "abp_get_graph",
            "Return the full active Animation Blueprint AST as JSON.",
            Schema(new JsonObject()),
            _ =>
            {
                var bp = EnsureBp();
                return AstraMcpToolResult.Complete(JsonNode.Parse(bp.ToJson()) ?? new JsonObject());
            },
            category: "abp",
            tags: new[] { "abp", "inspect", "json" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "abp_add_node",
            "Add a node (ClipPlayer, BlendSpace1D, BlendSpace2D, StateMachine, LayeredBlendPerBone, MontageSlot, TwoBoneIK, PoseWarping3D, EuphoriaActiveRagdoll, etc.) to the active ABP.",
            Schema(new JsonObject
            {
                ["id"] = new JsonObject { ["type"] = "string" },
                ["kind"] = new JsonObject { ["type"] = "string" },
                ["title"] = new JsonObject { ["type"] = "string" },
                ["x"] = new JsonObject { ["type"] = "number" },
                ["y"] = new JsonObject { ["type"] = "number" },
            }, "id", "kind"),
            args =>
            {
                var bp = EnsureBp();
                string id = args?["id"]?.GetValue<string>() ?? Guid.NewGuid().ToString("N")[..8];
                string kindStr = args?["kind"]?.GetValue<string>() ?? "ClipPlayer";
                if (!Enum.TryParse<AstraAbpNodeKind>(kindStr, ignoreCase: true, out var kind))
                    kind = AstraAbpNodeKind.ClipPlayer;
                bp.Nodes.RemoveAll(n => n.Id == id);
                bp.Nodes.Add(new AstraAbpNode
                {
                    Id = id,
                    Kind = kind,
                    Title = args?["title"]?.GetValue<string>() ?? kind.ToString(),
                    X = args?["x"]?.GetValue<float>() ?? 200f,
                    Y = args?["y"]?.GetValue<float>() ?? 200f,
                });
                NotifyMutated(bp);
                return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true, ["id"] = id, ["kind"] = kind.ToString() });
            },
            category: "abp",
            tags: new[] { "abp", "node", "add" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "abp_remove_node",
            "Remove a node and its connections from the active ABP.",
            Schema(new JsonObject { ["id"] = new JsonObject { ["type"] = "string" } }, "id"),
            args =>
            {
                var bp = EnsureBp();
                string id = args?["id"]?.GetValue<string>() ?? "";
                int removed = bp.Nodes.RemoveAll(n => n.Id == id);
                bp.Connections.RemoveAll(c => c.FromNodeId == id || c.ToNodeId == id);
                NotifyMutated(bp);
                return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = removed > 0, ["removed"] = removed });
            },
            category: "abp",
            tags: new[] { "abp", "node", "remove" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "abp_set_node_prop",
            "Set a property key/value on an ABP node.",
            Schema(new JsonObject
            {
                ["nodeId"] = new JsonObject { ["type"] = "string" },
                ["key"] = new JsonObject { ["type"] = "string" },
                ["value"] = new JsonObject { ["type"] = "string" },
            }, "nodeId", "key", "value"),
            args =>
            {
                var bp = EnsureBp();
                string nodeId = args?["nodeId"]?.GetValue<string>() ?? "";
                var node = bp.Nodes.Find(n => n.Id == nodeId);
                if (node == null) return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = false, ["error"] = "Node not found." });
                node.Props[args?["key"]?.GetValue<string>() ?? ""] = args?["value"]?.GetValue<string>() ?? "";
                NotifyMutated(bp);
                return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true });
            },
            category: "abp",
            tags: new[] { "abp", "node", "property" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "abp_connect_pins",
            "Connect two ABP nodes (fromNodeId:fromPort -> toNodeId:toPort).",
            Schema(new JsonObject
            {
                ["fromNodeId"] = new JsonObject { ["type"] = "string" },
                ["fromPort"] = new JsonObject { ["type"] = "integer" },
                ["toNodeId"] = new JsonObject { ["type"] = "string" },
                ["toPort"] = new JsonObject { ["type"] = "integer" },
            }, "fromNodeId", "toNodeId"),
            args =>
            {
                var bp = EnsureBp();
                string f = args?["fromNodeId"]?.GetValue<string>() ?? "";
                string t = args?["toNodeId"]?.GetValue<string>() ?? "";
                int fp = args?["fromPort"]?.GetValue<int>() ?? 0;
                int tp = args?["toPort"]?.GetValue<int>() ?? 0;
                bp.Connections.Add(new AstraAbpConnection { FromNodeId = f, FromPort = fp, ToNodeId = t, ToPort = tp });
                NotifyMutated(bp);
                return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true });
            },
            category: "abp",
            tags: new[] { "abp", "connect", "pins" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "abp_add_state",
            "Add a state to an ABP StateMachine.",
            Schema(new JsonObject
            {
                ["stateMachineId"] = new JsonObject { ["type"] = "string" },
                ["stateId"] = new JsonObject { ["type"] = "string" },
                ["name"] = new JsonObject { ["type"] = "string" },
            }, "stateMachineId", "stateId", "name"),
            args =>
            {
                var bp = EnsureBp();
                string smId = args?["stateMachineId"]?.GetValue<string>() ?? "";
                var sm = bp.StateMachines.Find(s => s.Id == smId);
                if (sm == null)
                {
                    sm = new AstraAbpStateMachine { Id = smId, Name = smId, EntryStateId = args?["stateId"]?.GetValue<string>() ?? "" };
                    bp.StateMachines.Add(sm);
                }
                sm.States.Add(new AstraAbpState
                {
                    Id = args?["stateId"]?.GetValue<string>() ?? "",
                    Name = args?["name"]?.GetValue<string>() ?? "",
                });
                NotifyMutated(bp);
                return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true, ["stateCount"] = sm.States.Count });
            },
            category: "abp",
            tags: new[] { "abp", "statemachine", "state" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "abp_add_transition",
            "Add a transition rule between two states in an ABP StateMachine.",
            Schema(new JsonObject
            {
                ["stateMachineId"] = new JsonObject { ["type"] = "string" },
                ["fromStateId"] = new JsonObject { ["type"] = "string" },
                ["toStateId"] = new JsonObject { ["type"] = "string" },
                ["conditionExpr"] = new JsonObject { ["type"] = "string" },
                ["crossfadeSec"] = new JsonObject { ["type"] = "number" },
            }, "stateMachineId", "fromStateId", "toStateId", "conditionExpr"),
            args =>
            {
                var bp = EnsureBp();
                var sm = bp.StateMachines.Find(s => s.Id == (args?["stateMachineId"]?.GetValue<string>() ?? ""));
                if (sm == null) return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = false, ["error"] = "StateMachine not found." });
                sm.Transitions.Add(new AstraAbpTransition
                {
                    Id = Guid.NewGuid().ToString("N")[..8],
                    FromStateId = args?["fromStateId"]?.GetValue<string>() ?? "",
                    ToStateId = args?["toStateId"]?.GetValue<string>() ?? "",
                    ConditionExpr = args?["conditionExpr"]?.GetValue<string>() ?? "true",
                    CrossfadeSec = args?["crossfadeSec"]?.GetValue<float>() ?? 0.2f,
                });
                NotifyMutated(bp);
                return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true, ["transitionCount"] = sm.Transitions.Count });
            },
            category: "abp",
            tags: new[] { "abp", "statemachine", "transition" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "abp_set_blendspace_point",
            "Add or update a sample point in a BlendSpace1D/2D node.",
            Schema(new JsonObject
            {
                ["nodeId"] = new JsonObject { ["type"] = "string" },
                ["clipName"] = new JsonObject { ["type"] = "string" },
                ["x"] = new JsonObject { ["type"] = "number" },
                ["y"] = new JsonObject { ["type"] = "number" },
            }, "nodeId", "clipName", "x"),
            args =>
            {
                var bp = EnsureBp();
                var node = bp.Nodes.Find(n => n.Id == (args?["nodeId"]?.GetValue<string>() ?? ""));
                if (node == null) return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = false, ["error"] = "Node not found." });
                node.BlendPoints.Add(new AstraAbpBlendSpacePoint
                {
                    ClipName = args?["clipName"]?.GetValue<string>() ?? "",
                    X = args?["x"]?.GetValue<float>() ?? 0f,
                    Y = args?["y"]?.GetValue<float>() ?? 0f,
                });
                NotifyMutated(bp);
                return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true, ["pointCount"] = node.BlendPoints.Count });
            },
            category: "abp",
            tags: new[] { "abp", "blendspace" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "abp_set_param",
            "Set a live runtime parameter on the active ABP instance and step transitions.",
            Schema(new JsonObject
            {
                ["name"] = new JsonObject { ["type"] = "string" },
                ["value"] = new JsonObject { ["type"] = "number" },
            }, "name", "value"),
            args =>
            {
                EnsureBp();
                string name = args?["name"]?.GetValue<string>() ?? "";
                double val = args?["value"]?.GetValue<double>() ?? 0.0;
                ActiveRuntime!.SetParam(name, val);
                ActiveRuntime.Step(0.016f);
                return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true, ["name"] = name, ["value"] = val });
            },
            category: "abp",
            tags: new[] { "abp", "param", "runtime" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "abp_trigger_montage_slot",
            "Trigger a MontageSlot override on the active ABP runtime.",
            Schema(new JsonObject
            {
                ["slotName"] = new JsonObject { ["type"] = "string" },
                ["durationSec"] = new JsonObject { ["type"] = "number" },
            }, "slotName"),
            args =>
            {
                EnsureBp();
                string slot = args?["slotName"]?.GetValue<string>() ?? "UpperBody";
                float dur = args?["durationSec"]?.GetValue<float>() ?? 0.6f;
                ActiveRuntime!.TriggerMontageSlot(slot, dur);
                return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true, ["slotName"] = slot });
            },
            category: "abp",
            tags: new[] { "abp", "montage", "slot" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "abp_get_telemetry",
            "Read live ABP runtime telemetry (active states, montage slot, native ABI availability, parameters).",
            Schema(new JsonObject()),
            _ =>
            {
                var bp = EnsureBp();
                var statesObj = new JsonObject();
                foreach (var kv in ActiveRuntime!.ActiveStates) statesObj[kv.Key] = kv.Value;
                return AstraMcpToolResult.Complete(new JsonObject
                {
                    ["ok"] = true,
                    ["blueprintName"] = bp.Name,
                    ["nodeCount"] = bp.Nodes.Count,
                    ["nativeAbpAvailable"] = AstraAnimGraphEvaluator.IsNativeAbpAvailable,
                    ["activeMontageSlot"] = ActiveRuntime.ActiveMontageSlot,
                    ["activeStates"] = statesObj,
                });
            },
            category: "abp",
            tags: new[] { "abp", "telemetry" }
        ));
    }
}
