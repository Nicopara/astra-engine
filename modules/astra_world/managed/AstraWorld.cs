#nullable enable
using System;
using System.Numerics;

namespace Astra.World;

public static unsafe class AstraWorldSystem
{
    public static bool IsNativeAvailable => AstraWorldAbi.IsAvailable;

    public static AstraWorldRebaseResult CheckRebase(
        AstraWorldSectorCoord currentOrigin,
        Vector3 anchorLocalPos,
        double sectorSizeM = 128.0,
        int thresholdSectors = 2)
    {
        if (AstraWorldAbi.IsAvailable)
        {
            return AstraWorldAbi.CheckRebaseFn(
                currentOrigin, anchorLocalPos.X, anchorLocalPos.Y, anchorLocalPos.Z, sectorSizeM, thresholdSectors);
        }

        return CheckRebaseManaged(currentOrigin, anchorLocalPos.X, anchorLocalPos.Y, anchorLocalPos.Z, sectorSizeM, thresholdSectors);
    }

    internal static AstraWorldRebaseResult CheckRebaseManaged(
        AstraWorldSectorCoord currentOrigin,
        float anchorLocalX, float anchorLocalY, float anchorLocalZ,
        double sectorSizeM,
        int thresholdSectors)
    {
        double sec = Math.Clamp(sectorSizeM, 16.0, 4096.0);
        double thresh = Math.Max(1, thresholdSectors) * sec;
        long dx = Math.Abs(anchorLocalX) >= thresh ? (long)Math.Floor(anchorLocalX / sec) : 0;
        long dy = Math.Abs(anchorLocalY) >= thresh ? (long)Math.Floor(anchorLocalY / sec) : 0;
        long dz = Math.Abs(anchorLocalZ) >= thresh ? (long)Math.Floor(anchorLocalZ / sec) : 0;

        if (dx == 0 && dy == 0 && dz == 0)
            return new AstraWorldRebaseResult { NewOrigin = currentOrigin };

        return new AstraWorldRebaseResult
        {
            Rebased = 1,
            NewOrigin = new AstraWorldSectorCoord { Sx = currentOrigin.Sx + dx, Sy = currentOrigin.Sy + dy, Sz = currentOrigin.Sz + dz },
            ShiftX = (float)(-dx * sec),
            ShiftY = (float)(-dy * sec),
            ShiftZ = (float)(-dz * sec),
        };
    }

    public static Vector3 AbsToLocal(AstraWorldSectorCoord origin, double sectorSizeM, double absX, double absY, double absZ)
    {
        if (AstraWorldAbi.IsAvailable)
        {
            float lx = 0, ly = 0, lz = 0;
            AstraWorldAbi.AbsToLocalFn(origin, sectorSizeM, absX, absY, absZ, &lx, &ly, &lz);
            return new Vector3(lx, ly, lz);
        }
        return AbsToLocalManaged(origin, sectorSizeM, absX, absY, absZ);
    }

    internal static Vector3 AbsToLocalManaged(AstraWorldSectorCoord origin, double sectorSizeM, double absX, double absY, double absZ)
    {
        double sec = Math.Clamp(sectorSizeM, 16.0, 4096.0);
        return new Vector3((float)(absX - origin.Sx * sec), (float)(absY - origin.Sy * sec), (float)(absZ - origin.Sz * sec));
    }

    public static int ScatterSector(
        long sectorX, long sectorZ, double sectorSizeM, int gridDim, float jitter01, uint worldSeed, Span<AstraWorldPcgPoint> outPoints)
    {
        if (outPoints.IsEmpty || gridDim <= 0) return 0;
        if (AstraWorldAbi.IsAvailable)
        {
            fixed (AstraWorldPcgPoint* p = outPoints)
            {
                return AstraWorldAbi.ScatterSectorFn(sectorX, sectorZ, sectorSizeM, gridDim, jitter01, worldSeed, p, outPoints.Length);
            }
        }

        return ScatterSectorManaged(sectorX, sectorZ, sectorSizeM, gridDim, jitter01, worldSeed, outPoints);
    }

    internal static int ScatterSectorManaged(
        long sectorX, long sectorZ, double sectorSizeM, int gridDim, float jitter01, uint worldSeed, Span<AstraWorldPcgPoint> outPoints)
    {
        if (outPoints.IsEmpty || gridDim <= 0) return 0;
        int dim = Math.Clamp(gridDim, 1, 64);
        double sec = Math.Clamp(sectorSizeM, 16.0, 4096.0);
        double cell = sec / dim;
        float jit = Math.Clamp(jitter01, 0f, 0.95f);
        double baseX = sectorX * sec, baseZ = sectorZ * sec;

        int written = 0;
        for (int z = 0; z < dim && written < outPoints.Length; z++)
        {
            for (int x = 0; x < dim && written < outPoints.Length; x++)
            {
                uint h0 = HashU32((ulong)sectorX, (ulong)sectorZ, (ulong)(z * dim + x), worldSeed);
                uint h1 = HashU32(h0, (ulong)x, (ulong)z, worldSeed ^ 0xA5A5A5A5U);
                float ox = 0.5f + (HashF01(h0) - 0.5f) * jit;
                float oz = 0.5f + (HashF01(h1) - 0.5f) * jit;
                outPoints[written++] = new AstraWorldPcgPoint
                {
                    AbsX = baseX + (x + ox) * cell,
                    AbsY = 0.0,
                    AbsZ = baseZ + (z + oz) * cell,
                    YawRad = HashF01(h0 ^ h1) * (MathF.PI * 2f),
                    Scale = 0.75f + HashF01(h1 >> 4) * 0.55f,
                    Variant = h0 & 7U,
                    Seed = h0,
                };
            }
        }
        return written;
    }

    public static int GenerateUndergroundPoints(
        long sectorX, long sectorZ, double sectorSizeM, float minDepthM, float maxDepthM, int count, uint worldSeed, Span<AstraWorldPcgPoint> outPoints)
    {
        if (outPoints.IsEmpty || count <= 0) return 0;
        if (AstraWorldAbi.IsAvailable)
        {
            fixed (AstraWorldPcgPoint* p = outPoints)
            {
                return AstraWorldAbi.GenerateUndergroundFn(sectorX, sectorZ, sectorSizeM, minDepthM, maxDepthM, count, worldSeed, p, outPoints.Length);
            }
        }

        return GenerateUndergroundPointsManaged(sectorX, sectorZ, sectorSizeM, minDepthM, maxDepthM, count, worldSeed, outPoints);
    }

    internal static int GenerateUndergroundPointsManaged(
        long sectorX, long sectorZ, double sectorSizeM, float minDepthM, float maxDepthM, int count, uint worldSeed, Span<AstraWorldPcgPoint> outPoints)
    {
        if (outPoints.IsEmpty || count <= 0) return 0;
        int n = Math.Min(count, outPoints.Length);
        double sec = Math.Clamp(sectorSizeM, 16.0, 4096.0);
        float dMin = MathF.Max(0.5f, minDepthM);
        float dMax = MathF.Max(dMin + 0.5f, maxDepthM);
        double baseX = sectorX * sec, baseZ = sectorZ * sec;

        for (int i = 0; i < n; i++)
        {
            uint h0 = HashU32((ulong)sectorX, (ulong)sectorZ, (ulong)i, worldSeed ^ 0x55AA55AAU);
            uint h1 = HashU32(h0, (ulong)i, 0x1337UL, worldSeed);
            outPoints[i] = new AstraWorldPcgPoint
            {
                AbsX = baseX + HashF01(h0) * sec,
                AbsY = -(dMin + HashF01(h0 ^ h1) * (dMax - dMin)),
                AbsZ = baseZ + HashF01(h1) * sec,
                YawRad = HashF01(h0 >> 3) * (MathF.PI * 2f),
                Scale = 0.8f + HashF01(h1 >> 3) * 0.5f,
                Variant = h1 & 3U,
                Seed = h0,
            };
        }
        return n;
    }

    private static uint HashU32(ulong a, ulong b, ulong c, uint seed)
    {
        ulong h = a * 0x9e3779b97f4a7c15UL ^ b * 0xbf58476d1ce4e5b9UL ^ c * 0x94d049bb133111ebUL ^ seed * 0x517cc1b727220a95UL;
        h = (h ^ (h >> 30)) * 0xbf58476d1ce4e5b9UL;
        h = (h ^ (h >> 27)) * 0x94d049bb133111ebUL;
        h ^= h >> 31;
        return (uint)(h & 0xFFFFFFFFU);
    }

    private static float HashF01(uint h) => (h & 0x00FFFFFFU) / (float)0x01000000U;

    private static ulong SplitMix64(ulong x)
    {
        x += 0x9e3779b97f4a7c15UL;
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9UL;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebUL;
        return x ^ (x >> 31);
    }

    public static ulong ParseSeed(string? text)
    {
        if (AstraWorldAbi.HasSeedHierarchy)
        {
            byte[] utf8 = System.Text.Encoding.UTF8.GetBytes((text ?? string.Empty) + "\0");
            fixed (byte* p = utf8)
            {
                return AstraWorldAbi.ParseSeedFn(p);
            }
        }
        return ParseSeedManaged(text);
    }

    internal static ulong ParseSeedManaged(string? text)
    {
        string s = (text ?? string.Empty).Trim();
        if (s.Length == 0) return 0x9e3779b97f4a7c15UL;
        if (long.TryParse(s, out long sv)) return (ulong)sv;
        if (ulong.TryParse(s, out ulong uv)) return uv;
        ulong h = 14695981039346656037UL;
        foreach (byte b in System.Text.Encoding.UTF8.GetBytes(s))
        {
            h ^= b;
            h *= 1099511628211UL;
        }
        return SplitMix64(h);
    }

    public static ulong DeriveSeed(ulong parentSeed, ulong saltA, ulong saltB = 0, ulong saltC = 0)
    {
        if (AstraWorldAbi.HasSeedHierarchy)
            return AstraWorldAbi.DeriveSeedFn(parentSeed, saltA, saltB, saltC);
        return DeriveSeedManaged(parentSeed, saltA, saltB, saltC);
    }

    internal static ulong DeriveSeedManaged(ulong parentSeed, ulong saltA, ulong saltB, ulong saltC)
    {
        ulong s = SplitMix64(parentSeed ^ (saltA * 0x9e3779b97f4a7c15UL));
        s = SplitMix64(s ^ (saltB * 0xbf58476d1ce4e5b9UL));
        return SplitMix64(s ^ (saltC * 0x94d049bb133111ebUL));
    }

    public static ulong HashPlanetAddress(in AstraWorldPlanetAddress addr)
    {
        if (AstraWorldAbi.HasSeedHierarchy)
        {
            fixed (AstraWorldPlanetAddress* p = &addr)
                return AstraWorldAbi.PlanetAddressHashFn(p);
        }
        return HashPlanetAddressManaged(addr);
    }

    internal static ulong HashPlanetAddressManaged(in AstraWorldPlanetAddress addr)
    {
        ulong s = SplitMix64(addr.UniverseSeed ^ ((ulong)addr.GalaxyId * 0x517cc1b727220a95UL));
        s = DeriveSeedManaged(s, (uint)addr.SysX, (uint)addr.SysY, (uint)addr.SysZ);
        return SplitMix64(s ^ ((ulong)addr.PlanetIndex * 0xd6e8feb86659fd93UL));
    }

    public static string FormatPortalCode(in AstraWorldPlanetAddress addr)
    {
        if (AstraWorldAbi.HasSeedHierarchy)
        {
            byte* buf = stackalloc byte[32];
            fixed (AstraWorldPlanetAddress* p = &addr)
            {
                int n = AstraWorldAbi.FormatPortalCodeFn(p, buf, 32);
                if (n > 0) return System.Text.Encoding.UTF8.GetString(buf, n);
            }
        }
        return FormatPortalCodeManaged(addr);
    }

    internal static string FormatPortalCodeManaged(in AstraWorldPlanetAddress addr)
    {
        ushort g = (ushort)(addr.GalaxyId & 0xFFFFU);
        ushort x = (ushort)(short)Math.Clamp(addr.SysX, -32768, 32767);
        ushort y = (ushort)(short)Math.Clamp(addr.SysY, -32768, 32767);
        ushort z = (ushort)(short)Math.Clamp(addr.SysZ, -32768, 32767);
        byte pl = (byte)(addr.PlanetIndex & 0xFFU);
        return $"{g:X4}-{x:X4}-{y:X4}-{z:X4}-{pl:X2}";
    }

    public static bool TryParsePortalCode(string? code, ulong universeSeed, out AstraWorldPlanetAddress addr)
    {
        addr = default;
        if (string.IsNullOrWhiteSpace(code)) return false;
        if (AstraWorldAbi.HasSeedHierarchy)
        {
            byte[] utf8 = System.Text.Encoding.UTF8.GetBytes(code + "\0");
            fixed (byte* p = utf8)
            fixed (AstraWorldPlanetAddress* oa = &addr)
            {
                return AstraWorldAbi.ParsePortalCodeFn(p, universeSeed, oa) != 0;
            }
        }
        return TryParsePortalCodeManaged(code, universeSeed, out addr);
    }

    internal static bool TryParsePortalCodeManaged(string? code, ulong universeSeed, out AstraWorldPlanetAddress addr)
    {
        addr = default;
        if (string.IsNullOrWhiteSpace(code)) return false;
        string clean = code.Replace("-", "").Trim();
        if (clean.Length != 18) return false;
        if (!ushort.TryParse(clean[0..4], System.Globalization.NumberStyles.HexNumber, null, out ushort g) ||
            !ushort.TryParse(clean[4..8], System.Globalization.NumberStyles.HexNumber, null, out ushort x) ||
            !ushort.TryParse(clean[8..12], System.Globalization.NumberStyles.HexNumber, null, out ushort y) ||
            !ushort.TryParse(clean[12..16], System.Globalization.NumberStyles.HexNumber, null, out ushort z) ||
            !byte.TryParse(clean[16..18], System.Globalization.NumberStyles.HexNumber, null, out byte pl))
            return false;
        addr = new AstraWorldPlanetAddress { UniverseSeed = universeSeed, GalaxyId = g, SysX = (short)x, SysY = (short)y, SysZ = (short)z, PlanetIndex = pl };
        return true;
    }

    public static AstraWorldPlanetDna GeneratePlanetDna(in AstraWorldPlanetAddress addr)
    {
        if (AstraWorldAbi.HasSeedHierarchy)
        {
            fixed (AstraWorldPlanetAddress* p = &addr)
                return AstraWorldAbi.GeneratePlanetDnaFn(p);
        }
        ulong pseed = HashPlanetAddress(addr);
        return new AstraWorldPlanetDna
        {
            PlanetSeed = pseed,
            TerrainSeed = (uint)(DeriveSeed(pseed, 1) & 0xFFFFFFFFUL),
            BiomeSeed = (uint)(DeriveSeed(pseed, 2) & 0xFFFFFFFFUL),
            CaveSeed = (uint)(DeriveSeed(pseed, 3) & 0xFFFFFFFFUL),
            ScatterSeed = (uint)(DeriveSeed(pseed, 4) & 0xFFFFFFFFUL),
            PoiSeed = (uint)(DeriveSeed(pseed, 5) & 0xFFFFFFFFUL),
            RadiusM = 3200.0,
            TerrainAmplitudeM = 160f,
            MacroFrequency = 0.0007f,
            CaveStrength = 0.55f,
            OverhangStrength = 0.35f,
            GravityMps2 = 9.81f,
            AtmosphereDensity = 1.0f,
        };
    }
}
