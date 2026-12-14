using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;
using System.Threading.Tasks;
using Astra.Animation;
using Godot;
using Numerics = System.Numerics;

namespace Astra.Animation.Tests;

// Checks for the active ragdoll: the actuator math against fixed numbers, and a
// headless scene where a ragdoll has to stand, take a push and stay cheap.
public sealed partial class ActiveRagdollTests : Node
{
    private const float StandingHeight = 0.98f;
    private const int Pelvis = 0;
    private const int Chest = 2;

    private readonly List<(string Name, Func<Task> Run)> _checks = new();
    private int _failures;

    public override async void _Ready()
    {
        // Keep the machine usable while this runs: low priority, and never hold the mouse.
        try
        {
            Process.GetCurrentProcess().PriorityClass = ProcessPriorityClass.BelowNormal;
        }
        catch (Exception)
        {
            // Priority is best effort; the checks do not depend on it.
        }

        Input.SetMouseMode(Input.MouseModeEnum.Visible);
        GD.Print($"ASTRA_INFO display server: {DisplayServer.GetName()}, mouse mode: {Input.GetMouseMode()}");

        _checks.Add(("active ragdoll ABI is available", CheckAbiIsAvailable));
        _checks.Add(("link bodies answer raycasts", CheckLinkBodiesAnswerRaycasts));
        _checks.Add(("spawn turns the ragdoll to its orientation", CheckSpawnFacesOrientation));
        _checks.Add(("teleport moves the whole ragdoll", CheckTeleportMovesRagdoll));
        _checks.Add(("actuate drives a joint toward its command with scaled gains", CheckActuateDrivesTowardCommand));
        _checks.Add(("actuate brakes a joint that moves into its limit", CheckActuateBrakesNearLimit));
        _checks.Add(("stabilize holds a low pelvis up and damps its drift", CheckStabilizeHoldsHeight));
        _checks.Add(("stabilize turns a tilted torso upright", CheckStabilizeRightsTorso));
        _checks.Add(("ragdoll joints follow their commands", CheckJointsFollowCommands));
        _checks.Add(("an impulse moves the link it is applied to", CheckImpulseMovesLink));
        _checks.Add(("ragdoll stands for two seconds", () => CheckStands(120)));
        _checks.Add(("ragdoll recovers from a push", CheckRecovers));
        _checks.Add(("ragdoll stays on its feet through a hard shove", () => CheckStaysUpThroughShove(150)));
        _checks.Add(("ragdoll falls and stays down when the game makes it fall", CheckFallsWhenTheGameSaysSo));
        _checks.Add(("ragdoll step stays within its cost budget", CheckCost));
        _checks.Add(("diagnostic: fall variants", DiagnoseFall));

        foreach ((string name, Func<Task> run) in _checks)
        {
            try
            {
                await run();
                GD.Print($"ASTRA_TEST {name}: PASS");
            }
            catch (Exception error)
            {
                _failures++;
                GD.Print($"ASTRA_TEST {name}: FAIL ({error.Message})");
            }
        }

        GD.Print($"ASTRA_TEST failures={_failures}");
        GetTree().Quit(_failures == 0 ? 0 : 1);
    }

    private static Task CheckAbiIsAvailable()
    {
        Expect(AstraActiveRagdollAbi.IsAvailable, AstraActiveRagdollAbi.UnavailableReason);
        return Task.CompletedTask;
    }

    private static Task CheckActuateDrivesTowardCommand()
    {
        var joint = new AstraRagdollJoint(stiffness: 900, damping: 90, torqueLimit: 300,
            lowerLimit: new Numerics.Vector3(-0.5f), upperLimit: new Numerics.Vector3(0.5f));
        var target = Numerics.Quaternion.CreateFromAxisAngle(Numerics.Vector3.UnitX, 0.4f);
        var command = new AstraRagdollJointCommand(target, stiffnessScale: 0.5f, dampingScale: 2f);

        var drives = new AstraRagdollDrive[1];
        var brakes = new float[3];
        AstraActiveRagdollAbi.Actuate(
            new[] { joint }, new[] { 7 }, new[] { AstraRagdollJointState.Rest }, new[] { command }, drives, brakes);

        Expect(drives[0].Joint == 7, $"drive targets joint {drives[0].Joint}, expected 7");
        Expect(drives[0].Enabled != 0, "drive is disabled");
        Near(drives[0].TargetRotation, target, "drive target");
        Expect(Math.Abs(drives[0].Stiffness - 450) < 0.01f, $"stiffness {drives[0].Stiffness}, expected 450");
        Expect(Math.Abs(drives[0].Damping - 180) < 0.01f, $"damping {drives[0].Damping}, expected 180");
        Expect(Math.Abs(drives[0].TorqueLimit - 300) < 0.01f, $"torque limit {drives[0].TorqueLimit}, expected 300");
        return Task.CompletedTask;
    }

    private static Task CheckActuateBrakesNearLimit()
    {
        var joint = new AstraRagdollJoint(stiffness: 900, damping: 90, torqueLimit: 300,
            lowerLimit: new Numerics.Vector3(-0.5f, -0.2f, -0.5f), upperLimit: new Numerics.Vector3(0.5f, 0.2f, 0.5f));
        var turned = new AstraRagdollJointState(
            Numerics.Quaternion.CreateFromAxisAngle(Numerics.Vector3.UnitY, 0.15f), Numerics.Vector3.Zero);

        var drives = new AstraRagdollDrive[1];
        var brakes = new float[3];
        // Moving toward the 0.2 rad upper limit at 3 rad/s: the brake has to push back about Y.
        AstraActiveRagdollAbi.Actuate(new[] { joint }, new[] { 1 },
            new[] { turned with { AngularVelocity = new Numerics.Vector3(0, 3, 0) } },
            new[] { AstraRagdollJointCommand.Hold }, drives, brakes);
        Expect(brakes[1] < -1f, $"brake torque {brakes[1]} N.m about Y, expected a negative value");
        Expect(Math.Abs(brakes[0]) < 0.01f && Math.Abs(brakes[2]) < 0.01f, "brake torque leaks into the other axes");

        // Moving away from the limit: no brake.
        AstraActiveRagdollAbi.Actuate(new[] { joint }, new[] { 1 },
            new[] { turned with { AngularVelocity = new Numerics.Vector3(0, -3, 0) } },
            new[] { AstraRagdollJointCommand.Hold }, drives, brakes);
        Expect(brakes.Length == 3 && Math.Abs(brakes[1]) < 0.01f, $"brake torque {brakes[1]} N.m away from the limit, expected 0");
        return Task.CompletedTask;
    }

    private static Task CheckStabilizeHoldsHeight()
    {
        AstraRagdollBalance balance = AstraRagdollBalance.Standing with { RestHeight = 0.98f };

        // A pelvis 5 cm low and drifting sideways at 1 m/s, on an upright body.
        AstraActiveRagdollAbi.Stabilize(balance, new AstraRagdollBalanceState { Position = new Numerics.Vector3(0, balance.RestHeight - 0.05f, 0), LinearVelocity = new Numerics.Vector3(1, 0, 0) },
            out Numerics.Vector3 force, out Numerics.Vector3 torque);
        Near(force.Y, balance.HeightStiffness * 0.05f, "upward force from a 5 cm sag, newtons");
        Near(force.X, -balance.HorizontalDamping, "force against a 1 m/s sideways drift, newtons");
        Near(force.Z, 0f, "forward force on a body that does not drift, newtons");
        Near(torque.Length(), 0f, "torque on an upright torso, newton metres");

        // Above its rest height the body gets no support at all, so it can still jump and fall.
        AstraActiveRagdollAbi.Stabilize(balance, new AstraRagdollBalanceState { Position = new Numerics.Vector3(0, 1.08f, 0), LinearVelocity = new Numerics.Vector3(1, 0, 0) },
            out force, out _);
        Near(force.Length(), 0f, "force on a pelvis above its rest height, newtons");
        return Task.CompletedTask;
    }

    private static Task CheckStabilizeRightsTorso()
    {
        AstraRagdollBalance balance = AstraRagdollBalance.Standing;
        var tipped = new AstraRagdollBalanceState { TorsoRotation = Numerics.Quaternion.CreateFromAxisAngle(Numerics.Vector3.UnitX, 0.2f) };

        // Tipped 0.2 rad: the torque turns it back about the axis that brings its up vector to vertical.
        AstraActiveRagdollAbi.Stabilize(balance, tipped, out _, out Numerics.Vector3 torque);
        float expected = balance.UprightStiffness * MathF.Sin(0.2f);
        Near(MathF.Abs(torque.X), expected, "torque that rights a torso tipped by 0.2 rad, newton metres");
        Expect(torque.X < 0f, $"the torque points the wrong way ({torque.X:F1} N.m about X)");
        Near(torque.Y, 0f, "torque about Y on a torso tipped about X, newton metres");
        Near(torque.Z, 0f, "torque about Z on a torso tipped about X, newton metres");

        // Tumbling about a horizontal axis adds damping against the tumble.
        AstraActiveRagdollAbi.Stabilize(balance, tipped with { TorsoAngularVelocity = new Numerics.Vector3(0, 0, 2) }, out _, out torque);
        Near(torque.Z, -balance.UprightDamping * 2, "torque against a tumble, newton metres");

        // A character lying on the ground gets nothing: standing up is the game's job, not the balance pass's.
        var fallen = new AstraRagdollBalanceState
        {
            Position = new Numerics.Vector3(0, 0.13f, 0),
            TorsoRotation = Numerics.Quaternion.CreateFromAxisAngle(Numerics.Vector3.UnitX, MathF.PI / 2),
        };
        AstraActiveRagdollAbi.Stabilize(balance, fallen, out Numerics.Vector3 fallenForce, out Numerics.Vector3 fallenTorque);
        Near(fallenForce.Length(), 0f, "force on a character lying on the ground, newtons");
        Near(fallenTorque.Length(), 0f, "torque on a character lying on the ground, newton metres");
        return Task.CompletedTask;
    }

    private static void Near(float actual, float expected, string what)
    {
        Expect(MathF.Abs(actual - expected) <= MathF.Max(0.5f, MathF.Abs(expected) * 0.01f), $"{what}: {actual:F2}, expected {expected:F2}");
    }

    private async Task CheckJointsFollowCommands()
    {
        AstraActiveRagdoll ragdoll = await SpawnRagdoll();
        // Ask both knees to bend by one radian and nothing else; joint order is link order without the root.
        var bend = new Numerics.Quaternion(-0.4794255f, 0f, 0f, 0.8775826f);
        ragdoll.Commands[4] = new AstraRagdollJointCommand(bend, 1f, 1f);
        ragdoll.Commands[7] = new AstraRagdollJointCommand(bend, 1f, 1f);
        await Step(60);

        float left = AngleOf(ragdoll.GetJointRotation(4));
        float right = AngleOf(ragdoll.GetJointRotation(7));
        GD.Print($"ASTRA_INFO follow: knees bent {left:F3} and {right:F3} rad, asked 1.000 rad");
        Expect(left > 0.85f && left <= 1.15f, $"the left knee bent {left:F3} rad, expected it to move to 1 rad");
        Expect(right > 0.85f && right <= 1.15f, $"the right knee bent {right:F3} rad, expected it to move to 1 rad");
    }

    private static float AngleOf(Godot.Quaternion rotation) => 2f * MathF.Acos(Math.Clamp(MathF.Abs(rotation.W), 0f, 1f));

    // Names the joints furthest from their commands, largest first. Joint order is link order without the root.
    private static string DescribeWorstJoints(AstraActiveRagdoll ragdoll, int count)
    {
        var errors = new List<(string Name, float Error)>();
        for (int joint = 0; joint < ragdoll.JointCount; joint++)
        {
            Numerics.Quaternion target = ragdoll.Commands[joint].TargetRotation;
            Godot.Quaternion current = ragdoll.GetJointRotation(joint);
            errors.Add((Humanoid.Links[joint + 1].Name, AngleOf(current.Inverse() * new Godot.Quaternion(target.X, target.Y, target.Z, target.W))));
        }

        return string.Join(", ", errors.OrderByDescending(entry => entry.Error).Take(count).Select(entry => $"{entry.Name} {entry.Error:F3}"));
    }

    private async Task CheckLinkBodiesAnswerRaycasts()
    {
        AstraActiveRagdoll ragdoll = await SpawnRagdoll();
        try
        {
            var bodies = new HashSet<ulong>();
            for (int i = 0; i < Humanoid.Links.Count; i++)
            {
                ulong body = ragdoll.GetLinkBodyId(i);
                Expect(body != 0, $"link {Humanoid.Links[i].Name} has no Godot body, so a hit on it cannot resolve to the character");
                Expect(bodies.Add(body), $"link {Humanoid.Links[i].Name} shares its Godot body with another link");
            }

            // A ray from the front, at the chest's centre, must report the chest's body as the collider.
            Vector3 chest = ragdoll.GetLinkPose(Chest).Origin;
            PhysicsDirectSpaceState3D space = GetViewport().FindWorld3D().DirectSpaceState;
            Godot.Collections.Dictionary hit = space.IntersectRay(PhysicsRayQueryParameters3D.Create(chest + new Vector3(0, 0, 2f), chest));
            Expect(hit.Count > 0, "a ray at the chest hit nothing");
            ulong hitBody = hit["rid"].AsRid().Id;
            Expect(hitBody == ragdoll.GetLinkBodyId(Chest), $"the ray hit body {hitBody}, expected the chest body {ragdoll.GetLinkBodyId(Chest)}");
        }
        finally
        {
            Retire();
        }
    }

    private async Task CheckSpawnFacesOrientation()
    {
        var turn = new Godot.Quaternion(Vector3.Up, MathF.PI / 2f);
        AstraActiveRagdoll ragdoll = await SpawnRagdoll(turn);
        try
        {
            // Every link must sit where the definition puts it once the whole figure is turned.
            Godot.Basis basis = new(turn);
            float worst = 0f;
            string worstName = string.Empty;
            for (int i = 0; i < Humanoid.Links.Count; i++)
            {
                AstraRagdollVector3 p = Humanoid.Links[i].Position;
                float error = (ragdoll.GetLinkPose(i).Origin - basis * new Vector3(p.X, p.Y, p.Z)).Length();
                if (error > worst)
                {
                    worst = error;
                    worstName = Humanoid.Links[i].Name;
                }
            }

            Expect(worst < 0.08f, $"link {worstName} is {worst:F3} m from where a quarter turn puts it");
            Godot.Quaternion pelvisTurn = ragdoll.GetLinkPose(Pelvis).Basis.GetRotationQuaternion();
            Expect(MathF.Abs(pelvisTurn.Dot(turn)) > 0.99f, "the pelvis does not face the spawn orientation");
        }
        finally
        {
            Retire();
        }
    }

    private async Task CheckTeleportMovesRagdoll()
    {
        AstraActiveRagdoll ragdoll = await SpawnRagdoll();
        try
        {
            Expect(ragdoll.Teleport(new Vector3(4f, 0f, 0f), Godot.Quaternion.Identity), "the teleport was refused");
            await Step(2);
            Vector3 pelvis = ragdoll.GetLinkPose(Pelvis).Origin;
            Expect(MathF.Abs(pelvis.X - 4f) < 0.1f && MathF.Abs(pelvis.Z) < 0.1f, $"after the teleport the pelvis is at ({pelvis.X:F2}, {pelvis.Z:F2}), expected (4, 0)");
            Expect(MathF.Abs(pelvis.Y - StandingHeight) < 0.15f, $"after the teleport the pelvis is at {pelvis.Y:F3} m, expected about {StandingHeight:F2} m");
        }
        finally
        {
            Retire();
        }
    }

    // Frees the ragdolls and grounds a check spawned, so the next check starts from an empty world.
    private void Retire()
    {
        foreach (Node child in GetChildren().ToList())
        {
            if (child is not (AstraActiveRagdoll or StaticBody3D))
            {
                continue;
            }

            if (child is AstraActiveRagdoll ragdoll)
            {
                ragdoll.Despawn();
            }

            RemoveChild(child);
            child.QueueFree();
        }
    }

    private async Task CheckStands(int ticks)
    {
        AstraActiveRagdoll ragdoll = await SpawnRagdoll();
        float lowestHeight = float.MaxValue;
        float lowestUp = 1f;
        for (int i = 0; i < ticks; i++)
        {
            await Step(1);
            Transform3D pelvis = ragdoll.GetLinkPose(Pelvis);
            lowestHeight = Math.Min(lowestHeight, pelvis.Origin.Y);
            lowestUp = Math.Min(lowestUp, pelvis.Basis.Y.Dot(Vector3.Up));
        }

        Transform3D final = ragdoll.GetLinkPose(Pelvis);
        float error = ragdoll.GetMaxJointErrorRadians();
        GD.Print($"ASTRA_INFO stands: height {final.Origin.Y:F3} m (lowest {lowestHeight:F3}), up {final.Basis.Y.Dot(Vector3.Up):F3} (lowest {lowestUp:F3}), joint error {error:F3} rad, worst joints: {DescribeWorstJoints(ragdoll, 4)}");
        Expect(Math.Abs(final.Origin.Y - StandingHeight) < 0.10f, $"pelvis height {final.Origin.Y:F3} m, expected {StandingHeight:F2} m within 0.10 m");
        Expect(final.Basis.Y.Dot(Vector3.Up) > 0.9f, "pelvis is not upright");
        // The tight limit guards the joint armature: without it the ankles sag and this is about 0.095 rad.
        Expect(error < 0.05f, $"joints are {error:F3} rad away from their targets");
        Expect(lowestHeight > StandingHeight - 0.15f, $"pelvis dipped to {lowestHeight:F3} m");
        Expect(lowestUp > 0.8f, $"pelvis leaned over: up dot {lowestUp:F3}");
    }

    private async Task CheckImpulseMovesLink()
    {
        AstraActiveRagdoll ragdoll = await SpawnRagdoll();
        await Step(30);
        float before = ragdoll.GetLinkLinearVelocity(Chest).Z;
        ragdoll.ApplyImpulse(Chest, new Vector3(0, 0, -40));
        await Step(1);
        ragdoll.Refresh();
        float change = before - ragdoll.GetLinkLinearVelocity(Chest).Z;
        Expect(change > 0.3f, $"a 40 N.s impulse changed the chest velocity by {change:F2} m/s along the push");
    }

    private async Task CheckRecovers()
    {
        AstraActiveRagdoll ragdoll = await SpawnRagdoll();
        await Step(30);
        Vector3 before = ragdoll.GetLinkPose(Chest).Origin;
        ragdoll.ApplyImpulse(Chest, new Vector3(0, 0, -90));
        await Step(6);
        float pushed = (ragdoll.GetLinkPose(Chest).Origin - before).Length();
        Expect(pushed > 0.05f, $"the push moved the chest {pushed:F3} m, so the check would prove nothing");

        await Step(150);
        Transform3D pelvis = ragdoll.GetLinkPose(Pelvis);
        float up = pelvis.Basis.Y.Dot(Vector3.Up);
        GD.Print($"ASTRA_INFO recovers: height {pelvis.Origin.Y:F3} m, up {up:F3}, joint error {ragdoll.GetMaxJointErrorRadians():F3} rad, moved {pelvis.Origin.X:F2}/{pelvis.Origin.Z:F2} m, worst joints: {DescribeWorstJoints(ragdoll, 4)}");
        Expect(up > 0.9f, $"pelvis up dot {up:F3} after the push, expected an upright recovery");
        Expect(Math.Abs(pelvis.Origin.Y - StandingHeight) < 0.15f, $"pelvis height {pelvis.Origin.Y:F3} m after the push");
        Expect(ragdoll.GetMaxJointErrorRadians() < 0.5f, "joints did not return toward their targets after the push");
    }

    // The game decides when a character falls, so an ordinary shove must never be
    // enough: a hard push from behind, then one from the side while it is still recovering.
    private async Task CheckStaysUpThroughShove(float impulse)
    {
        AstraActiveRagdoll ragdoll = await SpawnRagdoll();
        await Step(30);
        ragdoll.ApplyImpulse(Chest, new Vector3(0, 0, -impulse));
        await Step(20);
        ragdoll.ApplyImpulse(Chest, new Vector3(impulse * 0.6f, 0, 0));
        float lowestUp = 1f;
        float lowestHeight = float.MaxValue;
        for (int i = 0; i < 180; i++)
        {
            await Step(1);
            Transform3D pelvis = ragdoll.GetLinkPose(Pelvis);
            lowestUp = Math.Min(lowestUp, pelvis.Basis.Y.Dot(Vector3.Up));
            lowestHeight = Math.Min(lowestHeight, pelvis.Origin.Y);
        }

        Transform3D final = ragdoll.GetLinkPose(Pelvis);
        float up = final.Basis.Y.Dot(Vector3.Up);
        GD.Print($"ASTRA_INFO shove: {impulse:F0} N.s from behind, then {impulse * 0.6f:F0} N.s from the side: lowest up {lowestUp:F3}, lowest height {lowestHeight:F3} m; three seconds later up {up:F3}, height {final.Origin.Y:F3} m, joint error {ragdoll.GetMaxJointErrorRadians():F3} rad");
        Expect(lowestUp > 0.7f, $"the pelvis tipped to up dot {lowestUp:F3}: a shove that must not knock the character down did");
        Expect(lowestHeight > 0.7f, $"the pelvis dropped to {lowestHeight:F3} m during the shove");
        Expect(up > 0.9f && Math.Abs(final.Origin.Y - StandingHeight) < 0.15f, $"after the shove the pelvis is at up dot {up:F3} and {final.Origin.Y:F3} m, expected upright near its standing height");
        Expect(ragdoll.GetMaxJointErrorRadians() < 0.5f, "joints did not return toward their commands after the shove");
    }

    // Falling is something the game switches on. A falling character goes loose and is carried by
    // the push, so it drops from a shove that the standing ragdoll shrugs off, and it stays down.
    private async Task CheckFallsWhenTheGameSaysSo()
    {
        AstraActiveRagdoll ragdoll = await SpawnRagdoll();
        await Step(30);
        ragdoll.BeginFall(new Vector3(0, 0, -90));
        await Step(150);
        float down = ragdoll.GetLinkPose(Pelvis).Basis.Y.Dot(Vector3.Up);
        await Step(60);
        float later = ragdoll.GetLinkPose(Pelvis).Basis.Y.Dot(Vector3.Up);
        GD.Print($"ASTRA_INFO fall: falling, pelvis up dot {down:F3} after the push and {later:F3} one second later");
        Expect(down < 0.5f, $"falling, the pelvis is still upright (up dot {down:F3}), so the game cannot make this character fall");
        Expect(later < 0.5f, "the fallen character got up by itself; getting up has to be played by the game");
    }

    // Temporary: prints how the fall behaves under different pushes, to choose the design.
    private async Task DiagnoseFall()
    {
        GD.Print("ASTRA_INFO fall variants: " + await FallExperiment("pelvis 90", new Vector3(0, 0, -90), null));
        GD.Print("ASTRA_INFO fall variants: " + await FallExperiment("no push", Vector3.Zero, null));
        GD.Print("ASTRA_INFO fall variants: " + await FallExperiment("chest 90", Vector3.Zero, new Vector3(0, 0, -90)));
        GD.Print("ASTRA_INFO fall variants: " + await FallExperiment("pelvis 90 plus lift 40", new Vector3(0, 40, -90), null));
    }

    private async Task<string> FallExperiment(string label, Vector3 pelvisImpulse, Vector3? chestImpulse)
    {
        AstraActiveRagdoll ragdoll = await SpawnRagdoll();
        await Step(30);
        ragdoll.BeginFall(pelvisImpulse);
        if (chestImpulse is Vector3 push)
        {
            ragdoll.ApplyImpulse(Chest, push);
        }

        await Step(6);
        Vector3 soon = ragdoll.GetLinkPose(Pelvis).Origin;
        await Step(144);
        Transform3D pelvis = ragdoll.GetLinkPose(Pelvis);
        Transform3D chest = ragdoll.GetLinkPose(Chest);
        return $"{label}: after 6 ticks moved {soon.Length():F2} m; after 2.5 s pelvis up {pelvis.Basis.Y.Dot(Vector3.Up):F2} at {pelvis.Origin.Y:F2} m, chest up {chest.Basis.Y.Dot(Vector3.Up):F2} at {chest.Origin.Y:F2} m, moved {pelvis.Origin.Length():F2} m";
    }

    private async Task CheckCost()
    {
        AstraActiveRagdoll ragdoll = await SpawnRagdoll();
        await Step(30);
        double total = 0;
        int measured = 0;
        for (int i = 0; i < 60; i++)
        {
            await Step(1);
            if (ragdoll.LastStepMilliseconds <= 0)
                continue;
            total += ragdoll.LastStepMilliseconds;
            measured++;
        }

        double average = measured == 0 ? -1 : total / measured;
        GD.Print($"ASTRA_INFO cost: {(measured == 0 ? "not measured" : $"{average:F4} ms per ragdoll step over {measured} ticks")}");
        Expect(measured > 0, "no step was measured");
        Expect(average < 1.0, $"ragdoll step costs {average:F3} ms, budget is 1.0 ms");
    }

    private async Task<AstraActiveRagdoll> SpawnRagdoll(Godot.Quaternion? orientation = null)
    {
        // One ragdoll at a time: an earlier one still standing at the origin would prop up or trip this one.
        Retire();

        var ground = new StaticBody3D();
        var shape = new CollisionShape3D { Shape = new BoxShape3D { Size = new Vector3(40, 1, 40) }, Position = new Vector3(0, -0.5f, 0) };
        ground.AddChild(shape);
        AddChild(ground);

        var ragdoll = new AstraActiveRagdoll { Name = "Ragdoll" };
        AddChild(ragdoll);
        ragdoll.Spawn(Humanoid, Vector3.Zero, orientation ?? Godot.Quaternion.Identity);
        Expect(ragdoll.IsSpawned, "the ragdoll did not spawn: the engine has no PhysX articulation ABI or refused the articulation");
        await Step(2);
        // Guard against a hollow pass: a ragdoll whose links are never read looks perfectly still at the origin.
        float firstHeight = ragdoll.GetLinkPose(Pelvis).Origin.Y;
        Expect(Math.Abs(firstHeight - StandingHeight) < 0.2f, $"the engine reports the pelvis at {firstHeight:F3} m, so link states are not being read");
        return ragdoll;
    }

    private async Task Step(int ticks)
    {
        for (int i = 0; i < ticks; i++)
            await ToSignal(GetTree(), SceneTree.SignalName.PhysicsFrame);
    }

    private static void Expect(bool condition, string message)
    {
        if (!condition)
            throw new InvalidOperationException(message);
    }

    private static void Near(Numerics.Quaternion actual, Numerics.Quaternion expected, string what)
    {
        float dot = Math.Abs(Numerics.Vector4.Dot(new Numerics.Vector4(actual.X, actual.Y, actual.Z, actual.W),
            new Numerics.Vector4(expected.X, expected.Y, expected.Z, expected.W)));
        Expect(dot > 0.99999f, $"{what} is ({actual.X:F4}, {actual.Y:F4}, {actual.Z:F4}, {actual.W:F4}), expected ({expected.X:F4}, {expected.Y:F4}, {expected.Z:F4}, {expected.W:F4})");
    }

    // A 14 link, 65 kg humanoid in a rest pose with straight legs and hanging arms.
    // Limits are radians for the twist, first swing and second swing axis; equal
    // bounds lock the axis. Positive twist swings a hanging limb forward.
    private static AstraRagdollDefinition Humanoid => new()
    {
        Links =
        [
            new AstraRagdollLink("pelvis", -1, (0, 0.98f, 0), 0.13f, 0.26f, 10),
            new AstraRagdollLink("spine", 0, (0, 1.20f, 0), 0.11f, 0.22f, 6) { JointPosition = (0, 1.10f, 0), LowerLimit = (-0.3f, -0.5f, -0.3f), UpperLimit = (0.3f, 0.5f, 0.3f), Stiffness = 1500, Damping = 150, TorqueLimit = 400 },
            new AstraRagdollLink("chest", 1, (0, 1.42f, 0), 0.13f, 0.26f, 9) { JointPosition = (0, 1.31f, 0), LowerLimit = (-0.3f, -0.6f, -0.3f), UpperLimit = (0.3f, 0.6f, 0.3f), Stiffness = 1800, Damping = 180, TorqueLimit = 450 },
            new AstraRagdollLink("head", 2, (0, 1.66f, 0), 0.10f, 0.20f, 4) { JointPosition = (0, 1.555f, 0), LowerLimit = (-0.4f, -0.6f, -0.4f), UpperLimit = (0.3f, 0.6f, 0.4f), Stiffness = 300, Damping = 30, TorqueLimit = 80 },
            Thigh("thigh_l", 0, 0.10f, -0.3f, 0.6f),
            Shin("shin_l", 4, 0.10f),
            Foot("foot_l", 5, 0.10f),
            Thigh("thigh_r", 0, -0.10f, -0.6f, 0.3f),
            Shin("shin_r", 7, -0.10f),
            Foot("foot_r", 8, -0.10f),
            Arm("upper_arm_l", 2, 0.20f, -0.2f, 1.6f),
            Forearm("forearm_l", 10, 0.26f),
            Arm("upper_arm_r", 2, -0.20f, -1.6f, 0.2f),
            Forearm("forearm_r", 12, -0.26f),
        ],
    };

    private static AstraRagdollLink Thigh(string name, int parent, float x, float swingLow, float swingHigh) => new(name, parent, (x, 0.62f, 0), 0.07f, 0.40f, 7)
    {
        JointPosition = (x, 0.85f, 0), LowerLimit = (-0.35f, -0.4f, swingLow), UpperLimit = (1.5f, 0.4f, swingHigh),
        Stiffness = 2000, Damping = 200, TorqueLimit = 500,
    };

    private static AstraRagdollLink Shin(string name, int parent, float x) => new(name, parent, (x, 0.28f, 0), 0.06f, 0.40f, 4)
    {
        JointPosition = (x, 0.45f, 0), LowerLimit = (-2.0f, 0, 0), UpperLimit = (0.02f, 0, 0),
        Stiffness = 1800, Damping = 180, TorqueLimit = 450,
    };

    // A foot is a capsule lying along the forward axis, so it rests on a line instead of a point.
    private static AstraRagdollLink Foot(string name, int parent, float x) => new(name, parent, (x, 0.045f, 0.02f), 0.045f, 0.22f, 1.2f)
    {
        CapsuleLiesForward = true,
        JointPosition = (x, 0.09f, 0), LowerLimit = (-0.5f, 0, -0.25f), UpperLimit = (0.5f, 0, 0.25f),
        Stiffness = 800, Damping = 80, TorqueLimit = 200,
    };

    private static AstraRagdollLink Arm(string name, int parent, float shoulderX, float swingLow, float swingHigh) => new(name, parent, (Math.Sign(shoulderX) * 0.26f, 1.30f, 0), 0.05f, 0.28f, 2.5f)
    {
        JointPosition = (shoulderX, 1.47f, 0), LowerLimit = (-1.0f, -0.6f, swingLow), UpperLimit = (1.0f, 0.6f, swingHigh),
        Stiffness = 600, Damping = 60, TorqueLimit = 150,
    };

    private static AstraRagdollLink Forearm(string name, int parent, float x) => new(name, parent, (x, 1.02f, 0), 0.045f, 0.26f, 1.8f)
    {
        JointPosition = (x, 1.155f, 0), LowerLimit = (-0.02f, 0, 0), UpperLimit = (2.0f, 0, 0),
        Stiffness = 400, Damping = 40, TorqueLimit = 100,
    };
}
