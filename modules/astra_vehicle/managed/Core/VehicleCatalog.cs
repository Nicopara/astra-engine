#nullable enable

using System;
using System.Collections.Generic;
using System.Numerics;

namespace Astra.Vehicles;

/// <summary>
/// The fixed catalogue of part kinds a vehicle can be built from. Plain data, no Godot.
/// <see cref="All"/> is the stable list (root-plate first); <see cref="Get"/>/
/// <see cref="Find"/> resolve by id.
/// </summary>
public static class VehicleCatalog
{
    private static readonly List<VehiclePartDef> _all = Build();

    public static IReadOnlyList<VehiclePartDef> All => _all;

    public static VehiclePartDef Get(string id)
    {
        var part = Find(id);
        if (part is null)
        {
            throw new KeyNotFoundException($"No vehicle part with id '{id}'.");
        }
        return part;
    }

    public static VehiclePartDef? Find(string id)
    {
        foreach (var part in _all)
        {
            if (part.Id == id)
            {
                return part;
            }
        }
        return null;
    }

    private static List<VehiclePartDef> Build()
    {
        return new List<VehiclePartDef>
        {
            PlateLarge(),
            PlateSmall(),
            Wheel(),
            Motor(),
            Turbine(),
            Seat(),
            Booster(),
            Crate(),
            Thruster(),
            LifeCapsule(),
            Hatch(),
        };
    }

    private static VehiclePartDef PlateLarge()
    {
        var root = VehicleSocketDef.OnFace("Root", VehicleSocketType.PlateBase,
            new Vector3(0f, 0.15f, -2.0f), VehicleFace.Back, VehicleFace.Up);
        var sockets = new[]
        {
            VehicleSocketDef.OnFace("WheelFL", VehicleSocketType.WheelMount, new Vector3(0.9f, 0f, 1.4f), VehicleFace.Down, VehicleFace.Forward, VehicleSocketType.WheelBase),
            VehicleSocketDef.OnFace("WheelFR", VehicleSocketType.WheelMount, new Vector3(-0.9f, 0f, 1.4f), VehicleFace.Down, VehicleFace.Forward, VehicleSocketType.WheelBase),
            VehicleSocketDef.OnFace("WheelRL", VehicleSocketType.WheelMount, new Vector3(0.9f, 0f, -1.4f), VehicleFace.Down, VehicleFace.Forward, VehicleSocketType.WheelBase),
            VehicleSocketDef.OnFace("WheelRR", VehicleSocketType.WheelMount, new Vector3(-0.9f, 0f, -1.4f), VehicleFace.Down, VehicleFace.Forward, VehicleSocketType.WheelBase),
            VehicleSocketDef.OnFace("Front", VehicleSocketType.Plate, new Vector3(0f, 0.15f, 2.0f), VehicleFace.Forward, VehicleFace.Up, VehicleSocketType.PlateBase, VehicleSocketType.PayloadBase),
            VehicleSocketDef.OnFace("Left", VehicleSocketType.Plate, new Vector3(1.2f, 0.15f, 0f), VehicleFace.Left, VehicleFace.Up, VehicleSocketType.PlateBase, VehicleSocketType.PayloadBase),
            VehicleSocketDef.OnFace("Right", VehicleSocketType.Plate, new Vector3(-1.2f, 0.15f, 0f), VehicleFace.Right, VehicleFace.Up, VehicleSocketType.PlateBase, VehicleSocketType.PayloadBase),
            VehicleSocketDef.OnFace("Top", VehicleSocketType.Plate, new Vector3(0f, 0.3f, 1.5f), VehicleFace.Up, VehicleFace.Forward, VehicleSocketType.PlateBase, VehicleSocketType.PayloadBase),
            VehicleSocketDef.OnFace("Bottom", VehicleSocketType.Plate, new Vector3(0f, 0f, 0f), VehicleFace.Down, VehicleFace.Forward, VehicleSocketType.PlateBase, VehicleSocketType.PayloadBase),
            VehicleSocketDef.OnFace("Seat", VehicleSocketType.SeatMount, new Vector3(0f, 0.3f, 0.6f), VehicleFace.Up, VehicleFace.Forward, VehicleSocketType.SeatBase),
            VehicleSocketDef.OnFace("Motor", VehicleSocketType.MotorMount, new Vector3(0f, 0.3f, -0.5f), VehicleFace.Up, VehicleFace.Forward, VehicleSocketType.MotorBase),
            VehicleSocketDef.OnFace("Boost", VehicleSocketType.BoostMount, new Vector3(0f, 0.3f, -1.4f), VehicleFace.Up, VehicleFace.Forward, VehicleSocketType.BoostBase),
            // Thruster mounts. A thruster pushes away from the face it is mounted on, so these give lift (under),
            // sideways push (sides) and forward push (back, where the thruster's nozzle faces backwards).
            VehicleSocketDef.OnFace("ThrustUnderL", VehicleSocketType.ThrusterMount, new Vector3(0.9f, 0f, 0f), VehicleFace.Down, VehicleFace.Forward, VehicleSocketType.ThrusterBase),
            VehicleSocketDef.OnFace("ThrustUnderR", VehicleSocketType.ThrusterMount, new Vector3(-0.9f, 0f, 0f), VehicleFace.Down, VehicleFace.Forward, VehicleSocketType.ThrusterBase),
            VehicleSocketDef.OnFace("ThrustSideL", VehicleSocketType.ThrusterMount, new Vector3(1.2f, 0.15f, -1.2f), VehicleFace.Left, VehicleFace.Up, VehicleSocketType.ThrusterBase),
            VehicleSocketDef.OnFace("ThrustSideR", VehicleSocketType.ThrusterMount, new Vector3(-1.2f, 0.15f, -1.2f), VehicleFace.Right, VehicleFace.Up, VehicleSocketType.ThrusterBase),
            VehicleSocketDef.OnFace("ThrustBackL", VehicleSocketType.ThrusterMount, new Vector3(0.9f, 0.15f, -2.0f), VehicleFace.Back, VehicleFace.Up, VehicleSocketType.ThrusterBase),
            VehicleSocketDef.OnFace("ThrustBackR", VehicleSocketType.ThrusterMount, new Vector3(-0.9f, 0.15f, -2.0f), VehicleFace.Back, VehicleFace.Up, VehicleSocketType.ThrusterBase),
        };
        return new VehiclePartDef("PlateLarge", "Chassis Plate", VehiclePartKind.Plate, VehiclePartShape.Box,
            new Vector3(2.4f, 0.3f, 4.0f), 220f, VColor.White, root, sockets);
    }

    private static VehiclePartDef PlateSmall()
    {
        var root = VehicleSocketDef.OnFace("Root", VehicleSocketType.PlateBase,
            new Vector3(0f, 0.15f, -0.6f), VehicleFace.Back, VehicleFace.Up);
        var sockets = new[]
        {
            VehicleSocketDef.OnFace("Front", VehicleSocketType.Plate, new Vector3(0f, 0.15f, 0.6f), VehicleFace.Forward, VehicleFace.Up, VehicleSocketType.PlateBase, VehicleSocketType.PayloadBase),
            VehicleSocketDef.OnFace("Left", VehicleSocketType.Plate, new Vector3(0.6f, 0.15f, 0f), VehicleFace.Left, VehicleFace.Up, VehicleSocketType.PlateBase, VehicleSocketType.PayloadBase),
            VehicleSocketDef.OnFace("Right", VehicleSocketType.Plate, new Vector3(-0.6f, 0.15f, 0f), VehicleFace.Right, VehicleFace.Up, VehicleSocketType.PlateBase, VehicleSocketType.PayloadBase),
            VehicleSocketDef.OnFace("Top", VehicleSocketType.Plate, new Vector3(0f, 0.3f, 0f), VehicleFace.Up, VehicleFace.Forward, VehicleSocketType.PlateBase, VehicleSocketType.PayloadBase),
        };
        return new VehiclePartDef("PlateSmall", "Small Plate", VehiclePartKind.Plate, VehiclePartShape.Box,
            new Vector3(1.2f, 0.3f, 1.2f), 70f, VColor.Aero, root, sockets);
    }

    private static VehiclePartDef Wheel()
    {
        var root = VehicleSocketDef.OnFace("Root", VehicleSocketType.WheelBase,
            Vector3.Zero, VehicleFace.Up, VehicleFace.Back);
        return new VehiclePartDef("Wheel", "Wheel", VehiclePartKind.Wheel, VehiclePartShape.CylinderX,
            new Vector3(0.35f, 0.9f, 0.9f), 25f, VColor.Dark, root, Array.Empty<VehicleSocketDef>(),
            wheelGrip: 1.0f);
    }

    private static VehiclePartDef Motor()
    {
        var root = VehicleSocketDef.OnFace("Root", VehicleSocketType.MotorBase,
            Vector3.Zero, VehicleFace.Down, VehicleFace.Forward);
        return new VehiclePartDef("Motor", "Motor", VehiclePartKind.Motor, VehiclePartShape.Box,
            new Vector3(0.8f, 0.6f, 1.0f), 90f, VColor.Aero, root, Array.Empty<VehicleSocketDef>(),
            engineForce: 2600f, topSpeed: 24f);
    }

    private static VehiclePartDef Turbine()
    {
        var root = VehicleSocketDef.OnFace("Root", VehicleSocketType.MotorBase,
            Vector3.Zero, VehicleFace.Down, VehicleFace.Forward);
        return new VehiclePartDef("Turbine", "Turbine", VehiclePartKind.Motor, VehiclePartShape.Box,
            new Vector3(1.2f, 0.8f, 1.4f), 160f, VColor.Lilac, root, Array.Empty<VehicleSocketDef>(),
            engineForce: 5200f, topSpeed: 34f);
    }

    private static VehiclePartDef Seat()
    {
        var root = VehicleSocketDef.OnFace("Root", VehicleSocketType.SeatBase,
            Vector3.Zero, VehicleFace.Down, VehicleFace.Forward);
        return new VehiclePartDef("Seat", "Seat", VehiclePartKind.Seat, VehiclePartShape.Box,
            new Vector3(0.6f, 0.9f, 0.6f), 30f, VColor.Amber, root, Array.Empty<VehicleSocketDef>());
    }

    private static VehiclePartDef Booster()
    {
        var root = VehicleSocketDef.OnFace("Root", VehicleSocketType.BoostBase,
            Vector3.Zero, VehicleFace.Down, VehicleFace.Forward);
        return new VehiclePartDef("Booster", "Booster", VehiclePartKind.Booster, VehiclePartShape.Box,
            new Vector3(0.5f, 0.5f, 0.7f), 20f, VColor.Green, root, Array.Empty<VehicleSocketDef>(),
            boostForce: 3500f);
    }

    private static VehiclePartDef Crate()
    {
        var root = VehicleSocketDef.OnFace("Root", VehicleSocketType.PayloadBase,
            Vector3.Zero, VehicleFace.Down, VehicleFace.Forward);
        return new VehiclePartDef("Crate", "Crate", VehiclePartKind.Payload, VehiclePartShape.Box,
            new Vector3(1.0f, 1.0f, 1.0f), 120f, new VColor(0.75f, 0.62f, 0.45f), root, Array.Empty<VehicleSocketDef>());
    }

    private static VehiclePartDef Thruster()
    {
        // The part's origin is its bottom face. The root is the top face, so the thruster is mounted by its top:
        // on an underside mount the nozzle points down and the push is up. The push is the way the mount faces, reversed.
        var root = VehicleSocketDef.OnFace("Root", VehicleSocketType.ThrusterBase,
            new Vector3(0f, 0.4f, 0f), VehicleFace.Up, VehicleFace.Forward);
        return new VehiclePartDef("Thruster", "Thruster", VehiclePartKind.Thruster, VehiclePartShape.Box,
            new Vector3(0.6f, 0.4f, 0.6f), 40f, VColor.Aero, root, Array.Empty<VehicleSocketDef>(),
            thrustForce: 3200f);
    }

    private static VehiclePartDef LifeCapsule()
    {
        // A sealed room, 2 m square and 1.6 m high. The root is its back face, which the host closes. Each of
        // the five other faces has one opening; a part on an opening seals it, and a shut hatch seals it too.
        var root = VehicleSocketDef.OnFace("Root", VehicleSocketType.PlateBase,
            new Vector3(0f, 0.8f, -1.0f), VehicleFace.Back, VehicleFace.Up);
        var sockets = new[]
        {
            VehicleSocketDef.OnFace("Front", VehicleSocketType.Plate, new Vector3(0f, 0.8f, 1.0f), VehicleFace.Forward, VehicleFace.Up, VehicleSocketType.PlateBase, VehicleSocketType.PayloadBase),
            VehicleSocketDef.OnFace("Left", VehicleSocketType.Plate, new Vector3(1.0f, 0.8f, 0f), VehicleFace.Left, VehicleFace.Up, VehicleSocketType.PlateBase, VehicleSocketType.PayloadBase),
            VehicleSocketDef.OnFace("Right", VehicleSocketType.Plate, new Vector3(-1.0f, 0.8f, 0f), VehicleFace.Right, VehicleFace.Up, VehicleSocketType.PlateBase, VehicleSocketType.PayloadBase),
            VehicleSocketDef.OnFace("Top", VehicleSocketType.Plate, new Vector3(0f, 1.6f, 0f), VehicleFace.Up, VehicleFace.Forward, VehicleSocketType.PlateBase, VehicleSocketType.PayloadBase),
            VehicleSocketDef.OnFace("Bottom", VehicleSocketType.Plate, new Vector3(0f, 0f, 0f), VehicleFace.Down, VehicleFace.Forward, VehicleSocketType.PlateBase, VehicleSocketType.PayloadBase),
        };
        return new VehiclePartDef("LifeCapsule", "Life Capsule", VehiclePartKind.LifeCapsule, VehiclePartShape.Box,
            new Vector3(2.0f, 1.6f, 2.0f), 150f, VColor.Green, root, sockets);
    }

    private static VehiclePartDef Hatch()
    {
        // A door 1 m wide and 1.4 m high, rooted on its back face so it plugs a capsule opening.
        var root = VehicleSocketDef.OnFace("Root", VehicleSocketType.PlateBase,
            new Vector3(0f, 0.7f, -0.05f), VehicleFace.Back, VehicleFace.Up);
        return new VehiclePartDef("Hatch", "Hatch", VehiclePartKind.Hatch, VehiclePartShape.Box,
            new Vector3(1.0f, 1.4f, 0.1f), 40f, VColor.Amber, root, Array.Empty<VehicleSocketDef>());
    }
}
