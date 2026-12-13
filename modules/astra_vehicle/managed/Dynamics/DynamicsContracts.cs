using System.Collections.Generic;
using System.Numerics;

namespace Astra.Vehicles.Dynamics;

/// <summary>One ray from a wheel mount towards the ground.</summary>
/// <param name="Hit">True when the ray met the ground within its length.</param>
/// <param name="Point">The world point of the hit.</param>
/// <param name="Normal">The unit surface normal at the hit, pointing away from the ground.</param>
/// <param name="Distance">Distance from the ray origin to the hit, metres.</param>
/// <param name="Friction">Surface friction multiplier. 1 for a normal surface.</param>
public readonly record struct GroundHit(bool Hit, Vector3 Point, Vector3 Normal, float Distance, float Friction);

/// <summary>
/// The ground under the car. The engine adapter answers with a physics raycast; the tests answer with a plane.
/// </summary>
public interface IWheelProbe
{
    /// <summary>
    /// Casts from <paramref name="origin"/> along <paramref name="direction"/> (unit length, world space) for at most
    /// <paramref name="maxLength"/> metres. The probe must ignore the car's own colliders.
    /// </summary>
    GroundHit Cast(Vector3 origin, Vector3 direction, float maxLength);
}

/// <summary>The car body in world space, as the simulation reads it at the start of a step.</summary>
/// <param name="Position">The world position of the body origin.</param>
/// <param name="Rotation">The world rotation of the body.</param>
/// <param name="CenterOfMass">The world position of the centre of mass.</param>
/// <param name="LinearVelocity">The linear velocity of the centre of mass, m/s.</param>
/// <param name="AngularVelocity">The angular velocity, rad/s.</param>
public readonly record struct BodyState(
    Vector3 Position,
    Quaternion Rotation,
    Vector3 CenterOfMass,
    Vector3 LinearVelocity,
    Vector3 AngularVelocity);

/// <summary>A force the simulation wants on the body, at a world point, in newtons.</summary>
public readonly record struct AppliedForce(Vector3 Point, Vector3 Force);

/// <summary>
/// The driver's controls. Throttle and steer are -1..1 (negative throttle reverses, negative steer turns left).
/// Brake, handbrake and boost are 0..1.
/// </summary>
public struct VehicleInput
{
    public float Throttle;
    public float Steer;
    public float Brake;
    public float Handbrake;
    public float Boost;
}

/// <summary>Where one wheel attaches to the body, and what it does.</summary>
public sealed class WheelSpec
{
    /// <summary>The suspension attachment point in the body's local frame, metres from the body origin.</summary>
    public Vector3 MountLocal { get; init; }

    /// <summary>Tire radius, metres.</summary>
    public float Radius { get; init; } = 0.35f;

    /// <summary>Wheel mass used for its spin inertia, kg.</summary>
    public float WheelMassKg { get; init; } = 20f;

    /// <summary>True when the wheel turns with the steering.</summary>
    public bool Steered { get; init; }

    /// <summary>True when the engine drives the wheel.</summary>
    public bool Driven { get; init; }

    /// <summary>True when the handbrake acts on the wheel.</summary>
    public bool Handbraked { get; init; }
}

/// <summary>What one wheel did in the last step. For the lab, the HUD and the tests.</summary>
public struct WheelTelemetry
{
    public bool Grounded;
    public Vector3 ContactPoint;
    /// <summary>Metres the suspension is compressed. Positive is compressed.</summary>
    public float Compression;
    /// <summary>Normal load on the tire, newtons. Never negative.</summary>
    public float Load;
    /// <summary>Spin of the wheel, rad/s. Positive rolls the car forward.</summary>
    public float AngularVelocity;
    /// <summary>Longitudinal slip ratio, dimensionless. Positive when the wheel spins faster than the ground.</summary>
    public float SlipRatio;
    /// <summary>Slip angle, radians.</summary>
    public float SlipAngle;
    /// <summary>The steering angle of the wheel, radians. Positive turns the nose towards the body's +X.</summary>
    public float SteerAngle;
    /// <summary>Longitudinal tire force, newtons. Positive pushes the car forward.</summary>
    public float LongitudinalForce;
    /// <summary>Lateral tire force, newtons. Opposes the slip.</summary>
    public float LateralForce;
    /// <summary>Drive torque the engine gave this wheel last step, N·m. Positive drives forward.</summary>
    public float DriveTorque;
    /// <summary>Brake torque on this wheel last step, N·m. Always opposes the spin.</summary>
    public float BrakeTorque;
}

/// <summary>The inputs of the magic-formula tire model, one wheel, one step.</summary>
/// <param name="Load">Normal load, newtons. Zero or less means no force.</param>
/// <param name="SlipRatio">Longitudinal slip ratio, dimensionless.</param>
/// <param name="SlipAngle">Slip angle, radians.</param>
/// <param name="Camber">Camber angle, radians. Zero on the current cars.</param>
/// <param name="Friction">Peak friction coefficient of the tire on this surface.</param>
/// <param name="CorneringStiffnessPerLoad">Cornering stiffness divided by the load, per radian.</param>
/// <param name="LongitudinalStiffnessPerLoad">Longitudinal stiffness divided by the load, per unit slip ratio.</param>
public readonly record struct TireInput(
    float Load,
    float SlipRatio,
    float SlipAngle,
    float Camber,
    float Friction,
    float CorneringStiffnessPerLoad,
    float LongitudinalStiffnessPerLoad);
