#nullable enable

using System;

namespace Astra.Vehicles.Dynamics;

/// <summary>
/// Models a vehicle suspension spring and damper in SI units.
/// </summary>
public sealed class Suspension
{
    private readonly float _restLength;
    private readonly float _travel;
    private readonly float _stiffness;
    private readonly float _damping;
    private float _compression;
    private float _load;
    private bool _grounded;
    private float _previousCompression;

    /// <summary>
    /// Creates a suspension with the supplied spring and damper settings.
    /// </summary>
    /// <param name="restLength">The suspension's rest length in metres.</param>
    /// <param name="travel">The maximum suspension travel in metres.</param>
    /// <param name="stiffness">The spring stiffness in newtons per metre.</param>
    /// <param name="damping">The damper coefficient in newton-seconds per metre.</param>
    public Suspension(float restLength, float travel, float stiffness, float damping)
    {
        _restLength = restLength;
        _travel = travel;
        _stiffness = stiffness;
        _damping = damping;
    }

    /// <summary>
    /// Gets the current suspension compression in metres, where positive values mean compressed.
    /// </summary>
    public float Compression => _compression;

    /// <summary>
    /// Gets the current suspension load in newtons. This value is never negative.
    /// </summary>
    public float Load => _load;

    /// <summary>
    /// Gets whether the most recent step detected a ground hit.
    /// </summary>
    public bool Grounded => _grounded;

    /// <summary>
    /// Advances the suspension state and returns its load in newtons.
    /// </summary>
    /// <param name="dt">The elapsed time in seconds.</param>
    /// <param name="rayDistance">The ground ray distance in metres, or a negative value when there is no hit.</param>
    /// <param name="wheelRadius">The wheel radius in metres.</param>
    /// <returns>The suspension load in newtons.</returns>
    public float Step(float dt, float rayDistance, float wheelRadius)
    {
        if (dt <= 0f)
        {
            return _load;
        }

        if (rayDistance < 0f)
        {
            _grounded = false;
            _load = 0f;
            _compression = -_travel;
            _previousCompression = -_travel;
            return _load;
        }

        float length = rayDistance - wheelRadius;
        float compression = _restLength - length;
        float velocity = (compression - _previousCompression) / dt;
        float force = _stiffness * compression;

        if (velocity > 0f)
        {
            force += _damping * velocity;
        }
        else
        {
            force += 0.6f * _damping * velocity;
        }

        if (compression > _travel)
        {
            force += 3f * _stiffness * (compression - _travel);
        }

        _load = Math.Max(0f, force);
        _grounded = true;
        _compression = Math.Clamp(compression, -_travel, _travel);
        _previousCompression = compression;
        return _load;
    }

    /// <summary>
    /// Resets compression and load to zero and clears the previous step state.
    /// </summary>
    public void Reset()
    {
        _compression = 0f;
        _load = 0f;
        _previousCompression = 0f;
        _grounded = false;
    }
}
