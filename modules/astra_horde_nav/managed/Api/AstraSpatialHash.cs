using System;
using System.Numerics;

namespace Astra.HordeNav;

public struct AstraSpatialRecord
{
    public int EntityId;
    public float PosX;
    public float PosZ;
    public float VelX;
    public float VelZ;
    public float Radius;
    public bool IsStaticObstacle;
}

/// <summary>
/// Zero-GC open-chaining 2D spatial hash grid backed by the C++ <c>astra_horde_nav</c> ABI when running
/// inside Ad Astra Engine, with transparent managed fallback for standalone unit testing.
/// Lock-free for concurrent readers after <see cref="Clear"/> + <see cref="Insert"/> completes.
/// </summary>
public sealed unsafe class AstraSpatialHash : IDisposable
{
    private const int BucketCount = 8192;
    private const int BucketMask = BucketCount - 1;

    private void* _native;
    private readonly int[] _bucketHeads;
    private int[] _nextEntry = Array.Empty<int>();
    private AstraSpatialRecord[] _records = Array.Empty<AstraSpatialRecord>();
    private float _maxRadius;
    private int _managedCount;

    public bool IsNativeBacked => _native != null;
    public float CellSize { get; private set; }
    public float InvCellSize { get; private set; }
    public int Capacity { get; private set; }
    public int Count => _native != null ? AstraHordeNavNativeAbi.SpatialGetCountFn(_native) : _managedCount;

    internal void* NativeHandle => _native;

    public AstraSpatialHash(float cellSizeMeters = 2.5f, int initialCapacity = 4096)
    {
        if (AstraHordeNavNativeAbi.IsAvailable)
        {
            CellSize = MathF.Max(0.5f, cellSizeMeters);
            InvCellSize = 1.0f / CellSize;
            Capacity = Math.Clamp(initialCapacity, 64, 16384);
            _native = AstraHordeNavNativeAbi.SpatialCreateFn(CellSize, Capacity);
            return;
        }

        _bucketHeads = new int[BucketCount];
        Configure(cellSizeMeters, initialCapacity);
    }

    ~AstraSpatialHash() => ReleaseNative();

    public void Dispose()
    {
        ReleaseNative();
        GC.SuppressFinalize(this);
    }

    private void ReleaseNative()
    {
        if (_native != null)
        {
            AstraHordeNavNativeAbi.SpatialDestroyFn(_native);
            _native = null;
        }
    }

    public void Configure(float cellSizeMeters, int capacity)
    {
        CellSize = MathF.Max(0.5f, cellSizeMeters);
        InvCellSize = 1.0f / CellSize;
        Capacity = Math.Clamp(capacity, 64, 16384);

        if (_native != null)
        {
            AstraHordeNavNativeAbi.SpatialConfigureFn(_native, CellSize, Capacity);
            return;
        }

        if (_records.Length != Capacity)
        {
            _records = new AstraSpatialRecord[Capacity];
            _nextEntry = new int[Capacity];
        }
        Clear();
    }

    public void Clear()
    {
        if (_native != null)
        {
            AstraHordeNavNativeAbi.SpatialClearFn(_native);
            return;
        }
        Array.Fill(_bucketHeads, -1);
        _managedCount = 0;
        _maxRadius = 0f;
    }

    public bool Insert(in AstraSpatialRecord rec)
    {
        if (_native != null)
        {
            return AstraHordeNavNativeAbi.SpatialInsertFn(
                _native, rec.EntityId, rec.PosX, rec.PosZ, rec.VelX, rec.VelZ, rec.Radius, rec.IsStaticObstacle ? 1 : 0) != 0;
        }

        if (_managedCount >= _records.Length) return false;
        int idx = _managedCount++;
        _records[idx] = rec;
        _records[idx].Radius = Math.Clamp(rec.Radius, 0f, CellSize * 6f);
        _maxRadius = MathF.Max(_maxRadius, _records[idx].Radius);

        int cx = (int)MathF.Floor(rec.PosX * InvCellSize);
        int cz = (int)MathF.Floor(rec.PosZ * InvCellSize);
        int bucket = HashCell(cx, cz);
        _nextEntry[idx] = _bucketHeads[bucket];
        _bucketHeads[bucket] = idx;
        return true;
    }

    public void ComputeSeparationAndAlignment(
        int selfEntityId,
        float selfX,
        float selfZ,
        float sepRadius,
        int maxNeighbors,
        out Vector2 separationForce,
        out Vector2 avgNeighborVel,
        out int neighborCount)
    {
        if (_native != null)
        {
            float sx = 0f, sz = 0f, avx = 0f, avz = 0f;
            int cnt = 0;
            AstraHordeNavNativeAbi.SpatialQueryFn(
                _native, selfEntityId, selfX, selfZ, sepRadius, maxNeighbors,
                &sx, &sz, &avx, &avz, &cnt);
            separationForce = new Vector2(sx, sz);
            avgNeighborVel = new Vector2(avx, avz);
            neighborCount = cnt;
            return;
        }

        separationForce = Vector2.Zero;
        avgNeighborVel = Vector2.Zero;
        neighborCount = 0;

        int centerX = (int)MathF.Floor(selfX * InvCellSize);
        int centerZ = (int)MathF.Floor(selfZ * InvCellSize);
        sepRadius = Math.Clamp(sepRadius, 0f, CellSize * 6f);
        int cellRange = Math.Max(1, (int)MathF.Ceiling((sepRadius + _maxRadius) * InvCellSize));

        float sepSumX = 0f, sepSumZ = 0f;
        float velSumX = 0f, velSumZ = 0f;
        int checkedCount = 0;
        int alignCount = 0;

        for (int dz = -cellRange; dz <= cellRange && checkedCount < maxNeighbors; dz++)
        {
            int nz = centerZ + dz;
            for (int dx = -cellRange; dx <= cellRange && checkedCount < maxNeighbors; dx++)
            {
                int bucket = HashCell(centerX + dx, nz);
                int idx = _bucketHeads[bucket];

                while (idx >= 0 && checkedCount < maxNeighbors)
                {
                    ref readonly var other = ref _records[idx];
                    idx = _nextEntry[idx];

                    if (other.EntityId == selfEntityId ||
                        (int)MathF.Floor(other.PosX * InvCellSize) != centerX + dx ||
                        (int)MathF.Floor(other.PosZ * InvCellSize) != nz) continue;

                    float combinedR = sepRadius + other.Radius;
                    float rx = selfX - other.PosX;
                    float rz = selfZ - other.PosZ;
                    float distSq = rx * rx + rz * rz;
                    if (distSq >= combinedR * combinedR) continue;

                    checkedCount++;
                    float weight = other.IsStaticObstacle ? 2.5f : 1.0f;

                    if (distSq < 1e-5f)
                    {
                        float angle = ((selfEntityId * 73856093) & 255) * (MathF.PI * 2.0f / 256.0f);
                        sepSumX += MathF.Cos(angle) * weight;
                        sepSumZ += MathF.Sin(angle) * weight;
                    }
                    else
                    {
                        float dist = MathF.Sqrt(distSq);
                        float push = ((combinedR - dist) / combinedR) * weight;
                        float invDist = 1.0f / dist;
                        sepSumX += rx * invDist * push;
                        sepSumZ += rz * invDist * push;
                    }

                    if (!other.IsStaticObstacle)
                    {
                        velSumX += other.VelX;
                        velSumZ += other.VelZ;
                        alignCount++;
                    }
                }
            }
        }

        separationForce = new Vector2(sepSumX, sepSumZ);
        if (alignCount > 0)
            avgNeighborVel = new Vector2(velSumX / alignCount, velSumZ / alignCount);
        neighborCount = checkedCount;
    }

    private static int HashCell(int cx, int cz)
    {
        unchecked
        {
            int h = (cx * 73856093) ^ (cz * 19349663);
            return h & BucketMask;
        }
    }
}
