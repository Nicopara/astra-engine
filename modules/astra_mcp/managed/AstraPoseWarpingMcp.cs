#nullable enable
using System;
using System.Text.Json.Nodes;
using Godot;

namespace Astra.Mcp;

public static class AstraPoseWarpingMcp
{
    private const int MaxModifiers = 32;
    private const int MaxBones = 32;
    private const int MaxPathLength = 1024;
    private static readonly StringName ModifierClass = "AstraPoseWarping3D";

    public static void Register(AstraMcpToolRegistry registry, Func<Node?> sceneRoot)
    {
        ArgumentNullException.ThrowIfNull(registry);
        ArgumentNullException.ThrowIfNull(sceneRoot);

        registry.RegisterTool(new AstraMcpToolDefinition(
            "animation_get_pose_warping",
            "Inspect AstraPoseWarping3D settings and planted-foot locks in the active scene. "
                + "Omit nodePath to list modifiers, or pass a scene-relative path to inspect one modifier.",
            new JsonObject
            {
                ["type"] = "object",
                ["properties"] = new JsonObject
                {
                    ["nodePath"] = new JsonObject { ["type"] = "string", ["minLength"] = 1, ["maxLength"] = MaxPathLength },
                },
                ["additionalProperties"] = false,
            },
            args => Inspect(sceneRoot(), args),
            category: "animation",
            tags: new[] { "animation", "pose", "warping", "ik", "telemetry" }));
    }

    private static JsonObject Inspect(Node? root, JsonObject args)
    {
        if (!GodotObject.IsInstanceValid(root) || !root!.IsInsideTree())
            return Error("No active scene to inspect.");

        var modifiers = new JsonArray();
        bool truncated = false;
        if (args.TryGetPropertyValue("nodePath", out JsonNode? value))
        {
            if (value is not JsonValue json || !json.TryGetValue<string>(out string? path)
                || string.IsNullOrWhiteSpace(path) || path.Length > MaxPathLength
                || path[0] is '/' or '%' || path.Contains(':')
                || Array.IndexOf(path.Split('/'), "..") >= 0)
                return Error("nodePath must be relative to the active scene root.");

            using var nodePath = new NodePath(path);
            if (root.GetNodeOrNull(nodePath) is not AstraPoseWarping3D modifier
                || (modifier != root && !root.IsAncestorOf(modifier)))
                return Error("AstraPoseWarping3D modifier not found at that scene path.");

            modifiers.Add(Snapshot(root, modifier));
        }
        else
        {
            if (root is AstraPoseWarping3D rootModifier)
                modifiers.Add(Snapshot(root, rootModifier));

            foreach (Node child in root.FindChildren("*", ModifierClass, recursive: true, owned: false))
            {
                if (modifiers.Count == MaxModifiers)
                {
                    truncated = true;
                    break;
                }
                modifiers.Add(Snapshot(root, (AstraPoseWarping3D)child));
            }
        }

        return new JsonObject { ["ok"] = true, ["modifiers"] = modifiers, ["truncated"] = truncated };
    }

    private static JsonObject Snapshot(Node root, AstraPoseWarping3D modifier)
    {
        var spineBones = new JsonArray();
        var legs = new JsonArray();
        string[] spine = modifier.SpineBones;
        int legCount = modifier.SettingCount;
        for (int i = 0; i < spine.Length && i < MaxBones; i++)
            spineBones.Add(spine[i]);
        for (int i = 0; i < legCount && i < MaxBones; i++)
        {
            legs.Add(new JsonObject
            {
                ["index"] = i,
                ["rootBone"] = modifier.GetRootBoneName(i),
                ["middleBone"] = modifier.GetMiddleBoneName(i),
                ["endBone"] = modifier.GetEndBoneName(i),
                ["footLocked"] = modifier.IsFootLocked(i),
            });
        }

        using NodePath relativePath = root.GetPathTo(modifier);
        return new JsonObject
        {
            ["nodePath"] = relativePath.ToString(),
            ["active"] = modifier.Active,
            ["influence"] = modifier.Influence,
            ["pelvisBone"] = modifier.PelvisBone.ToString(),
            ["spineBones"] = spineBones,
            ["maxYawRadians"] = modifier.MaxYaw,
            ["turnSpeed"] = modifier.TurnSpeed,
            ["groundAdaptation"] = modifier.GroundAdaptation,
            ["footLocking"] = modifier.FootLocking,
            ["groundMask"] = modifier.GroundMask,
            ["footHeight"] = modifier.FootHeight,
            ["legCount"] = legCount,
            ["legs"] = legs,
            ["truncated"] = spine.Length > MaxBones || legCount > MaxBones,
        };
    }

    private static JsonObject Error(string message) => new() { ["ok"] = false, ["error"] = message };
}
