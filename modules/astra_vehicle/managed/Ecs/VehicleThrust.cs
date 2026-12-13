#nullable enable

using System;
using System.Collections.Generic;
using System.Numerics;
using Arch.Core;

namespace Astra.Vehicles.Ecs;

/// <summary>
/// The energy a thruster holds, from 0 (empty) to 1 (full). A thruster fills while its power supply runs. When the
/// supply is cut it runs on what it holds, and the charge drains as it pushes.
/// </summary>
public struct ThrusterCharge
{
    public float Level;

    /// <summary>True while the thruster is pushing on what it holds, with nothing supplying it.</summary>
    public bool OnStoredCharge;
}

/// <summary>One push of a thruster, in the construct frame: where it acts, which way, and how hard.</summary>
public readonly record struct ThrustForce(Vector3 Point, Vector3 Direction, float Newtons);

/// <summary>
/// The thrusters of a construct. A thruster sits on a mount, and pushes the construct away from the mount's face: an
/// underside thruster lifts, a side thruster pushes sideways. It pushes in proportion to how well its direction
/// agrees with the pilot's command, and only as far as its charge lasts. A thruster that is not stuck to anything
/// pushes nothing. Thrusters work in space and in air alike.
/// </summary>
public static class VehicleThrust
{
    /// <summary>Seconds a supply takes to fill an empty store.</summary>
    public const float FillSeconds = 3f;

    /// <summary>Seconds a full store keeps a thruster at full push, once its supply is cut.</summary>
    public const float RunSeconds = 10f;

    /// <summary>A supply at or below this is treated as cut.</summary>
    public const float SupplyCutoff = 0.02f;

    /// <summary>The power a part gets this step, from 0 (none) to 1 (full).</summary>
    public delegate float PowerSupply(Entity part);

    /// <summary>
    /// A stub supply: every part is powered. Replace it with the pipe network once that is committed.
    /// </summary>
    public static float FullSupply(Entity part) => 1f;

    /// <summary>
    /// The pilot's command, each component clamped to -1..1 and the whole cut to unit length. X is the vehicle's left,
    /// Y up, Z forward.
    /// </summary>
    public static Vector3 ClampCommand(Vector3 command)
    {
        var clamped = new Vector3(
            Math.Clamp(command.X, -1f, 1f),
            Math.Clamp(command.Y, -1f, 1f),
            Math.Clamp(command.Z, -1f, 1f));
        float length = clamped.Length();
        return length > 1f ? clamped / length : clamped;
    }

    /// <summary>
    /// Advances the charge of every thruster of the construct by <paramref name="dt"/> seconds, and adds the pushes
    /// they give to <paramref name="pushes"/> (in the construct frame). Returns how many pushes were added.
    /// </summary>
    public static int Step(World world, int constructId, Vector3 command, float dt, PowerSupply supply, List<ThrustForce> pushes)
    {
        Vector3 pilot = ClampCommand(command);
        List<PartView> views = VehicleBuild.ViewOf(world, constructId);
        var byPart = new Dictionary<Entity, PartView>(views.Count);
        foreach (PartView view in views)
        {
            byPart[view.Part] = view;
        }

        int added = 0;
        foreach (PartView thruster in views)
        {
            if (thruster.Def.Kind != VehiclePartKind.Thruster || thruster.IsBase || thruster.HostSocket is null)
            {
                continue;
            }

            // The mount is the host's socket. The push is the mount's outward normal reversed, so it always points
            // back into the construct. A socket's rotation is passive (world-to-local, as VehicleFrame.FaceRotation
            // builds it), so the outward normal is the inverse's -Z, carried into the construct by the host's pose.
            AttachedTo link = world.Get<AttachedTo>(thruster.Part);
            if (!byPart.TryGetValue(link.Host, out PartView host))
            {
                continue;
            }

            VehicleSocketDef? socket = host.Def.FindSocket(link.Socket);
            if (socket is null)
            {
                continue;
            }

            Vector3 outwardInHost = Vector3.Transform(-Vector3.UnitZ, Quaternion.Inverse(socket.LocalRotation));
            Vector3 mountPoint = host.Position + Vector3.Transform(socket.LocalPosition, host.Rotation);
            Vector3 push = -Vector3.Transform(outwardInHost, host.Rotation);
            float demand = Math.Clamp(Vector3.Dot(push, pilot), 0f, 1f);

            ThrusterCharge charge = world.Has<ThrusterCharge>(thruster.Part)
                ? world.Get<ThrusterCharge>(thruster.Part)
                : new ThrusterCharge();

            // A supply only refills the store. The thrust always comes out of the store, so it fades with the charge
            // and stops at empty, whether or not a supply is running.
            float powered = Math.Clamp(supply(thruster.Part), 0f, 1f);
            if (powered > SupplyCutoff)
            {
                charge.Level = MathF.Min(1f, charge.Level + powered * dt / FillSeconds);
                charge.OnStoredCharge = false;
            }
            else
            {
                charge.OnStoredCharge = demand > 0f && charge.Level > 0f;
            }

            float available = charge.Level;
            charge.Level = MathF.Max(0f, charge.Level - demand * dt / RunSeconds);

            if (world.Has<ThrusterCharge>(thruster.Part))
            {
                world.Set(thruster.Part, charge);
            }
            else
            {
                world.Add(thruster.Part, charge);
            }

            float newtons = thruster.Def.ThrustForce * demand * available;
            if (newtons > 0f)
            {
                pushes.Add(new ThrustForce(mountPoint, push, newtons));
                added++;
            }
        }

        return added;
    }
}
