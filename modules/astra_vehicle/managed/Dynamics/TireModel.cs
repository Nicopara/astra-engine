using System;
using System.Numerics;

namespace Astra.Vehicles.Dynamics;

/// <summary>Computes tire forces; Fx drives forward for positive SlipRatio, and Fy opposes SlipAngle.</summary>
public static class TireModel
{
    private const float CamberThrustPerLoad = 0.1f;

    /// <summary>Returns longitudinal and lateral forces, with Fx positive for positive SlipRatio and Fy opposing SlipAngle.</summary>
    public static (float Fx, float Fy) Forces(in TireInput t)
    {
        if (t.Load <= 0f || t.Friction <= 0f)
        {
            return (0f, 0f);
        }

        float d = t.Friction * t.Load;

        float longitudinalX = t.SlipRatio;
        float longitudinalC = 1.65f;
        float longitudinalE = -0.5f;
        float longitudinalCx = t.LongitudinalStiffnessPerLoad * t.Load;
        float longitudinalB = longitudinalCx / (longitudinalC * d);
        float longitudinalBx = longitudinalB * longitudinalX;
        float fx = d * MathF.Sin(longitudinalC * MathF.Atan(
            longitudinalBx - longitudinalE * (longitudinalBx - MathF.Atan(longitudinalBx))));

        float lateralX = t.SlipAngle;
        float lateralC = 1.3f;
        float lateralE = -1.0f;
        float lateralCa = t.CorneringStiffnessPerLoad * t.Load;
        float lateralB = lateralCa / (lateralC * d);
        float lateralBx = lateralB * lateralX;
        float fy = -d * MathF.Sin(lateralC * MathF.Atan(
            lateralBx - lateralE * (lateralBx - MathF.Atan(lateralBx))));

        fy += CamberThrustPerLoad * t.Camber * t.Load;

        float magnitude = MathF.Sqrt(fx * fx + fy * fy);
        if (magnitude > d && magnitude > 0f)
        {
            float scale = d / magnitude;
            fx *= scale;
            fy *= scale;
        }

        return (fx, fy);
    }
}
