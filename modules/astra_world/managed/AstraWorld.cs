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

        double sec = Math.Clamp(sectorSizeM, 16.0, 4096.0);
        double thresh = Math.Max(1, thresholdSectors) * sec;
        long dx = Math.Abs(anchorLocalPos.X) >= thresh ? (long)Math.Floor(anchorLocalPos.X / sec) : 0;
        long dy = Math.Abs(anchorLocalPos.Y) >= thresh ? (long)Math.Floor(anchorLocalPos.Y / sec) : 0;
        long dz = Math.Abs(anchorLocalPos.Z) >= thresh ? (long)Math.Floor(anchorLocalPos.Z / sec) : 0;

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
}
