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
        return GeneratePlanetDnaManaged(addr);
    }

    public static AstraWorldPlanetDna GeneratePlanetDna(in AstraWorldPlanetAddress addr, in AstraWorldPlanetGenProfile profile)
        => GeneratePlanetDnaEx(in addr, in profile);

    public static AstraWorldPlanetDna GeneratePlanetDnaEx(in AstraWorldPlanetAddress addr, in AstraWorldPlanetGenProfile profile)
    {
        if (AstraWorldAbi.HasPlanetGenProfile)
        {
            fixed (AstraWorldPlanetAddress* p = &addr)
            fixed (AstraWorldPlanetGenProfile* prof = &profile)
                return AstraWorldAbi.GeneratePlanetDnaExFn(p, prof);
        }
        return GeneratePlanetDnaExManaged(addr, profile);
    }

    private static float RandRange(ref ulong rng, float lo, float hi)
    {
        rng = SplitMix64(rng);
        float t = (float)((rng >> 40) & 0xFFFFFFUL) / (float)0x1000000UL;
        return lo + t * (hi - lo);
    }

    private static void ApplyArchetypePalette(ref AstraWorldPlanetDna dna)
    {
        switch (dna.Archetype)
        {
            case 0:
                dna.SkyR = 0.28f; dna.SkyG = 0.62f; dna.SkyB = 0.96f;
                dna.FogR = 0.55f; dna.FogG = 0.78f; dna.FogB = 0.95f;
                dna.WaterR = 0.08f; dna.WaterG = 0.42f; dna.WaterB = 0.72f;
                dna.PrimaryR = 0.24f; dna.PrimaryG = 0.64f; dna.PrimaryB = 0.30f;
                dna.SecondaryR = 0.46f; dna.SecondaryG = 0.34f; dna.SecondaryB = 0.22f;
                dna.DeepR = 0.28f; dna.DeepG = 0.30f; dna.DeepB = 0.34f;
                break;
            case 1:
                dna.SkyR = 0.92f; dna.SkyG = 0.68f; dna.SkyB = 0.42f;
                dna.FogR = 0.95f; dna.FogG = 0.78f; dna.FogB = 0.56f;
                dna.WaterR = 0.18f; dna.WaterG = 0.55f; dna.WaterB = 0.58f;
                dna.PrimaryR = 0.86f; dna.PrimaryG = 0.66f; dna.PrimaryB = 0.36f;
                dna.SecondaryR = 0.68f; dna.SecondaryG = 0.36f; dna.SecondaryB = 0.22f;
                dna.DeepR = 0.36f; dna.DeepG = 0.24f; dna.DeepB = 0.20f;
                break;
            case 2:
                dna.SkyR = 0.52f; dna.SkyG = 0.80f; dna.SkyB = 0.98f;
                dna.FogR = 0.78f; dna.FogG = 0.90f; dna.FogB = 0.99f;
                dna.WaterR = 0.15f; dna.WaterG = 0.55f; dna.WaterB = 0.78f;
                dna.PrimaryR = 0.88f; dna.PrimaryG = 0.94f; dna.PrimaryB = 0.99f;
                dna.SecondaryR = 0.46f; dna.SecondaryG = 0.68f; dna.SecondaryB = 0.86f;
                dna.DeepR = 0.22f; dna.DeepG = 0.32f; dna.DeepB = 0.46f;
                break;
            case 3:
                dna.SkyR = 0.42f; dna.SkyG = 0.16f; dna.SkyB = 0.12f;
                dna.FogR = 0.58f; dna.FogG = 0.24f; dna.FogB = 0.16f;
                dna.WaterR = 0.98f; dna.WaterG = 0.32f; dna.WaterB = 0.05f;
                dna.PrimaryR = 0.18f; dna.PrimaryG = 0.16f; dna.PrimaryB = 0.18f;
                dna.SecondaryR = 0.42f; dna.SecondaryG = 0.18f; dna.SecondaryB = 0.12f;
                dna.DeepR = 0.85f; dna.DeepG = 0.26f; dna.DeepB = 0.08f;
                break;
            case 4:
                dna.SkyR = 0.48f; dna.SkyG = 0.74f; dna.SkyB = 0.24f;
                dna.FogR = 0.60f; dna.FogG = 0.82f; dna.FogB = 0.32f;
                dna.WaterR = 0.42f; dna.WaterG = 0.85f; dna.WaterB = 0.18f;
                dna.PrimaryR = 0.45f; dna.PrimaryG = 0.68f; dna.PrimaryB = 0.24f;
                dna.SecondaryR = 0.34f; dna.SecondaryG = 0.40f; dna.SecondaryB = 0.28f;
                dna.DeepR = 0.22f; dna.DeepG = 0.28f; dna.DeepB = 0.20f;
                break;
            case 5:
                dna.SkyR = 0.34f; dna.SkyG = 0.78f; dna.SkyB = 0.86f;
                dna.FogR = 0.66f; dna.FogG = 0.52f; dna.FogB = 0.88f;
                dna.WaterR = 0.12f; dna.WaterG = 0.72f; dna.WaterB = 0.68f;
                dna.PrimaryR = 0.22f; dna.PrimaryG = 0.76f; dna.PrimaryB = 0.62f;
                dna.SecondaryR = 0.58f; dna.SecondaryG = 0.32f; dna.SecondaryB = 0.74f;
                dna.DeepR = 0.24f; dna.DeepG = 0.26f; dna.DeepB = 0.38f;
                break;
            case 6:
                dna.SkyR = 0.04f; dna.SkyG = 0.05f; dna.SkyB = 0.08f;
                dna.FogR = 0.12f; dna.FogG = 0.13f; dna.FogB = 0.16f;
                dna.WaterR = 0.20f; dna.WaterG = 0.22f; dna.WaterB = 0.26f;
                dna.PrimaryR = 0.54f; dna.PrimaryG = 0.54f; dna.PrimaryB = 0.56f;
                dna.SecondaryR = 0.36f; dna.SecondaryG = 0.36f; dna.SecondaryB = 0.40f;
                dna.DeepR = 0.22f; dna.DeepG = 0.22f; dna.DeepB = 0.25f;
                break;
            default:
                dna.SkyR = 0.18f; dna.SkyG = 0.66f; dna.SkyB = 0.98f;
                dna.FogR = 0.46f; dna.FogG = 0.82f; dna.FogB = 0.96f;
                dna.WaterR = 0.04f; dna.WaterG = 0.54f; dna.WaterB = 0.82f;
                dna.PrimaryR = 0.84f; dna.PrimaryG = 0.78f; dna.PrimaryB = 0.56f;
                dna.SecondaryR = 0.26f; dna.SecondaryG = 0.62f; dna.SecondaryB = 0.44f;
                dna.DeepR = 0.16f; dna.DeepG = 0.26f; dna.DeepB = 0.36f;
                break;
        }
    }

    internal static AstraWorldPlanetDna GeneratePlanetDnaManaged(in AstraWorldPlanetAddress addr)
    {
        ulong pseed = HashPlanetAddressManaged(addr);
        return new AstraWorldPlanetDna
        {
            PlanetSeed = pseed,
            TerrainSeed = (uint)(DeriveSeedManaged(pseed, 1, 0, 0) & 0xFFFFFFFFUL),
            BiomeSeed = (uint)(DeriveSeedManaged(pseed, 2, 0, 0) & 0xFFFFFFFFUL),
            CaveSeed = (uint)(DeriveSeedManaged(pseed, 3, 0, 0) & 0xFFFFFFFFUL),
            ScatterSeed = (uint)(DeriveSeedManaged(pseed, 4, 0, 0) & 0xFFFFFFFFUL),
            PoiSeed = (uint)(DeriveSeedManaged(pseed, 5, 0, 0) & 0xFFFFFFFFUL),
            RadiusM = 3200.0,
            TerrainAmplitudeM = 160f,
            MacroFrequency = 0.0007f,
            CaveStrength = 0.55f,
            OverhangStrength = 0.35f,
            GravityMps2 = 9.81f,
            AtmosphereDensity = 1.0f,
        };
    }

    internal static AstraWorldPlanetDna GeneratePlanetDnaExManaged(in AstraWorldPlanetAddress addr, in AstraWorldPlanetGenProfile profile)
    {
        ulong pseed = HashPlanetAddressManaged(addr);
        var dna = new AstraWorldPlanetDna
        {
            PlanetSeed = pseed,
            TerrainSeed = (uint)(DeriveSeedManaged(pseed, 1, 0, 0) & 0xFFFFFFFFUL),
            BiomeSeed = (uint)(DeriveSeedManaged(pseed, 2, 0, 0) & 0xFFFFFFFFUL),
            CaveSeed = (uint)(DeriveSeedManaged(pseed, 3, 0, 0) & 0xFFFFFFFFUL),
            ScatterSeed = (uint)(DeriveSeedManaged(pseed, 4, 0, 0) & 0xFFFFFFFFUL),
            PoiSeed = (uint)(DeriveSeedManaged(pseed, 5, 0, 0) & 0xFFFFFFFFUL),
        };

        ulong rng = SplitMix64(pseed ^ 0xA1B2C3D4E5F60718UL);
        dna.Archetype = profile.ArchetypeOverride >= 0
            ? (profile.ArchetypeOverride % 8)
            : (int)((rng >> 16) % 8UL);

        double minR = 1600.0;
        double maxR = 5200.0;
        switch ((AstraWorldScaleBand)profile.ScaleBand)
        {
            case AstraWorldScaleBand.MicroPlanetoid:
                minR = 15.0;
                maxR = 250.0;
                break;
            case AstraWorldScaleBand.Satellite:
                minR = 500.0;
                maxR = 200000.0;
                break;
            case AstraWorldScaleBand.Planet:
                minR = 200000.0;
                maxR = 15000000.0;
                break;
            case AstraWorldScaleBand.GasGiant:
                minR = 15000000.0;
                maxR = 30000000.0;
                break;
            default:
                if (profile.MinRadiusM > 0.0 && profile.MaxRadiusM <= 0.0)
                {
                    minR = profile.MinRadiusM;
                    maxR = profile.MinRadiusM;
                }
                else if (profile.MaxRadiusM > 0.0 && profile.MinRadiusM <= 0.0)
                {
                    minR = profile.MaxRadiusM;
                    maxR = profile.MaxRadiusM;
                }
                break;
        }

        if (profile.MinRadiusM > 0.0) minR = profile.MinRadiusM;
        if (profile.MaxRadiusM > 0.0) maxR = profile.MaxRadiusM;
        minR = Math.Clamp(minR, 10.0, 30000000.0);
        maxR = Math.Clamp(maxR, minR, 30000000.0);

        float rT = RandRange(ref rng, 0.0f, 1.0f);
        dna.RadiusM = minR + rT * (maxR - minR);
        if (dna.Archetype == 6 && profile.MinRadiusM <= 0.0 && profile.MaxRadiusM <= 0.0)
        {
            dna.RadiusM = Math.Max(10.0, dna.RadiusM * 0.65);
        }

        if (profile.AmplitudeRatio > 0.0f)
        {
            dna.TerrainAmplitudeM = (float)(dna.RadiusM * profile.AmplitudeRatio);
        }
        else if (dna.RadiusM < 500.0)
        {
            dna.TerrainAmplitudeM = MathF.Max(1.2f, (float)dna.RadiusM * RandRange(ref rng, 0.06f, 0.16f));
        }
        else if (dna.RadiusM < 10000.0)
        {
            dna.TerrainAmplitudeM = (float)dna.RadiusM * RandRange(ref rng, 0.03f, 0.08f);
        }
        else
        {
            dna.TerrainAmplitudeM = MathF.Min(25000.0f, (float)dna.RadiusM * RandRange(ref rng, 0.004f, 0.02f));
        }

        dna.MacroFrequency = dna.RadiusM < 2000.0
            ? RandRange(ref rng, 2.2f, 4.8f) / (float)dna.RadiusM
            : RandRange(ref rng, 0.00025f, 0.0014f);

        dna.CaveStrength = RandRange(ref rng, 0.25f, 0.85f);
        dna.OverhangStrength = RandRange(ref rng, 0.15f, 0.75f);

        float seaBase = dna.Archetype == 7 ? RandRange(ref rng, 12.0f, 45.0f)
            : (dna.Archetype == 1 || dna.Archetype == 6) ? -250.0f
            : RandRange(ref rng, -25.0f, 15.0f);
        if (dna.RadiusM < 2000.0)
        {
            seaBase *= (float)(dna.RadiusM / 3000.0);
        }
        dna.SeaLevelOffsetM = seaBase;

        if (profile.GravityOverrideMps2 > 0.0f)
        {
            dna.GravityMps2 = profile.GravityOverrideMps2;
        }
        else if ((AstraWorldScaleBand)profile.ScaleBand == AstraWorldScaleBand.GasGiant || dna.RadiusM >= 15000000.0)
        {
            dna.GravityMps2 = RandRange(ref rng, 14.0f, 26.0f);
        }
        else
        {
            dna.GravityMps2 = dna.Archetype == 6 ? RandRange(ref rng, 2.5f, 5.5f) : RandRange(ref rng, 7.5f, 13.5f);
        }

        dna.AtmosphereDensity = dna.Archetype == 6 ? RandRange(ref rng, 0.02f, 0.15f) : RandRange(ref rng, 0.65f, 1.35f);
        dna.HazardIntensity = (dna.Archetype == 0 || dna.Archetype == 5) ? RandRange(ref rng, 0.0f, 0.25f) : RandRange(ref rng, 0.35f, 1.0f);

        ApplyArchetypePalette(ref dna);
        return dna;
    }

    public static float SampleGalaxyDensity(in AstraWorldGalaxyProfile profile, double xLy, double yLy, double zLy)
    {
        if (AstraWorldAbi.HasGalaxyCatalog)
        {
            fixed (AstraWorldGalaxyProfile* p = &profile)
                return AstraWorldAbi.SampleGalaxyDensityFn(p, xLy, yLy, zLy);
        }
        return SampleGalaxyDensityManaged(profile, xLy, yLy, zLy);
    }

    public static int EstimateCellStarCount(in AstraWorldGalaxyProfile profile, int cellX, int cellY, int cellZ)
    {
        if (AstraWorldAbi.HasGalaxyCatalog)
        {
            fixed (AstraWorldGalaxyProfile* p = &profile)
                return AstraWorldAbi.EstimateCellStarCountFn(p, cellX, cellY, cellZ);
        }
        return EstimateCellStarCountManaged(profile, cellX, cellY, cellZ);
    }

    public static int GenerateCellStars(in AstraWorldGalaxyProfile profile, int cellX, int cellY, int cellZ, Span<AstraWorldStarSummary> outStars)
    {
        if (outStars.IsEmpty) return 0;
        if (AstraWorldAbi.HasGalaxyCatalog)
        {
            fixed (AstraWorldGalaxyProfile* p = &profile)
            fixed (AstraWorldStarSummary* s = outStars)
                return AstraWorldAbi.GenerateCellStarsFn(p, cellX, cellY, cellZ, s, outStars.Length);
        }
        return GenerateCellStarsManaged(profile, cellX, cellY, cellZ, outStars);
    }

    public static int SampleGalaxyDensityGrid(
        in AstraWorldGalaxyProfile profile,
        double minXLy, double minZLy,
        double stepXLy, double stepZLy,
        double yLy,
        int nx, int nz,
        Span<float> outDensities)
    {
        if (outDensities.IsEmpty || nx <= 0 || nz <= 0) return 0;
        if (AstraWorldAbi.HasGalaxyCatalog)
        {
            fixed (AstraWorldGalaxyProfile* p = &profile)
            fixed (float* d = outDensities)
                return AstraWorldAbi.SampleGalaxyDensityGridFn(p, minXLy, minZLy, stepXLy, stepZLy, yLy, nx, nz, d, outDensities.Length);
        }
        return SampleGalaxyDensityGridManaged(profile, minXLy, minZLy, stepXLy, stepZLy, yLy, nx, nz, outDensities);
    }

    internal static AstraWorldGalaxyProfile SanitizeGalaxyProfileManaged(in AstraWorldGalaxyProfile profile)
    {
        AstraWorldGalaxyProfile p = profile;
        if (p.Morphology < (int)AstraWorldGalaxyMorphology.BarredSpiral || p.Morphology > (int)AstraWorldGalaxyMorphology.Ring)
            p.Morphology = (int)AstraWorldGalaxyMorphology.BarredSpiral;
        p.RadiusLy = p.RadiusLy <= 0.0f ? 52850.0f : MathF.Max(p.RadiusLy, 100.0f);
        p.DiskThicknessLy = p.DiskThicknessLy <= 0.0f ? 1500.0f : MathF.Max(p.DiskThicknessLy, 50.0f);
        p.BulgeRadiusLy = p.BulgeRadiusLy <= 0.0f ? 8000.0f : MathF.Max(p.BulgeRadiusLy, 50.0f);
        p.ArmCount = p.ArmCount <= 0 ? 4 : Math.Clamp(p.ArmCount, 1, 12);
        p.ArmTwist = p.ArmTwist <= 0.0f ? 4.2f : p.ArmTwist;
        p.BarLengthLy = p.BarLengthLy <= 0.0f ? 13000.0f : p.BarLengthLy;
        p.CellSizeLy = p.CellSizeLy <= 0.0f ? 16.0f : MathF.Max(p.CellSizeLy, 0.25f);
        p.StarDensityScale = p.StarDensityScale <= 0.0f ? 1.0f : Math.Clamp(p.StarDensityScale, 0.01f, 10.0f);
        return p;
    }

    private static double SmoothstepD(double edge0, double edge1, double x)
    {
        if (edge1 <= edge0) return x >= edge1 ? 1.0 : 0.0;
        double t = Math.Clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);
        return t * t * (3.0 - 2.0 * t);
    }

    internal static float SampleGalaxyDensityManaged(in AstraWorldGalaxyProfile profile, double xLy, double yLy, double zLy)
    {
        AstraWorldGalaxyProfile p = SanitizeGalaxyProfileManaged(profile);
        double radius = p.RadiusLy;
        double maxR = radius * 1.15;
        double rXzSq = xLy * xLy + zLy * zLy;
        double rXz = Math.Sqrt(rXzSq);
        if (rXz >= maxR) return 0.0f;

        double bulgeR = p.BulgeRadiusLy;
        double thickness = p.DiskThicknessLy;
        bool is3dSpheroid = p.Morphology == (int)AstraWorldGalaxyMorphology.Elliptical || p.Morphology == (int)AstraWorldGalaxyMorphology.DwarfCluster;
        double yLimit = is3dSpheroid ? maxR : Math.Max(thickness * 6.0, bulgeR * 2.0);
        if (Math.Abs(yLy) >= yLimit) return 0.0f;

        double taper = (1.0 - SmoothstepD(radius * 0.90, maxR, rXz)) *
                       (1.0 - SmoothstepD(yLimit * 0.75, yLimit, Math.Abs(yLy)));
        if (taper <= 0.0) return 0.0f;

        ulong galHash = SplitMix64(p.UniverseSeed ^ ((ulong)p.GalaxyId * 0x517cc1b727220a95UL));
        double galaxyPhase = ((galHash >> 40) & 0xFFFFFFUL) / (double)0x1000000UL * (Math.PI * 2.0);
        double r3d = Math.Sqrt(rXzSq + yLy * yLy);

        double raw;
        if (p.Morphology == (int)AstraWorldGalaxyMorphology.Elliptical)
        {
            double a = radius * 0.35;
            double b = radius * 0.24;
            double c = radius * 0.30;
            double rEll = Math.Sqrt((xLy * xLy) / (a * a) + (yLy * yLy) / (b * b) + (zLy * zLy) / (c * c));
            raw = Math.Exp(-Math.Pow(rEll, 0.75) * 1.8);
        }
        else if (p.Morphology == (int)AstraWorldGalaxyMorphology.DwarfCluster)
        {
            double coreR = radius * 0.28;
            double baseD = Math.Exp(-r3d / coreR);
            double clumpFreq = 4.5 / Math.Max(coreR, 1.0);
            double clump = 0.65 + 0.35 * Math.Sin(xLy * clumpFreq + galaxyPhase) *
                           Math.Cos(zLy * clumpFreq - galaxyPhase * 0.5) *
                           Math.Cos(yLy * clumpFreq * 1.3);
            raw = baseD * Math.Clamp(clump, 0.2, 1.2);
        }
        else
        {
            double bulgeD = Math.Exp(-0.5 * (rXzSq / (bulgeR * bulgeR * 0.25) + (yLy * yLy) / (bulgeR * bulgeR * 0.12)));
            double diskVertical = Math.Exp(-Math.Abs(yLy) / (thickness * 0.45));
            double diskRadial = Math.Exp(-rXz / (radius * 0.32));
            double halo = 0.04 * Math.Exp(-r3d / (radius * 0.45));

            if (p.Morphology == (int)AstraWorldGalaxyMorphology.Ring)
            {
                double ringR = radius * 0.62;
                double ringW = Math.Max(radius * 0.12, 100.0);
                double dRing = (rXz - ringR) / ringW;
                double ringD = Math.Exp(-0.5 * dRing * dRing);
                raw = Math.Max(bulgeD * 0.65, ringD * diskVertical * 0.85 + 0.08 * diskRadial * diskVertical) + halo;
            }
            else
            {
                double barD = 0.0;
                if (p.Morphology == (int)AstraWorldGalaxyMorphology.BarredSpiral)
                {
                    double ca = Math.Cos(galaxyPhase);
                    double sa = Math.Sin(galaxyPhase);
                    double bx = xLy * ca + zLy * sa;
                    double bz = -xLy * sa + zLy * ca;
                    double barHalf = Math.Max(p.BarLengthLy * 0.5, 100.0);
                    double barWidth = Math.Max(bulgeR * 0.35, 100.0);
                    barD = Math.Exp(-0.5 * ((bx * bx) / (barHalf * barHalf) + (bz * bz) / (barWidth * barWidth) +
                                            (yLy * yLy) / (thickness * thickness * 0.5)));
                }

                double theta = Math.Atan2(zLy, xLy) - galaxyPhase;
                double logR = Math.Log(1.0 + rXz / Math.Max(bulgeR * 0.5, 100.0));
                double armPhase = p.ArmCount * (theta - p.ArmTwist * logR);
                double armWave = 0.5 + 0.5 * Math.Cos(armPhase);
                double armFactor = armWave * armWave;
                double armStart = p.Morphology == (int)AstraWorldGalaxyMorphology.BarredSpiral ? bulgeR * 0.35 : bulgeR * 0.15;
                double armBlend = SmoothstepD(armStart, bulgeR * 0.95, rXz);
                double diskWithArms = diskRadial * (0.28 + 0.72 * ((1.0 - armBlend) + armBlend * (0.18 + 0.82 * armFactor)));

                raw = Math.Max(bulgeD * 0.95, barD * 0.85) + diskWithArms * diskVertical * 0.72 + halo;
            }
        }

        double scaled = raw * taper * p.StarDensityScale;
        return (float)Math.Clamp(scaled, 0.0, 1.0);
    }

    internal static int EstimateCellStarCountManaged(in AstraWorldGalaxyProfile profile, int cellX, int cellY, int cellZ)
    {
        AstraWorldGalaxyProfile p = SanitizeGalaxyProfileManaged(profile);
        double cell = p.CellSizeLy;
        double cx = (cellX + 0.5) * cell;
        double cy = (cellY + 0.5) * cell;
        double cz = (cellZ + 0.5) * cell;
        float density = SampleGalaxyDensityManaged(p, cx, cy, cz);
        if (density <= 0.0005f) return 0;

        ulong galHash = SplitMix64(p.UniverseSeed ^ ((ulong)p.GalaxyId * 0x517cc1b727220a95UL));
        ulong cellHash = DeriveSeedManaged(galHash, (uint)cellX, (uint)cellY, (uint)cellZ);
        float u01 = ((cellHash >> 40) & 0xFFFFFFUL) / (float)0x1000000UL;
        float scaled = density * 48.0f * p.StarDensityScale;
        if (scaled < 1.0f) return u01 < scaled ? 1 : 0;
        return Math.Clamp((int)Math.Floor(scaled + u01), 0, 128);
    }

    internal static int GenerateCellStarsManaged(in AstraWorldGalaxyProfile profile, int cellX, int cellY, int cellZ, Span<AstraWorldStarSummary> outStars)
    {
        if (outStars.IsEmpty) return 0;
        AstraWorldGalaxyProfile p = SanitizeGalaxyProfileManaged(profile);
        int total = EstimateCellStarCountManaged(p, cellX, cellY, cellZ);
        int n = Math.Min(total, outStars.Length);
        double cell = p.CellSizeLy;

        for (int i = 0; i < n; i++)
        {
            var addr = new AstraWorldPlanetAddress
            {
                UniverseSeed = p.UniverseSeed,
                GalaxyId = p.GalaxyId,
                SysX = cellX,
                SysY = cellY,
                SysZ = cellZ,
                PlanetIndex = (uint)i,
            };

            ulong rng = HashPlanetAddressManaged(addr);
            ref AstraWorldStarSummary star = ref outStars[i];
            star.Address = addr;
            star.X_Ly = (cellX + RandRange(ref rng, 0.0f, 1.0f)) * cell;
            star.Y_Ly = (cellY + RandRange(ref rng, 0.0f, 1.0f)) * cell;
            star.Z_Ly = (cellZ + RandRange(ref rng, 0.0f, 1.0f)) * cell;

            float specRoll = RandRange(ref rng, 0.0f, 1.0f);
            if (specRoll < 0.002f)
            {
                star.StarClass = 0;
                star.TemperatureK = RandRange(ref rng, 30000.0f, 45000.0f);
                star.Luminosity = RandRange(ref rng, 10000.0f, 80000.0f);
                star.R = 0.58f; star.G = 0.72f; star.B = 1.00f;
            }
            else if (specRoll < 0.012f)
            {
                star.StarClass = 1;
                star.TemperatureK = RandRange(ref rng, 10500.0f, 28000.0f);
                star.Luminosity = RandRange(ref rng, 25.0f, 1000.0f);
                star.R = 0.68f; star.G = 0.80f; star.B = 1.00f;
            }
            else if (specRoll < 0.042f)
            {
                star.StarClass = 2;
                star.TemperatureK = RandRange(ref rng, 7500.0f, 10000.0f);
                star.Luminosity = RandRange(ref rng, 5.0f, 25.0f);
                star.R = 0.85f; star.G = 0.90f; star.B = 1.00f;
            }
            else if (specRoll < 0.112f)
            {
                star.StarClass = 3;
                star.TemperatureK = RandRange(ref rng, 6000.0f, 7400.0f);
                star.Luminosity = RandRange(ref rng, 1.5f, 5.0f);
                star.R = 0.98f; star.G = 0.96f; star.B = 0.88f;
            }
            else if (specRoll < 0.252f)
            {
                star.StarClass = 4;
                star.TemperatureK = RandRange(ref rng, 5200.0f, 5950.0f);
                star.Luminosity = RandRange(ref rng, 0.6f, 1.5f);
                star.R = 1.00f; star.G = 0.93f; star.B = 0.74f;
            }
            else if (specRoll < 0.482f)
            {
                star.StarClass = 5;
                star.TemperatureK = RandRange(ref rng, 3700.0f, 5150.0f);
                star.Luminosity = RandRange(ref rng, 0.1f, 0.6f);
                star.R = 1.00f; star.G = 0.76f; star.B = 0.48f;
            }
            else
            {
                star.StarClass = 6;
                star.TemperatureK = RandRange(ref rng, 2400.0f, 3650.0f);
                star.Luminosity = RandRange(ref rng, 0.002f, 0.1f);
                star.R = 1.00f; star.G = 0.52f; star.B = 0.32f;
            }

            rng = SplitMix64(rng);
            star.PlanetCount = 1 + (int)(rng % 12UL);

            float habProb = (star.StarClass >= 3 && star.StarClass <= 5) ? 0.35f : (star.StarClass == 6 ? 0.08f : 0.02f);
            float habRoll = RandRange(ref rng, 0.0f, 1.0f);
            float binRoll = RandRange(ref rng, 0.0f, 1.0f);
            star.Flags = (habRoll < habProb ? 1U : 0U) | (binRoll < 0.25f ? 2U : 0U);
        }
        return n;
    }

    internal static int SampleGalaxyDensityGridManaged(
        in AstraWorldGalaxyProfile profile,
        double minXLy, double minZLy,
        double stepXLy, double stepZLy,
        double yLy,
        int nx, int nz,
        Span<float> outDensities)
    {
        if (outDensities.IsEmpty || nx <= 0 || nz <= 0) return 0;
        AstraWorldGalaxyProfile p = SanitizeGalaxyProfileManaged(profile);
        int written = 0;
        for (int iz = 0; iz < nz && written < outDensities.Length; iz++)
        {
            double z = minZLy + iz * stepZLy;
            for (int ix = 0; ix < nx && written < outDensities.Length; ix++)
            {
                double x = minXLy + ix * stepXLy;
                outDensities[written++] = SampleGalaxyDensityManaged(p, x, yLy, z);
            }
        }
        return written;
    }
}
