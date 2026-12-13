using System;

namespace Astra.Vehicles.Dynamics;

/// <summary>
/// The numbers that make one car drive. <see cref="FromStats"/> derives them from the car's stats, so every car uses
/// the same model with its own numbers. SI units throughout: metres, kilograms, seconds, newtons, newton-metres, radians.
/// </summary>
public sealed class VehicleTuning
{
    public const float Gravity = 9.81f;
    public const float AirDensity = 1.225f;

    public float MassKg { get; set; } = 1000f;

    /// <summary>Peak tractive force of the drivetrain at the driven wheels in first gear, newtons (the stat EngineForce).</summary>
    public float EngineForce { get; set; }

    /// <summary>The speed the car reaches at the engine's redline in top gear, m/s.</summary>
    public float TopSpeed { get; set; } = 25f;

    /// <summary>Extra forward force while boost is held, newtons (the stat BoostForce).</summary>
    public float BoostForce { get; set; }

    public float IdleRpm { get; set; } = 900f;
    public float MaxRpm { get; set; } = 6500f;

    /// <summary>Peak engine torque at the crank, N·m.</summary>
    public float PeakEngineTorque { get; set; }

    /// <summary>Share of the engine torque that reaches the wheels.</summary>
    public float DriveEfficiency { get; set; } = 0.9f;

    /// <summary>Engine revolutions per wheel revolution, first gear first. Empty means no drivetrain.</summary>
    public float[] GearRatios { get; set; } = Array.Empty<float>();

    public float WheelRadius { get; set; } = 0.35f;

    /// <summary>Suspension rest length, metres: mount to wheel centre with no load.</summary>
    public float SuspensionRest { get; set; } = 0.25f;

    /// <summary>Suspension travel either side of the rest length, metres.</summary>
    public float SuspensionTravel { get; set; } = 0.2f;

    /// <summary>Spring stiffness of one wheel, N/m.</summary>
    public float SpringStiffness { get; set; }

    /// <summary>Damper rate of one wheel in compression, N·s/m. Rebound uses 0.6 of this.</summary>
    public float SpringDamping { get; set; }

    /// <summary>Brake torque of one wheel at full brake, N·m.</summary>
    public float BrakeTorque { get; set; }

    /// <summary>Handbrake torque of one handbraked wheel at full handbrake, N·m.</summary>
    public float HandbrakeTorque { get; set; }

    /// <summary>Steering angle at low speed, radians.</summary>
    public float MaxSteer { get; set; } = 0.6f;

    /// <summary>Speed where the steering limit has fallen to half, m/s.</summary>
    public float SteerFalloffSpeed { get; set; } = 7.5f;

    /// <summary>How fast the steering angle follows the input, rad/s.</summary>
    public float SteerRate { get; set; } = 3f;

    /// <summary>Peak friction coefficient of the tires (the stat Grip).</summary>
    public float PeakFriction { get; set; } = 1f;

    /// <summary>Cornering stiffness per unit of load, per radian. Real road tires sit near 6 to 12.</summary>
    public float CorneringStiffnessPerLoad { get; set; } = 6f;

    /// <summary>Longitudinal stiffness per unit of load, per unit slip ratio.</summary>
    public float LongitudinalStiffnessPerLoad { get; set; } = 10f;

    /// <summary>Rolling resistance coefficient of the tires.</summary>
    public float RollingResistance { get; set; } = 0.015f;

    /// <summary>Drag coefficient times frontal area, m².</summary>
    public float DragArea { get; set; } = 0.7f;

    /// <summary>Spin inertia of one wheel, kg·m².</summary>
    public float WheelInertia { get; set; } = 1.2f;

    /// <summary>
    /// Derives the tuning of one car from its stats. <paramref name="wheelRadius"/> and <paramref name="wheelCount"/>
    /// come from the car's wheel parts. A car with no motor keeps a drivetrain with no torque.
    /// </summary>
    public static VehicleTuning FromStats(VehicleStats stats, float wheelRadius, int wheelCount)
    {
        float radius = wheelRadius > 0.05f ? wheelRadius : 0.35f;
        int n = Math.Max(1, wheelCount);
        float mass = stats.MassKg > 1f ? stats.MassKg : 1000f;
        float topSpeed = stats.TopSpeed > 0.5f ? stats.TopSpeed : 25f;
        float idle = 900f;
        float maxRpm = 6500f;

        // Top gear: the redline is reached at the top speed. First gear is 3.2 times the top gear, and the gears in
        // between are geometric, so each shift keeps the engine inside its power band.
        float ratioTop = maxRpm * 2f * MathF.PI * radius / (60f * topSpeed);
        float ratioFirst = ratioTop * 3.2f;
        const int gearCount = 6;
        float[] gears = new float[gearCount];
        for (int k = 0; k < gearCount; k++)
        {
            gears[k] = ratioFirst * MathF.Pow(ratioTop / ratioFirst, k / (float)(gearCount - 1));
        }

        const float efficiency = 0.9f;
        float peakTorque = stats.EngineForce > 0f
            ? stats.EngineForce * radius / (ratioFirst * efficiency)
            : 0f;

        // Brakes: a 0.9 g stop, shared by the wheels.
        float brakeTorque = mass * Gravity * 0.9f * radius / n;

        // Springs: the car sags 6 cm under its own weight, with a damper at 0.8 of critical.
        float springK = (mass * Gravity / n) / 0.06f;
        float springC = 0.8f * MathF.Sqrt(springK * (mass / n));

        return new VehicleTuning
        {
            MassKg = mass,
            EngineForce = stats.EngineForce,
            TopSpeed = topSpeed,
            BoostForce = stats.BoostForce,
            IdleRpm = idle,
            MaxRpm = maxRpm,
            PeakEngineTorque = peakTorque,
            DriveEfficiency = efficiency,
            GearRatios = gears,
            WheelRadius = radius,
            SpringStiffness = springK,
            SpringDamping = springC,
            BrakeTorque = brakeTorque,
            HandbrakeTorque = brakeTorque * 0.8f,
            PeakFriction = stats.Grip > 0f ? stats.Grip : 1f,
        };
    }
}
