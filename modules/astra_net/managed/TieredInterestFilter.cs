namespace Astra.Net;

public enum NetSignificanceTier : byte
{
    T0Hero = 0,
    T1Gpu = 1,
    T2Crowd = 2,
    T3Impostor = 3,
    T4Culled = 4,
}

/// <summary>
/// Spatial + significance-tier interest filter matching WorldMaster T0..T4 tiers.
/// </summary>
public static class TieredInterestFilter
{
    public static int GetCadenceTicks(NetSignificanceTier tier) => tier switch
    {
        NetSignificanceTier.T0Hero => 1,
        NetSignificanceTier.T1Gpu => 2,
        NetSignificanceTier.T2Crowd => 4,
        NetSignificanceTier.T3Impostor => 12,
        _ => 0,
    };

    public static bool ShouldSync(uint tick, NetSignificanceTier tier, float distanceSq, float maxRadiusSq)
    {
        if (tier == NetSignificanceTier.T4Culled || distanceSq > maxRadiusSq)
        {
            return false;
        }
        int cadence = GetCadenceTicks(tier);
        return cadence > 0 && (tick % (uint)cadence) == 0u;
    }
}
