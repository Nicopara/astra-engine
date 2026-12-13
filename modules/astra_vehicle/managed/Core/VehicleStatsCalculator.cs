#nullable enable

using System.Collections.Generic;
using System.Numerics;

namespace Astra.Vehicles;

/// <summary>One part of a construct as the stats need it: its definition and its pose in the construct frame.</summary>
public readonly record struct PartPlacement(VehiclePartDef Def, Vector3 Position, Quaternion Rotation);

/// <summary>Adds up what the parts of a vehicle contribute: mass, centre of mass, power, wheels, grip.</summary>
public static class VehicleStatsCalculator
{
    /// <summary>Wheels whose positions differ by at most this much along Z count as one axle.</summary>
    public const float AxleZTolerance = 0.3f;

    /// <summary>The stats of the attachments of one assembly.</summary>
    public static VehicleStats Compute(IReadOnlyList<VehicleAttachment> attachments)
    {
        var parts = new List<PartPlacement>(attachments.Count);
        foreach (VehicleAttachment attachment in attachments)
        {
            parts.Add(new PartPlacement(attachment.Def, attachment.Position, attachment.Rotation));
        }

        return Compute(parts);
    }

    /// <summary>The stats of a set of parts in one frame, as a construct of the ECS world holds them.</summary>
    public static VehicleStats Compute(IReadOnlyList<PartPlacement> parts)
    {
        float mass = 0f;
        Vector3 centreSum = Vector3.Zero;
        float engineForce = 0f;
        float topSpeed = 0f;
        bool hasMotor = false;
        float boostForce = 0f;
        int wheelCount = 0;
        int seatCount = 0;
        float gripSum = 0f;
        int thrusterCount = 0;
        float totalThrust = 0f;
        int capsuleCount = 0;
        var wheels = new List<PartPlacement>();

        foreach (PartPlacement part in parts)
        {
            float partMass = part.Def.MassKg;
            mass += partMass;
            centreSum += PartCentre(part) * partMass;

            switch (part.Def.Kind)
            {
                case VehiclePartKind.Motor:
                    engineForce += part.Def.EngineForce;
                    if (!hasMotor || part.Def.TopSpeed < topSpeed)
                    {
                        topSpeed = part.Def.TopSpeed;
                        hasMotor = true;
                    }
                    break;
                case VehiclePartKind.Booster:
                    boostForce += part.Def.BoostForce;
                    break;
                case VehiclePartKind.Wheel:
                    wheelCount++;
                    gripSum += part.Def.WheelGrip;
                    wheels.Add(part);
                    break;
                case VehiclePartKind.Seat:
                    seatCount++;
                    break;
                case VehiclePartKind.Thruster:
                    thrusterCount++;
                    totalThrust += part.Def.ThrustForce;
                    break;
                case VehiclePartKind.LifeCapsule:
                    capsuleCount++;
                    break;
            }
        }

        Vector3 centreOfMass = mass > 0f ? centreSum / mass : Vector3.Zero;

        var axles = BuildAxles(wheels);
        int steeringWheelCount = 0;
        float wheelbase = 0f;
        float track = 0f;
        if (axles.Count > 0)
        {
            // The foremost axle (largest Z) is the steering axle.
            Axle front = axles[0];
            foreach (var axle in axles)
            {
                if (axle.Z > front.Z)
                {
                    front = axle;
                }
            }
            steeringWheelCount = front.Wheels.Count;

            if (axles.Count >= 2)
            {
                float maxZ = axles[0].Z;
                float minZ = axles[0].Z;
                foreach (var axle in axles)
                {
                    if (axle.Z > maxZ) maxZ = axle.Z;
                    if (axle.Z < minZ) minZ = axle.Z;
                }
                wheelbase = maxZ - minZ;
            }

            float trackSum = 0f;
            foreach (var axle in axles)
            {
                float maxX = axle.Wheels[0].Position.X;
                float minX = axle.Wheels[0].Position.X;
                foreach (var wheel in axle.Wheels)
                {
                    if (wheel.Position.X > maxX) maxX = wheel.Position.X;
                    if (wheel.Position.X < minX) minX = wheel.Position.X;
                }
                trackSum += maxX - minX;
            }
            track = trackSum / axles.Count;
        }

        float grip = wheelCount > 0 ? gripSum / wheelCount : 0f;
        int drivenWheelCount = hasMotor ? wheelCount : 0;

        return new VehicleStats
        {
            MassKg = mass,
            CenterOfMass = centreOfMass,
            EngineForce = engineForce,
            TopSpeed = topSpeed,
            BoostForce = boostForce,
            PartCount = parts.Count,
            WheelCount = wheelCount,
            SteeringWheelCount = steeringWheelCount,
            DrivenWheelCount = drivenWheelCount,
            SeatCount = seatCount,
            ThrusterCount = thrusterCount,
            TotalThrust = totalThrust,
            CapsuleCount = capsuleCount,
            Wheelbase = wheelbase,
            Track = track,
            Grip = grip,
            IsDrivable = engineForce > 0f && wheelCount >= 2 && axles.Count >= 2,
        };
    }

    /// <summary>
    /// The centre of mass of a single part: a box is its Position plus half its height along its
    /// local up; a wheel is its axle centre (its Position).
    /// </summary>
    private static Vector3 PartCentre(PartPlacement part)
    {
        if (part.Def.Shape == VehiclePartShape.CylinderX)
        {
            return part.Position;
        }
        return part.Position
            + Vector3.Transform(new Vector3(0f, part.Def.Size.Y * 0.5f, 0f), part.Rotation);
    }

    private sealed class Axle
    {
        public float Z;
        public List<PartPlacement> Wheels { get; } = new();
    }

    /// <summary>
    /// Groups the wheels into axles: sorted by Z, a wheel joins the current axle when it is within
    /// <see cref="AxleZTolerance"/> of that axle's first wheel (the reference Z), otherwise it
    /// starts a new axle.
    /// </summary>
    private static List<Axle> BuildAxles(List<PartPlacement> wheels)
    {
        var axles = new List<Axle>();
        var sorted = new List<PartPlacement>(wheels);
        sorted.Sort((a, b) => a.Position.Z.CompareTo(b.Position.Z));
        foreach (var wheel in sorted)
        {
            if (axles.Count > 0)
            {
                var current = axles[axles.Count - 1];
                if (wheel.Position.Z - current.Z <= AxleZTolerance)
                {
                    current.Wheels.Add(wheel);
                    continue;
                }
            }
            var axle = new Axle { Z = wheel.Position.Z };
            axle.Wheels.Add(wheel);
            axles.Add(axle);
        }
        return axles;
    }
}
