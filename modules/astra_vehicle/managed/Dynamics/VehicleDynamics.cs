using System;
using System.Collections.Generic;
using System.Numerics;

namespace Astra.Vehicles.Dynamics;

/// <summary>
/// The raycast car. Each wheel hangs on a suspension, meets the ground through a magic-formula tire, and takes its
/// share of the drivetrain's torque and the brakes. <see cref="Step"/> returns the forces that act on the body. The
/// caller applies them and integrates the body. This class never moves the body itself.
/// </summary>
public sealed class VehicleDynamics
{
    /// <summary>The rate the wheel spin and the tire forces are integrated at, Hz.</summary>
    private const float SubstepRate = 240f;

    /// <summary>Keeps the slip ratio finite at low speed, m/s.</summary>
    private const float SlipSpeedFloor = 0.3f;

    /// <summary>Below this spin, the brake torque ramps down, so a stopped wheel does not chatter, rad/s.</summary>
    private const float SpinLockSpeed = 0.5f;

    /// <summary>Above this forward speed, the reverse key brakes instead of driving backwards, m/s.</summary>
    private const float ReverseBrakeSpeed = 0.5f;

    /// <summary>Below this speed the rolling resistance is not applied, m/s.</summary>
    private const float RollingSpeed = 0.01f;

    private readonly VehicleTuning _tuning;
    private readonly WheelSpec[] _wheels;
    private readonly Suspension[] _suspension;
    private readonly float[] _inertia;
    private readonly float[] _spin;
    private readonly float[] _load;
    private readonly GroundHit[] _hits;
    private readonly Vector3[] _mount;
    private readonly Vector3[] _contact;
    private readonly Vector3[] _forceSum;
    private readonly WheelTelemetry[] _telemetry;
    private readonly Drivetrain _drivetrain;
    private readonly int _drivenCount;
    private float _steerAngle;
    private float _forwardSpeed;

    /// <summary>What each wheel did in the last step.</summary>
    public IReadOnlyList<WheelTelemetry> Wheels => _telemetry;

    /// <summary>The gear in use, 0 first, -1 reverse.</summary>
    public int Gear => _drivetrain.Gear;

    /// <summary>The engine speed after the last step, rpm.</summary>
    public float EngineRpm => _drivetrain.EngineRpm;

    /// <summary>The speed along the car's forward (+Z), after the last step, m/s.</summary>
    public float ForwardSpeed => _forwardSpeed;

    /// <summary>
    /// Creates the car from its tuning and its wheels. The wheel order is kept: <see cref="Wheels"/> has the same
    /// order as <paramref name="wheels"/>.
    /// </summary>
    public VehicleDynamics(VehicleTuning tuning, IReadOnlyList<WheelSpec> wheels)
    {
        ArgumentNullException.ThrowIfNull(tuning);
        ArgumentNullException.ThrowIfNull(wheels);

        _tuning = tuning;
        int n = wheels.Count;
        _wheels = new WheelSpec[n];
        _suspension = new Suspension[n];
        _inertia = new float[n];
        _spin = new float[n];
        _load = new float[n];
        _hits = new GroundHit[n];
        _mount = new Vector3[n];
        _contact = new Vector3[n];
        _forceSum = new Vector3[n];
        _telemetry = new WheelTelemetry[n];

        for (int i = 0; i < n; i++)
        {
            WheelSpec w = wheels[i] ?? throw new ArgumentException("A wheel is null.", nameof(wheels));
            _wheels[i] = w;
            _suspension[i] = new Suspension(tuning.SuspensionRest, tuning.SuspensionTravel, tuning.SpringStiffness, tuning.SpringDamping);
            // A solid wheel's spin inertia: half m r².
            _inertia[i] = Math.Max(0.05f, 0.5f * w.WheelMassKg * w.Radius * w.Radius);
            if (w.Driven)
            {
                _drivenCount++;
            }
        }

        _drivetrain = new Drivetrain(tuning.PeakEngineTorque, tuning.IdleRpm, tuning.MaxRpm, tuning.GearRatios, tuning.DriveEfficiency);
    }

    /// <summary>Puts the car back to rest: springs at rest, wheels stopped, first gear at idle.</summary>
    public void Reset()
    {
        for (int i = 0; i < _wheels.Length; i++)
        {
            _suspension[i].Reset();
            _spin[i] = 0f;
            _load[i] = 0f;
            _hits[i] = default;
            _mount[i] = Vector3.Zero;
            _contact[i] = Vector3.Zero;
            _forceSum[i] = Vector3.Zero;
            _telemetry[i] = default;
        }

        _drivetrain.Reset();
        _steerAngle = 0f;
        _forwardSpeed = 0f;
    }

    /// <summary>
    /// Advances the car by <paramref name="dt"/> seconds. <paramref name="forces"/> is cleared and then filled with the
    /// forces to apply to the body this step, each at a world point, in newtons.
    /// </summary>
    /// <param name="dt">The step, seconds. Nothing happens when it is not positive.</param>
    /// <param name="bodyState">The body at the start of the step.</param>
    /// <param name="controls">The driver's controls.</param>
    /// <param name="probe">The ground under the wheels.</param>
    /// <param name="forces">Receives the forces to apply.</param>
    public void Step(float dt, in BodyState bodyState, in VehicleInput controls, IWheelProbe probe, List<AppliedForce> forces)
    {
        ArgumentNullException.ThrowIfNull(probe);
        ArgumentNullException.ThrowIfNull(forces);
        forces.Clear();
        if (dt <= 0f || _wheels.Length == 0)
        {
            return;
        }

        BodyState body = bodyState;
        VehicleInput input = controls;
        Quaternion q = body.Rotation;
        Vector3 up = Vector3.Transform(Vector3.UnitY, q);
        Vector3 down = -up;
        Vector3 forward = Vector3.Transform(Vector3.UnitZ, q);
        Vector3 velocity = body.LinearVelocity;
        Vector3 bodySpin = body.AngularVelocity;
        Vector3 com = body.CenterOfMass;
        float speed = velocity.Length();
        float forwardSpeed = Vector3.Dot(velocity, forward);
        _forwardSpeed = forwardSpeed;

        float throttle = Clamp(input.Throttle, -1f, 1f);
        float brake = Clamp(input.Brake, 0f, 1f);
        float handbrake = Clamp(input.Handbrake, 0f, 1f);
        float boost = Clamp(input.Boost, 0f, 1f);

        // Reverse while still moving forward brakes first. The engine does nothing until the car has stopped.
        float driveThrottle = throttle;
        if (throttle < -0.01f && forwardSpeed > ReverseBrakeSpeed)
        {
            brake = Math.Max(brake, -throttle);
            driveThrottle = 0f;
        }

        // Steering: the limit shrinks with speed, and the angle follows its target at a limited rate.
        float falloff = _tuning.SteerFalloffSpeed > 1e-4f ? speed / _tuning.SteerFalloffSpeed : 0f;
        float steerLimit = _tuning.MaxSteer / (1f + falloff * falloff);
        _steerAngle = MoveTowards(_steerAngle, Clamp(input.Steer, -1f, 1f) * steerLimit, _tuning.SteerRate * dt);

        // Suspension: one ray per wheel, straight down the body's own up.
        int groundedCount = 0;
        for (int i = 0; i < _wheels.Length; i++)
        {
            WheelSpec w = _wheels[i];
            Vector3 mount = body.Position + Vector3.Transform(w.MountLocal, q);
            _mount[i] = mount;
            float maxLength = _tuning.SuspensionRest + w.Radius + _tuning.SuspensionTravel;
            GroundHit hit = probe.Cast(mount, down, maxLength);
            _hits[i] = hit;
            _load[i] = _suspension[i].Step(dt, hit.Hit ? hit.Distance : -1f, w.Radius);
            if (hit.Hit && _load[i] > 0f)
            {
                groundedCount++;
            }
        }

        // Drivetrain: one torque for all the driven wheels, from their average spin. Shared out equally (an open
        // differential).
        float driveTotal = 0f;
        if (_drivenCount > 0)
        {
            float spinSum = 0f;
            for (int i = 0; i < _wheels.Length; i++)
            {
                if (_wheels[i].Driven)
                {
                    spinSum += _spin[i];
                }
            }

            driveTotal = _drivetrain.Update(dt, driveThrottle, spinSum / _drivenCount, _tuning.WheelRadius, forwardSpeed);
        }

        float driveShare = _drivenCount > 0 ? driveTotal / _drivenCount : 0f;

        // Wheels and tires: several substeps, so the wheel spin stays stable on stiff tires.
        int steps = Math.Max(1, (int)MathF.Ceiling(dt * SubstepRate));
        float h = dt / steps;
        for (int i = 0; i < _wheels.Length; i++)
        {
            _forceSum[i] = Vector3.Zero;
        }

        for (int s = 0; s < steps; s++)
        {
            for (int i = 0; i < _wheels.Length; i++)
            {
                StepWheel(i);
            }
        }

        // The forces for the body: the average over the step, at each contact point.
        for (int i = 0; i < _wheels.Length; i++)
        {
            if (_telemetry[i].Grounded)
            {
                forces.Add(new AppliedForce(_contact[i], _forceSum[i] / dt));
            }
        }

        if (boost > 0f && _tuning.BoostForce > 0f && groundedCount > 0)
        {
            forces.Add(new AppliedForce(com, forward * (_tuning.BoostForce * boost)));
        }

        if (speed > 0f)
        {
            // Air drag on the whole body. Rolling resistance is on each tire.
            forces.Add(new AppliedForce(com, -0.5f * VehicleTuning.AirDensity * _tuning.DragArea * speed * velocity));
        }

        void StepWheel(int i)
        {
            WheelSpec w = _wheels[i];
            GroundHit hit = _hits[i];
            float load = _load[i];
            bool touching = hit.Hit && load > 0f;
            float radius = w.Radius;
            float steer = w.Steered ? _steerAngle : 0f;

            // A driven wheel in the air takes no drive, so it cannot hand its spin back on landing.
            float driveT = w.Driven && touching ? driveShare : 0f;
            float brakeT = brake * _tuning.BrakeTorque + (w.Handbraked ? handbrake * _tuning.HandbrakeTorque : 0f);
            float omega = _spin[i];
            float inertia = _inertia[i];

            // The brake ramps down below SpinLockSpeed. It is a smooth stand-in for the sign of the spin.
            float brakeTerm = brakeT * Clamp(omega / SpinLockSpeed, -1f, 1f);

            if (!touching)
            {
                float freeSpin = omega + (driveT - brakeTerm) / inertia * h;
                if (omega * freeSpin < 0f)
                {
                    freeSpin = 0f;
                }

                _spin[i] = freeSpin;
                _telemetry[i] = new WheelTelemetry
                {
                    Grounded = false,
                    ContactPoint = _mount[i] + down * (_tuning.SuspensionRest + radius),
                    Compression = _suspension[i].Compression,
                    Load = 0f,
                    AngularVelocity = freeSpin,
                    SteerAngle = steer,
                    DriveTorque = driveT,
                    BrakeTorque = brakeT,
                };
                return;
            }

            // The wheel's frame on the ground: the heading turned by the steering, projected onto the surface.
            Vector3 normal = hit.Normal.LengthSquared() > 1e-8f ? Vector3.Normalize(hit.Normal) : up;
            Quaternion steerRot = Quaternion.CreateFromAxisAngle(Vector3.UnitY, steer);
            Vector3 headingBody = Vector3.Transform(Vector3.Transform(Vector3.UnitZ, steerRot), q);
            Vector3 headingOnGround = headingBody - normal * Vector3.Dot(headingBody, normal);
            Vector3 forwardWheel = headingOnGround.LengthSquared() > 1e-8f
                ? Vector3.Normalize(headingOnGround)
                : Vector3.Normalize(forward - normal * Vector3.Dot(forward, normal));
            Vector3 rightWheel = Vector3.Normalize(Vector3.Cross(normal, forwardWheel));

            // The slip of the contact point, from the body's motion there.
            Vector3 contact = hit.Point;
            Vector3 lever = contact - com;
            Vector3 contactVelocity = velocity + Vector3.Cross(bodySpin, lever);
            float vx = Vector3.Dot(contactVelocity, forwardWheel);
            float vy = Vector3.Dot(contactVelocity, rightWheel);
            float denom = MathF.Max(MathF.Abs(vx), SlipSpeedFloor);
            float friction = hit.Friction * _tuning.PeakFriction;

            // The spin, solved implicitly with the linear slip stiffness, so a stiff tire cannot blow it up.
            float kLong = _tuning.LongitudinalStiffnessPerLoad * load;
            float r = radius;
            float a = inertia / h + kLong * r * r / denom;
            float b = inertia / h * omega + driveT - brakeTerm + kLong * r * vx / denom;
            float newSpin = b / a;
            if (omega * newSpin < 0f)
            {
                newSpin = 0f;
            }

            float slipRatio = (newSpin * r - vx) / denom;
            float slipAngle = MathF.Atan2(vy, denom);
            (float fx, float fy) = TireModel.Forces(new TireInput(
                load,
                slipRatio,
                slipAngle,
                0f,
                friction,
                _tuning.CorneringStiffnessPerLoad,
                _tuning.LongitudinalStiffnessPerLoad));

            if (MathF.Abs(vx) > RollingSpeed)
            {
                fx -= MathF.Sign(vx) * _tuning.RollingResistance * load;
            }

            Vector3 tireForce = forwardWheel * fx + rightWheel * fy + normal * load;
            _forceSum[i] += tireForce * h;
            _spin[i] = newSpin;
            _contact[i] = contact;
            _telemetry[i] = new WheelTelemetry
            {
                Grounded = true,
                ContactPoint = contact,
                Compression = _suspension[i].Compression,
                Load = load,
                AngularVelocity = newSpin,
                SlipRatio = slipRatio,
                SlipAngle = slipAngle,
                SteerAngle = steer,
                LongitudinalForce = fx,
                LateralForce = fy,
                DriveTorque = driveT,
                BrakeTorque = brakeT,
            };
        }
    }

    private static float Clamp(float value, float low, float high) =>
        value < low ? low : (value > high ? high : value);

    private static float MoveTowards(float current, float target, float maxDelta)
    {
        float delta = target - current;
        if (MathF.Abs(delta) <= maxDelta)
        {
            return target;
        }

        return current + MathF.Sign(delta) * maxDelta;
    }
}
