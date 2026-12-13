#nullable enable

using System;

namespace Astra.Vehicles;

/// <summary>
/// The rules of breathing. A breathing entity has air where the body it stands on is breathable, or where it is
/// inside a sealed life capsule. Without air its health drains; it dies when the health runs out.
/// </summary>
public static class VehicleLife
{
    /// <summary>Health a breathing entity starts with.</summary>
    public const float MaxHealth = 100f;

    /// <summary>Health lost per second without air. At full health a breather lasts ten seconds outside air.</summary>
    public const float DrainPerSecond = 10f;

    /// <summary>True when the entity has air: it stands on a breathable body, or inside a sealed capsule.</summary>
    public static bool HasAir(bool breathableBody, bool insideSealedCapsule) => breathableBody || insideSealedCapsule;
}

/// <summary>
/// The health of one breathing entity. Health does not recover on its own: air only stops the drain.
/// </summary>
public struct BreathState
{
    /// <summary>Health from <see cref="VehicleLife.MaxHealth"/> down to 0.</summary>
    public float Health;

    /// <summary>A breather at full health.</summary>
    public BreathState()
    {
        Health = VehicleLife.MaxHealth;
    }

    /// <summary>True until the health runs out.</summary>
    public readonly bool Alive => Health > 0f;

    /// <summary>Advances the drain by <paramref name="dt"/> seconds. Nothing changes while there is air or once dead.</summary>
    public void Step(float dt, bool hasAir)
    {
        if (!Alive || hasAir)
        {
            return;
        }

        Health = MathF.Max(0f, Health - VehicleLife.DrainPerSecond * MathF.Max(0f, dt));
    }
}
