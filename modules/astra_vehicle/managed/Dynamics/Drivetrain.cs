using System;

namespace Astra.Vehicles.Dynamics;

/// <summary>
/// Calculates engine speed and torque for a simple automatic drivetrain.
/// </summary>
public sealed class Drivetrain
{
    private const float ShiftDurationSeconds = 0.25f;

    private readonly float _peakTorque;
    private readonly float _idleRpm;
    private readonly float _maxRpm;
    private readonly float[] _gearRatios;
    private readonly float _efficiency;

    private int _gear;
    private float _engineRpm;
    private float _engineTorque;
    private float _shiftTimer;
    private bool _shifting;

    /// <summary>
    /// Creates a drivetrain with the given engine and gear settings.
    /// </summary>
    /// <param name="peakTorque">The engine's peak crank torque in newton-metres.</param>
    /// <param name="idleRpm">The minimum engine speed in revolutions per minute.</param>
    /// <param name="maxRpm">The engine's maximum speed in revolutions per minute.</param>
    /// <param name="gearRatios">The forward gear ratios, from first gear to top gear.</param>
    /// <param name="efficiency">The fraction of crank torque delivered through the drivetrain.</param>
    public Drivetrain(float peakTorque, float idleRpm, float maxRpm, float[] gearRatios, float efficiency)
    {
        _peakTorque = peakTorque;
        _idleRpm = idleRpm;
        _maxRpm = maxRpm;
        _gearRatios = gearRatios;
        _efficiency = efficiency;
        Reset();
    }

    /// <summary>
    /// Gets the current gear index. First gear is zero and reverse is negative one.
    /// </summary>
    public int Gear => _gear;

    /// <summary>
    /// Gets the engine speed in revolutions per minute after the last update.
    /// </summary>
    public float EngineRpm => _engineRpm;

    /// <summary>
    /// Gets the engine crank torque in newton-metres after the last update.
    /// Negative torque represents engine braking.
    /// </summary>
    public float EngineTorque => _engineTorque;

    /// <summary>
    /// Gets whether a gear change is cutting the engine torque.
    /// </summary>
    public bool Shifting => _shifting;

    /// <summary>
    /// Updates engine speed, gear selection, and torque for one time step.
    /// </summary>
    /// <param name="dt">The elapsed time in seconds.</param>
    /// <param name="throttle">The throttle input, with negative values requesting reverse.</param>
    /// <param name="wheelOmega">The driven wheel angular speed in radians per second.</param>
    /// <param name="wheelRadius">The driven wheel radius in metres.</param>
    /// <param name="forwardSpeed">The vehicle's forward speed in metres per second.</param>
    /// <returns>The torque delivered to the driven wheels in newton-metres.</returns>
    public float Update(float dt, float throttle, float wheelOmega, float wheelRadius, float forwardSpeed)
    {
        if (_gearRatios.Length == 0)
        {
            _engineRpm = _idleRpm;
            _engineTorque = 0.0f;
            _shiftTimer = 0.0f;
            _shifting = false;
            return 0.0f;
        }

        if (_gear == -1 && throttle >= 0.0f)
        {
            _gear = 0;
            _shiftTimer = 0.0f;
            _shifting = false;
        }

        if (throttle < -0.01f && forwardSpeed >= 0.5f)
        {
            if (_gear == -1)
            {
                _shiftTimer = 0.0f;
                _shifting = false;
            }
            else
            {
                AdvanceShiftTimer(dt);
            }

            float blockedRatio = GetCurrentRatio();
            _engineRpm = CalculateEngineRpm(wheelOmega, blockedRatio);
            _engineTorque = 0.0f;
            return 0.0f;
        }

        if (throttle < -0.01f && forwardSpeed < 0.5f)
        {
            _gear = -1;
            _shiftTimer = 0.0f;
            _shifting = false;

            float reverseRatio = _gearRatios[0];
            _engineRpm = CalculateEngineRpm(wheelOmega, reverseRatio);
            float reverseTorque = 0.0f;
            if (_engineRpm < 0.6f * _maxRpm)
            {
                float torqueFactor = CalculateTorqueFactor(_engineRpm);
                reverseTorque = -MathF.Abs(throttle) * _peakTorque * 0.6f * torqueFactor;
            }

            _engineTorque = reverseTorque;
            return _engineTorque * reverseRatio * _efficiency;
        }

        if (_gear == -1)
        {
            _shiftTimer = 0.0f;
            _shifting = false;
            float reverseRatio = _gearRatios[0];
            _engineRpm = CalculateEngineRpm(wheelOmega, reverseRatio);
            _engineTorque = 0.0f;
            return 0.0f;
        }

        AdvanceShiftTimer(dt);
        float ratio = GetCurrentRatio();
        _engineRpm = CalculateEngineRpm(wheelOmega, ratio);

        if (!_shifting)
        {
            if (_engineRpm > 0.9f * _maxRpm && _gear < _gearRatios.Length - 1)
            {
                _gear++;
                StartShift();
            }
            else if (_engineRpm < 0.45f * _maxRpm && _gear > 0)
            {
                _gear--;
                StartShift();
            }

            if (_shifting)
            {
                ratio = GetCurrentRatio();
                _engineRpm = CalculateEngineRpm(wheelOmega, ratio);
            }
        }

        if (_shifting)
        {
            _engineTorque = 0.0f;
        }
        else if (throttle >= 0.01f)
        {
            if (_engineRpm >= _maxRpm)
            {
                _engineTorque = 0.0f;
            }
            else
            {
                float torqueFactor = CalculateTorqueFactor(_engineRpm);
                _engineTorque = _peakTorque * torqueFactor * throttle;
            }
        }
        else
        {
            float x = _engineRpm / _maxRpm;
            if (MathF.Abs(throttle) < 0.01f)
            {
                _engineTorque = -0.12f * _peakTorque * x;
            }
            else
            {
                _engineTorque = 0.0f;
            }
        }

        return _engineTorque * ratio * _efficiency;
    }

    /// <summary>
    /// Returns to first gear at idle speed and clears any active shift.
    /// </summary>
    public void Reset()
    {
        _gear = 0;
        _engineRpm = _idleRpm;
        _engineTorque = 0.0f;
        _shiftTimer = 0.0f;
        _shifting = false;
    }

    private void AdvanceShiftTimer(float dt)
    {
        if (_shiftTimer > 0.0f)
        {
            _shiftTimer -= dt;
            if (_shiftTimer < 0.0f)
            {
                _shiftTimer = 0.0f;
            }
        }

        _shifting = _shiftTimer > 0.0f;
    }

    private void StartShift()
    {
        _shiftTimer = ShiftDurationSeconds;
        _shifting = true;
    }

    private float GetCurrentRatio()
    {
        return _gear < 0 ? _gearRatios[0] : _gearRatios[_gear];
    }

    private float CalculateEngineRpm(float wheelOmega, float ratio)
    {
        float rpm = MathF.Abs(wheelOmega) * ratio * 60.0f / (2.0f * MathF.PI);
        return Math.Clamp(rpm, _idleRpm, _maxRpm * 1.05f);
    }

    private float CalculateTorqueFactor(float rpm)
    {
        // A flat torque plateau across the middle of the rev range, so the force holds as the car speeds up in a gear.
        // It rises from idle, and falls off towards the redline.
        float x = rpm / _maxRpm;
        float factor;
        if (x < 0.35f)
        {
            factor = 0.5f + 0.5f * (x / 0.35f);
        }
        else if (x <= 0.85f)
        {
            factor = 1.0f;
        }
        else
        {
            factor = 1.0f - 0.35f * ((x - 0.85f) / 0.15f);
        }

        return Math.Clamp(factor, 0.0f, 1.0f);
    }
}
