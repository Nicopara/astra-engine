#nullable enable
using System;
using System.Collections.Generic;
using System.IO;
using System.Numerics;
using System.Runtime.InteropServices;
using System.Text.Json;
using System.Text.Json.Serialization;
using Godot;
using Vector3 = System.Numerics.Vector3;
using Quaternion = System.Numerics.Quaternion;

namespace Astra.Animation;

[JsonConverter(typeof(JsonStringEnumConverter))]
public enum AstraAbpNodeKind
{
    OutputPose = 0,
    ClipPlayer = 1,
    BlendSpace1D = 2,
    BlendSpace2D = 3,
    SequenceEvaluator = 4,
    StateMachine = 5,
    BlendByBool = 6,
    LayeredBlendPerBone = 7,
    SaveCachedPose = 8,
    UseCachedPose = 9,
    MontageSlot = 10,
    TwoBoneIK = 11,
    PoseWarping3D = 12,
    SpringBoneChain = 13,
    TwistBone = 14,
    ActiveRagdoll = 15,
    TraversalKinematics = 16,
}

public sealed class AstraAbpParam
{
    public string Name { get; set; } = "";
    public string Type { get; set; } = "float"; // "float", "bool", "int"
    public double DefaultValue { get; set; }
}

public sealed class AstraAbpBlendSpacePoint
{
    public string ClipName { get; set; } = "";
    public float X { get; set; }
    public float Y { get; set; }
}

public sealed class AstraAbpState
{
    public string Id { get; set; } = "";
    public string Name { get; set; } = "";
    public string PoseNodeId { get; set; } = "";
    public float X { get; set; }
    public float Y { get; set; }
}

public sealed class AstraAbpTransition
{
    public string Id { get; set; } = "";
    public string FromStateId { get; set; } = "";
    public string ToStateId { get; set; } = "";
    public string ConditionExpr { get; set; } = "true";
    public float CrossfadeSec { get; set; } = 0.2f;
}

public sealed class AstraAbpStateMachine
{
    public string Id { get; set; } = "";
    public string Name { get; set; } = "LocomotionSM";
    public string EntryStateId { get; set; } = "";
    public List<AstraAbpState> States { get; set; } = new();
    public List<AstraAbpTransition> Transitions { get; set; } = new();
}

public sealed class AstraAbpNotifyEvent
{
    public string Name { get; set; } = "";
    public string ClipName { get; set; } = "";
    public float TimeSec { get; set; }
}

public sealed class AstraAbpNode
{
    public string Id { get; set; } = "";
    public AstraAbpNodeKind Kind { get; set; }
    public string Title { get; set; } = "";
    public float X { get; set; }
    public float Y { get; set; }
    public Dictionary<string, string> Props { get; set; } = new();
    public List<AstraAbpBlendSpacePoint> BlendPoints { get; set; } = new();
}

public sealed class AstraAbpConnection
{
    public string FromNodeId { get; set; } = "";
    public int FromPort { get; set; }
    public string ToNodeId { get; set; } = "";
    public int ToPort { get; set; }
}

public sealed class AstraAnimBlueprint
{
    private static readonly JsonSerializerOptions JsonOpts = new()
    {
        WriteIndented = true,
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
    };

    public string Name { get; set; } = "NewAnimBlueprint";
    public string SkeletonPath { get; set; } = "";
    public List<AstraAbpParam> Parameters { get; set; } = new();
    public List<AstraAbpNode> Nodes { get; set; } = new();
    public List<AstraAbpConnection> Connections { get; set; } = new();
    public List<AstraAbpStateMachine> StateMachines { get; set; } = new();
    public List<AstraAbpNotifyEvent> Notifies { get; set; } = new();

    public string ToJson() => JsonSerializer.Serialize(this, JsonOpts);

    public static AstraAnimBlueprint FromJson(string json)
        => JsonSerializer.Deserialize<AstraAnimBlueprint>(json, JsonOpts) ?? new AstraAnimBlueprint();

    public void SaveJson(string filePath)
    {
        string? dir = Path.GetDirectoryName(filePath);
        if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
        File.WriteAllText(filePath, ToJson());
    }

    public static AstraAnimBlueprint LoadJson(string filePath)
        => FromJson(File.ReadAllText(filePath));

    public static AstraAnimBlueprint CreateDefaultTemplate(string name = "PlayerLocomotionABP")
    {
        var abp = new AstraAnimBlueprint { Name = name };
        abp.Parameters.Add(new AstraAbpParam { Name = "speed", Type = "float", DefaultValue = 0.0 });
        abp.Parameters.Add(new AstraAbpParam { Name = "strafe", Type = "float", DefaultValue = 0.0 });
        abp.Parameters.Add(new AstraAbpParam { Name = "isGrounded", Type = "bool", DefaultValue = 1.0 });
        abp.Parameters.Add(new AstraAbpParam { Name = "isAiming", Type = "bool", DefaultValue = 0.0 });

        abp.Nodes.Add(new AstraAbpNode { Id = "sm_loco", Kind = AstraAbpNodeKind.StateMachine, Title = "LocomotionSM", X = 80, Y = 120, Props = { ["stateMachineId"] = "sm_main" } });
        abp.Nodes.Add(new AstraAbpNode { Id = "slot_upper", Kind = AstraAbpNodeKind.MontageSlot, Title = "UpperBodySlot", X = 380, Y = 120, Props = { ["slotName"] = "UpperBody" } });
        abp.Nodes.Add(new AstraAbpNode { Id = "warp_3d", Kind = AstraAbpNodeKind.PoseWarping3D, Title = "AstraPoseWarping3D", X = 680, Y = 120 });
        abp.Nodes.Add(new AstraAbpNode { Id = "active_ragdoll", Kind = AstraAbpNodeKind.ActiveRagdoll, Title = "ActiveRagdollBlend", X = 980, Y = 120 });
        abp.Nodes.Add(new AstraAbpNode { Id = "out_pose", Kind = AstraAbpNodeKind.OutputPose, Title = "OutputPose", X = 1280, Y = 120 });

        abp.Connections.Add(new AstraAbpConnection { FromNodeId = "sm_loco", FromPort = 0, ToNodeId = "slot_upper", ToPort = 0 });
        abp.Connections.Add(new AstraAbpConnection { FromNodeId = "slot_upper", FromPort = 0, ToNodeId = "warp_3d", ToPort = 0 });
        abp.Connections.Add(new AstraAbpConnection { FromNodeId = "warp_3d", FromPort = 0, ToNodeId = "active_ragdoll", ToPort = 0 });
        abp.Connections.Add(new AstraAbpConnection { FromNodeId = "active_ragdoll", FromPort = 0, ToNodeId = "out_pose", ToPort = 0 });

        var sm = new AstraAbpStateMachine
        {
            Id = "sm_main",
            Name = "LocomotionSM",
            EntryStateId = "st_idle",
            States =
            {
                new AstraAbpState { Id = "st_idle", Name = "Idle", X = 100, Y = 140 },
                new AstraAbpState { Id = "st_move", Name = "JogRun", X = 380, Y = 140 },
                new AstraAbpState { Id = "st_air", Name = "InAir", X = 240, Y = 320 },
            },
            Transitions =
            {
                new AstraAbpTransition { Id = "tr_idle_move", FromStateId = "st_idle", ToStateId = "st_move", ConditionExpr = "speed > 0.25 && isGrounded", CrossfadeSec = 0.18f },
                new AstraAbpTransition { Id = "tr_move_idle", FromStateId = "st_move", ToStateId = "st_idle", ConditionExpr = "speed <= 0.25 && isGrounded", CrossfadeSec = 0.22f },
                new AstraAbpTransition { Id = "tr_to_air", FromStateId = "st_move", ToStateId = "st_air", ConditionExpr = "!isGrounded", CrossfadeSec = 0.12f },
                new AstraAbpTransition { Id = "tr_land", FromStateId = "st_air", ToStateId = "st_idle", ConditionExpr = "isGrounded", CrossfadeSec = 0.15f },
            }
        };
        abp.StateMachines.Add(sm);
        return abp;
    }
}

[GlobalClass]
public partial class AstraAnimBlueprintAsset : Resource
{
    [Export] public string JsonFilePath { get; set; } = "";
    [Export(PropertyHint.MultilineText)] public string BlueprintJson { get; set; } = "";

    public AstraAnimBlueprint LoadBlueprint()
    {
        if (!string.IsNullOrWhiteSpace(BlueprintJson))
            return AstraAnimBlueprint.FromJson(BlueprintJson);
        if (!string.IsNullOrWhiteSpace(JsonFilePath) && File.Exists(JsonFilePath))
            return AstraAnimBlueprint.LoadJson(JsonFilePath);
        return AstraAnimBlueprint.CreateDefaultTemplate();
    }

    public void SaveBlueprint(AstraAnimBlueprint bp)
    {
        BlueprintJson = bp.ToJson();
        if (!string.IsNullOrWhiteSpace(JsonFilePath))
            bp.SaveJson(JsonFilePath);
    }
}

public static unsafe class AstraAnimGraphEvaluator
{
    private static readonly delegate* unmanaged[Cdecl]<Vector3*, Quaternion*, Vector3*, Quaternion*, float, int, Vector3*, Quaternion*, void> BlendPosesFn;
    private static readonly delegate* unmanaged[Cdecl]<Vector3*, Quaternion*, Vector3*, Quaternion*, float*, int, Vector3*, Quaternion*, void> LayeredBlendFn;
    private static readonly delegate* unmanaged[Cdecl]<float*, float*, int, float, float, float*, void> EvalBs2dFn;

    public static bool IsNativeAbpAvailable { get; }

    static AstraAnimGraphEvaluator()
    {
        nint exe = NativeLibrary.GetMainProgramHandle();
        if (exe == 0) return;

        if (NativeLibrary.TryGetExport(exe, "astra_animation_blend_poses", out nint b) &&
            NativeLibrary.TryGetExport(exe, "astra_animation_layered_blend_per_bone", out nint l) &&
            NativeLibrary.TryGetExport(exe, "astra_animation_eval_blendspace_2d", out nint bs))
        {
            BlendPosesFn = (delegate* unmanaged[Cdecl]<Vector3*, Quaternion*, Vector3*, Quaternion*, float, int, Vector3*, Quaternion*, void>)b;
            LayeredBlendFn = (delegate* unmanaged[Cdecl]<Vector3*, Quaternion*, Vector3*, Quaternion*, float*, int, Vector3*, Quaternion*, void>)l;
            EvalBs2dFn = (delegate* unmanaged[Cdecl]<float*, float*, int, float, float, float*, void>)bs;
            IsNativeAbpAvailable = true;
        }
    }

    public static void BlendPoses(
        ReadOnlySpan<Vector3> posA, ReadOnlySpan<Quaternion> rotA,
        ReadOnlySpan<Vector3> posB, ReadOnlySpan<Quaternion> rotB,
        float alpha, Span<Vector3> outPos, Span<Quaternion> outRot)
    {
        int n = Math.Min(posA.Length, Math.Min(posB.Length, outPos.Length));
        if (n <= 0) return;
        if (IsNativeAbpAvailable)
        {
            fixed (Vector3* pa = posA, pb = posB, po = outPos)
            fixed (Quaternion* ra = rotA, rb = rotB, ro = outRot)
            {
                BlendPosesFn(pa, ra, pb, rb, alpha, n, po, ro);
            }
            return;
        }

        BlendPosesManaged(posA, rotA, posB, rotB, alpha, outPos, outRot, n);
    }

    /// <summary>Managed reference implementation used when the native entry point is unavailable.</summary>
    internal static void BlendPosesManaged(
        ReadOnlySpan<Vector3> posA, ReadOnlySpan<Quaternion> rotA,
        ReadOnlySpan<Vector3> posB, ReadOnlySpan<Quaternion> rotB,
        float alpha, Span<Vector3> outPos, Span<Quaternion> outRot, int n)
    {
        float t = Math.Clamp(alpha, 0f, 1f);
        for (int i = 0; i < n; i++)
        {
            outPos[i] = Vector3.Lerp(posA[i], posB[i], t);
            // Mirror the native NLERP (normalize, sign-flip on negative dot,
            // linear blend, renormalize) so the fallback matches
            // astra_animation_blend_poses bit-for-bit.
            Quaternion a = Quaternion.Normalize(rotA[i]);
            Quaternion b = Quaternion.Normalize(rotB[i]);
            float dot = a.X * b.X + a.Y * b.Y + a.Z * b.Z + a.W * b.W;
            if (dot < 0f) b = new Quaternion(-b.X, -b.Y, -b.Z, -b.W);
            outRot[i] = Quaternion.Normalize(new Quaternion(
                a.X + (b.X - a.X) * t,
                a.Y + (b.Y - a.Y) * t,
                a.Z + (b.Z - a.Z) * t,
                a.W + (b.W - a.W) * t));
        }
    }

    public static void EvalBlendSpace2D(ReadOnlySpan<float> sx, ReadOnlySpan<float> sy, float tx, float ty, Span<float> outWeights)
    {
        int n = Math.Min(sx.Length, Math.Min(sy.Length, outWeights.Length));
        if (n <= 0) return;
        if (IsNativeAbpAvailable)
        {
            fixed (float* px = sx, py = sy, pw = outWeights)
            {
                EvalBs2dFn(px, py, n, tx, ty, pw);
            }
            return;
        }

        EvalBlendSpace2DManaged(sx, sy, tx, ty, outWeights, n);
    }

    /// <summary>Managed reference implementation used when the native entry point is unavailable.</summary>
    internal static void EvalBlendSpace2DManaged(ReadOnlySpan<float> sx, ReadOnlySpan<float> sy, float tx, float ty, Span<float> outWeights, int n)
    {
        float sum = 0f;
        for (int i = 0; i < n; i++)
        {
            float dx = sx[i] - tx, dy = sy[i] - ty;
            float d2 = dx * dx + dy * dy;
            if (d2 < 1e-6f) { outWeights.Clear(); outWeights[i] = 1f; return; }
            float w = 1f / (d2 + 1e-4f);
            outWeights[i] = w;
            sum += w;
        }
        if (sum > 1e-6f)
            for (int i = 0; i < n; i++) outWeights[i] /= sum;
    }

    public static bool EvalCondition(string expr, IReadOnlyDictionary<string, double> parameters)
    {
        if (string.IsNullOrWhiteSpace(expr) || expr == "true") return true;
        if (expr == "false") return false;

        string[] andParts = expr.Split("&&", StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries);
        foreach (string raw in andParts)
        {
            string part = raw.Trim();
            if (part.StartsWith("!", StringComparison.Ordinal))
            {
                string key = part.Substring(1).Trim();
                if ((parameters.TryGetValue(key, out double v) ? v : 0.0) > 0.5) return false;
                continue;
            }
            string[] ops = [">=", "<=", "==", "!=", ">", "<"];
            string? matchedOp = null;
            foreach (string op in ops)
            {
                if (part.Contains(op, StringComparison.Ordinal)) { matchedOp = op; break; }
            }
            if (matchedOp == null)
            {
                if ((parameters.TryGetValue(part, out double v) ? v : 0.0) <= 0.5) return false;
                continue;
            }
            string[] lr = part.Split(matchedOp, 2, StringSplitOptions.TrimEntries);
            double lhs = parameters.TryGetValue(lr[0], out double lv) ? lv : 0.0;
            // Literal numbers are written with a decimal point whatever the machine culture is.
            if (!double.TryParse(lr[1], System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out double rhs))
                rhs = parameters.TryGetValue(lr[1], out double rv) ? rv : 0.0;

            bool ok = matchedOp switch
            {
                ">=" => lhs >= rhs,
                "<=" => lhs <= rhs,
                "==" => Math.Abs(lhs - rhs) < 1e-4,
                "!=" => Math.Abs(lhs - rhs) >= 1e-4,
                ">" => lhs > rhs,
                "<" => lhs < rhs,
                _ => false,
            };
            if (!ok) return false;
        }
        return true;
    }
}

public sealed class AstraAbpRuntimeInstance
{
    public AstraAnimBlueprint Blueprint { get; }
    public Dictionary<string, double> Parameters { get; } = new(StringComparer.Ordinal);
    public Dictionary<string, string> ActiveStates { get; } = new(StringComparer.Ordinal);
    public string? ActiveMontageSlot { get; private set; }
    public float ActiveMontageTimeLeft { get; private set; }

    public AstraAbpRuntimeInstance(AstraAnimBlueprint blueprint)
    {
        Blueprint = blueprint;
        foreach (var p in blueprint.Parameters)
            Parameters[p.Name] = p.DefaultValue;
        foreach (var sm in blueprint.StateMachines)
            ActiveStates[sm.Id] = HasState(sm, sm.EntryStateId) ? sm.EntryStateId : FirstStateId(sm);
    }

    // A state machine can only be in, or enter, a state that it owns. Without this a
    // mistyped entry or target id leaves the machine in a state no transition can match.
    private static bool HasState(AstraAbpStateMachine machine, string id)
        => !string.IsNullOrEmpty(id) && machine.States is not null && machine.States.Exists(state => state.Id == id);

    private static string FirstStateId(AstraAbpStateMachine machine)
        => machine.States is { Count: > 0 } ? machine.States[0].Id : string.Empty;

    public void SetParam(string name, double value) => Parameters[name] = value;

    public void TriggerMontageSlot(string slotName, float durationSec = 0.6f)
    {
        ActiveMontageSlot = slotName;
        ActiveMontageTimeLeft = MathF.Max(0.05f, durationSec);
    }

    public void Step(float dt)
    {
        if (ActiveMontageTimeLeft > 0f)
        {
            ActiveMontageTimeLeft -= dt;
            if (ActiveMontageTimeLeft <= 0f) ActiveMontageSlot = null;
        }

        foreach (var sm in Blueprint.StateMachines)
        {
            if (!ActiveStates.TryGetValue(sm.Id, out string? cur)) continue;
            foreach (var tr in sm.Transitions)
            {
                if (tr.FromStateId == cur && HasState(sm, tr.ToStateId) && AstraAnimGraphEvaluator.EvalCondition(tr.ConditionExpr, Parameters))
                {
                    ActiveStates[sm.Id] = tr.ToStateId;
                    break;
                }
            }
        }
    }
}
