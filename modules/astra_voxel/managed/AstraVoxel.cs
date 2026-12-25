#nullable enable
using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;

namespace Astra.Voxel;

public sealed unsafe class AstraVoxelPlanet : IDisposable
{
    private AstraVoxelPlanetDesc _desc;
    private long _planetId;
    private bool _disposed;

    public long PlanetId => _planetId;
    public AstraVoxelPlanetDesc Desc => _desc;

    public AstraVoxelPlanet(AstraVoxelPlanetDesc desc)
    {
        if (desc.ChunkSpan < 4) desc.ChunkSpan = 16;
        if (desc.BaseVoxelSizeM <= 0.05f) desc.BaseVoxelSizeM = 1.0f;
        if (desc.RadiusM <= 0.0) desc.RadiusM = 6_371_000.0;
        else if (desc.RadiusM < 10.0) desc.RadiusM = 10.0;
        _desc = desc;
        _planetId = AstraVoxelSystem.CreatePlanet(ref _desc);
    }

    public AstraVoxelPlanet(AstraVoxelPlanetExDesc exDesc)
    {
        if (exDesc.Base.ChunkSpan < 4) exDesc.Base.ChunkSpan = 16;
        if (exDesc.Base.BaseVoxelSizeM <= 0.05f) exDesc.Base.BaseVoxelSizeM = 1.0f;
        if (exDesc.Base.RadiusM <= 0.0) exDesc.Base.RadiusM = 6_371_000.0;
        else if (exDesc.Base.RadiusM < 10.0) exDesc.Base.RadiusM = 10.0;
        _desc = exDesc.Base;
        _planetId = AstraVoxelSystem.CreatePlanetEx(ref exDesc);
    }

    public void Update(AstraVoxelPlanetDesc desc)
    {
        _desc = desc;
        if (!_disposed) AstraVoxelSystem.UpdatePlanet(_planetId, ref _desc);
    }

    public void Update(AstraVoxelPlanetExDesc exDesc)
    {
        _desc = exDesc.Base;
        if (!_disposed) AstraVoxelSystem.UpdatePlanetEx(_planetId, ref exDesc);
    }

    public bool SetShape(AstraVoxelBodyShapeDesc shape)
        => !_disposed && AstraVoxelSystem.SetPlanetShape(_planetId, ref shape);

    public bool SetShape(AstraVoxelBodyShape shape, float paramA, float paramB)
    {
        var desc = new AstraVoxelBodyShapeDesc
        {
            Shape = (int)shape,
            Reserved = 0,
            ParamA = paramA,
            ParamB = paramB,
        };
        return SetShape(desc);
    }

    public int SampleBiome(double wx, double wy, double wz, out float temperature, out float humidity, out float continentalness)
        => AstraVoxelSystem.SampleBiome(_planetId, wx, wy, wz, out temperature, out humidity, out continentalness);

    public int ScatterChunkGrass(int lod, long cx, long cy, long cz, float densityScale, Span<AstraVoxelGrassInstance> outInstances)
        => AstraVoxelSystem.ScatterChunkGrass(_planetId, lod, cx, cy, cz, densityScale, outInstances);

    public float EvaluateSdf(double wx, double wy, double wz, out int materialId)
        => AstraVoxelSystem.EvaluateSdf(_planetId, wx, wy, wz, out materialId);

    public int ApplyEdit(in AstraVoxelEditOp op, Span<AstraVoxelChunkKey> touchedChunks)
        => AstraVoxelSystem.ApplyEdit(_planetId, op, touchedChunks);

    public bool MeshChunk(
        int lod, long cx, long cy, long cz,
        AstraVoxelMesherMode mode,
        Span<AstraVoxelVertex> verts,
        Span<int> indices,
        out int vertCount,
        out int indexCount)
        => AstraVoxelSystem.MeshChunk(_planetId, lod, cx, cy, cz, mode, verts, indices, out vertCount, out indexCount);

    public bool MeshHeightfieldChunk(
        int lod, long cx, long cz,
        float voxelSizeM, uint seed,
        ReadOnlySpan<float> heights,
        ReadOnlySpan<byte> materialIds,
        ReadOnlySpan<uint> packedRgb8,
        bool extractColliderFaces,
        bool extractHeightmap,
        Span<AstraVoxelVertex> verts,
        Span<int> indices,
        Span<float> colliderXyz,
        Span<float> heightmap,
        out int vertCount,
        out int indexCount,
        out int colliderFloatCount)
        => AstraVoxelSystem.MeshHeightfieldChunk(
            _planetId, lod, cx, cz, voxelSizeM, seed,
            heights, materialIds, packedRgb8,
            extractColliderFaces, extractHeightmap,
            verts, indices, colliderXyz, heightmap,
            out vertCount, out indexCount, out colliderFloatCount);

    public int ApplyCapsuleEdit(in AstraVoxelCapsuleEditOp op, Span<AstraVoxelChunkKey> touchedChunks)
        => AstraVoxelSystem.ApplyCapsuleEdit(_planetId, op, touchedChunks);

    public int ApplyBoxEdit(in AstraVoxelBoxEditOp op, Span<AstraVoxelChunkKey> touchedChunks)
        => AstraVoxelSystem.ApplyBoxEdit(_planetId, op, touchedChunks);

    public int SampleSdfGrid(
        double boxMinX, double boxMinY, double boxMinZ,
        float stepX, float stepY, float stepZ,
        int nx, int ny, int nz,
        ReadOnlySpan<float> terrainHeightsXz,
        int heightsStrideX,
        Span<float> outSdf)
        => AstraVoxelSystem.SampleSdfGrid(
            _planetId, boxMinX, boxMinY, boxMinZ, stepX, stepY, stepZ,
            nx, ny, nz, terrainHeightsXz, heightsStrideX, outSdf);

    public int SaveRegion(string directory) => AstraVoxelSystem.SaveRegion(_planetId, directory);
    public int LoadRegion(string directory) => AstraVoxelSystem.LoadRegion(_planetId, directory);
    public int EditCount => AstraVoxelSystem.GetEditCount(_planetId);
    public int WaterChunkCount => AstraVoxelSystem.GetWaterChunkCount(_planetId);

    public int SetWaterChunk(long cx, long cy, long cz, ReadOnlySpan<AstraVoxelWaterCell> cells)
        => AstraVoxelSystem.SetWaterChunk(_planetId, cx, cy, cz, cells);

    public int GetWaterChunk(long cx, long cy, long cz, Span<AstraVoxelWaterCell> outCells)
        => AstraVoxelSystem.GetWaterChunk(_planetId, cx, cy, cz, outCells);

    public bool MeshWaterChunk(
        int lod, long cx, long cy, long cz,
        Span<AstraVoxelVertex> verts,
        Span<int> indices,
        out int vertCount,
        out int indexCount)
        => AstraVoxelSystem.MeshWaterChunk(_planetId, lod, cx, cy, cz, verts, indices, out vertCount, out indexCount);

    public void Dispose()
    {
        if (_disposed) return;
        _disposed = true;
        AstraVoxelSystem.DestroyPlanet(_planetId);
        _planetId = 0;
    }
}

public static unsafe class AstraVoxelSystem
{
    private sealed class ManagedPlanet
    {
        public AstraVoxelPlanetDesc Desc;
        public AstraVoxelBodyShapeDesc BodyShape;
        public readonly List<AstraVoxelEditOp> Edits = new();
        public readonly List<AstraVoxelCapsuleEditOp> CapsuleEdits = new();
        public readonly Dictionary<(long Cx, long Cy, long Cz), AstraVoxelWaterCell[]> WaterChunks = new();
    }

    private static readonly object LockObj = new();
    private static readonly Dictionary<long, ManagedPlanet> ManagedPlanets = new();
    private static long _nextManagedId = 1;

    public static bool IsNativeAvailable => AstraVoxelAbi.IsAvailable;

    internal static long CreatePlanet(ref AstraVoxelPlanetDesc desc)
    {
        lock (LockObj)
        {
            long id;
            if (AstraVoxelAbi.IsAvailable)
            {
                fixed (AstraVoxelPlanetDesc* p = &desc)
                {
                    id = AstraVoxelAbi.CreatePlanetFn(p);
                }
            }
            else
            {
                id = _nextManagedId++;
            }
            ManagedPlanets[id] = new ManagedPlanet { Desc = desc };
            return id;
        }
    }

    internal static long CreatePlanetEx(ref AstraVoxelPlanetExDesc desc)
    {
        lock (LockObj)
        {
            long id;
            if (AstraVoxelAbi.HasBiomeDna)
            {
                fixed (AstraVoxelPlanetExDesc* p = &desc)
                {
                    id = AstraVoxelAbi.CreatePlanetExFn(p);
                }
            }
            else if (AstraVoxelAbi.IsAvailable)
            {
                fixed (AstraVoxelPlanetDesc* p = &desc.Base)
                {
                    id = AstraVoxelAbi.CreatePlanetFn(p);
                }
            }
            else
            {
                id = _nextManagedId++;
            }
            ManagedPlanets[id] = new ManagedPlanet { Desc = desc.Base };
            return id;
        }
    }

    internal static void UpdatePlanetEx(long id, ref AstraVoxelPlanetExDesc desc)
    {
        if (id <= 0) return;
        lock (LockObj)
        {
            if (AstraVoxelAbi.HasBiomeDna)
            {
                fixed (AstraVoxelPlanetExDesc* p = &desc)
                {
                    AstraVoxelAbi.UpdatePlanetExFn(id, p);
                }
            }
            else if (AstraVoxelAbi.IsAvailable)
            {
                fixed (AstraVoxelPlanetDesc* p = &desc.Base)
                {
                    AstraVoxelAbi.UpdatePlanetFn(id, p);
                }
            }
            if (ManagedPlanets.TryGetValue(id, out var mp))
                mp.Desc = desc.Base;
        }
    }

    internal static int SampleBiome(long id, double wx, double wy, double wz, out float temp, out float humidity, out float continentalness)
    {
        temp = 0.5f;
        humidity = 0.5f;
        continentalness = 0.5f;
        if (id <= 0 || !AstraVoxelAbi.HasBiomeDna) return 0;
        fixed (float* pt = &temp)
        fixed (float* ph = &humidity)
        fixed (float* pc = &continentalness)
        {
            return AstraVoxelAbi.SampleBiomeFn(id, wx, wy, wz, pt, ph, pc);
        }
    }

    internal static int ScatterChunkGrass(long id, int lod, long cx, long cy, long cz, float densityScale, Span<AstraVoxelGrassInstance> outInstances)
    {
        if (id <= 0 || outInstances.IsEmpty) return 0;
        if (AstraVoxelAbi.ScatterChunkGrassFn != null)
        {
            fixed (AstraVoxelGrassInstance* p = outInstances)
            {
                return AstraVoxelAbi.ScatterChunkGrassFn(id, lod, cx, cy, cz, densityScale, p, outInstances.Length);
            }
        }

        // Managed fallback when running outside native Godot/Astra host
        ManagedPlanet? mp;
        lock (LockObj) { ManagedPlanets.TryGetValue(id, out mp); }
        if (mp == null) return 0;
        int span = Math.Clamp(mp.Desc.ChunkSpan, 4, 32);
        float vox = MathF.Max(0.25f, mp.Desc.BaseVoxelSizeM) * (1 << Math.Clamp(lod, 0, 5));
        double ox = cx * (double)span * vox, oy = cy * (double)span * vox, oz = cz * (double)span * vox;
        int count = 0;
        for (int z = 0; z < span && count < outInstances.Length; z++)
        {
            for (int y = 0; y < span && count < outInstances.Length; y++)
            {
                for (int x = 0; x < span && count < outInstances.Length; x++)
                {
                    float s0 = EvaluateSdf(id, ox + x * vox, oy + y * vox, oz + z * vox, out int mat);
                    float sy = EvaluateSdf(id, ox + x * vox, oy + (y + 1) * vox, oz + z * vox, out _);
                    if ((s0 < 0f) != (sy < 0f) && mat == 1)
                    {
                        outInstances[count++] = new AstraVoxelGrassInstance
                        {
                            Px = (x + 0.5f) * vox,
                            Py = (y + 0.5f) * vox,
                            Pz = (z + 0.5f) * vox,
                            Nx = 0f, Ny = 1f, Nz = 0f,
                            Scale = 1.0f, Tint = 0.5f, Seed = (uint)(x * 73856093 ^ y * 19349663 ^ z * 83492791),
                        };
                    }
                }
            }
        }
        return count;
    }

    internal static void UpdatePlanet(long id, ref AstraVoxelPlanetDesc desc)
    {
        if (id <= 0) return;
        lock (LockObj)
        {
            if (AstraVoxelAbi.IsAvailable)
            {
                fixed (AstraVoxelPlanetDesc* p = &desc)
                {
                    AstraVoxelAbi.UpdatePlanetFn(id, p);
                }
            }
            if (ManagedPlanets.TryGetValue(id, out var st)) st.Desc = desc;
        }
    }

    internal static bool SetPlanetShape(long id, ref AstraVoxelBodyShapeDesc shape)
    {
        if (id <= 0 || shape.Shape < (int)AstraVoxelBodyShape.Sphere || shape.Shape > (int)AstraVoxelBodyShape.HollowShell)
            return false;
        lock (LockObj)
        {
            bool ok = true;
            if (AstraVoxelAbi.HasBodyShape)
            {
                fixed (AstraVoxelBodyShapeDesc* p = &shape)
                {
                    ok = AstraVoxelAbi.SetPlanetShapeFn(id, p) != 0;
                }
            }
            if (ManagedPlanets.TryGetValue(id, out var st))
                st.BodyShape = shape;
            return ok;
        }
    }

    internal static void DestroyPlanet(long id)
    {
        if (id <= 0) return;
        lock (LockObj)
        {
            if (AstraVoxelAbi.IsAvailable) AstraVoxelAbi.DestroyPlanetFn(id);
            ManagedPlanets.Remove(id);
        }
    }

    public static void ClearPlanets()
    {
        lock (LockObj)
        {
            if (AstraVoxelAbi.IsAvailable) AstraVoxelAbi.ClearPlanetsFn();
            ManagedPlanets.Clear();
        }
    }

    public static float EvaluateSdf(long planetId, double wx, double wy, double wz, out int materialId)
    {
        if (AstraVoxelAbi.IsAvailable)
        {
            int mat = 1;
            float s = AstraVoxelAbi.EvaluateSdfFn(planetId, wx, wy, wz, &mat);
            materialId = mat;
            return s;
        }

        lock (LockObj)
        {
            if (!ManagedPlanets.TryGetValue(planetId, out var st))
            {
                materialId = 0;
                return 1000f;
            }
            return EvalManagedSdf(st, wx, wy, wz, out materialId);
        }
    }

    public static int ApplyEdit(long planetId, in AstraVoxelEditOp op, Span<AstraVoxelChunkKey> touchedChunks)
    {
        if (AstraVoxelAbi.IsAvailable)
        {
            fixed (AstraVoxelEditOp* pOp = &op)
            fixed (AstraVoxelChunkKey* pOut = touchedChunks)
            {
                return AstraVoxelAbi.ApplyEditFn(planetId, pOp, pOut, touchedChunks.Length);
            }
        }

        lock (LockObj)
        {
            if (!ManagedPlanets.TryGetValue(planetId, out var st)) return 0;
            st.Edits.Add(op);
            double cs = st.Desc.ChunkSpan * st.Desc.BaseVoxelSizeM;
            double pad = op.RadiusM + op.SmoothnessM + cs * 0.25;
            long x0 = (long)Math.Floor((op.CenterX - pad) / cs);
            long x1 = (long)Math.Floor((op.CenterX + pad) / cs);
            long y0 = (long)Math.Floor((op.CenterY - pad) / cs);
            long y1 = (long)Math.Floor((op.CenterY + pad) / cs);
            long z0 = (long)Math.Floor((op.CenterZ - pad) / cs);
            long z1 = (long)Math.Floor((op.CenterZ + pad) / cs);
            int written = 0;
            for (long cz = z0; cz <= z1; cz++)
                for (long cy = y0; cy <= y1; cy++)
                    for (long cx = x0; cx <= x1; cx++)
                    {
                        if (written < touchedChunks.Length)
                            touchedChunks[written] = new AstraVoxelChunkKey { Lod = 0, Cx = cx, Cy = cy, Cz = cz };
                        written++;
                    }
            return written;
        }
    }

    public static bool MeshChunk(
        long planetId, int lod, long cx, long cy, long cz,
        AstraVoxelMesherMode mode,
        Span<AstraVoxelVertex> verts,
        Span<int> indices,
        out int vertCount,
        out int indexCount)
    {
        if (AstraVoxelAbi.IsAvailable)
        {
            int vc = 0, ic = 0;
            fixed (AstraVoxelVertex* pv = verts)
            fixed (int* pi = indices)
            {
                int ok = AstraVoxelAbi.MeshChunkFn(planetId, lod, cx, cy, cz, (int)mode, pv, verts.Length, pi, indices.Length, &vc, &ic);
                vertCount = vc;
                indexCount = ic;
                return ok != 0;
            }
        }

        vertCount = 0;
        indexCount = 0;
        return true;
    }

    /// <summary>
    /// Padded side of a heightfield chunk, taken from the length of its square sample arrays
    /// (cells per side + 2: 16, 32 and 64 cells give 18, 34 and 66). Returns 0 when the length
    /// is not a perfect square or its side is outside 18 to 66.
    /// </summary>
    internal static int HeightfieldPaddedSide(int sampleCount)
    {
        if (sampleCount < 18 * 18 || sampleCount > 66 * 66) return 0;
        int root = (int)Math.Sqrt(sampleCount);
        for (int side = root - 1; side <= root + 1; side++)
        {
            if (side >= 18 && side <= 66 && side * side == sampleCount) return side;
        }
        return 0;
    }

    /// <summary>
    /// Native procedural terrain columns into caller-owned buffers: no managed allocation. Returns false
    /// when the engine has no such export (the caller then uses its managed sampler) or the arguments are
    /// invalid. Thread-safe and reentrant.
    /// </summary>
    public static bool GenerateTerrainColumns(
        in AstraVoxelTerrainColumnsDesc desc,
        Span<float> heights,
        Span<byte> materialIds,
        Span<uint> packedRgb8)
    {
        if (!AstraVoxelAbi.HasTerrainColumns)
            return false;
        long count = (long)desc.CountX * desc.CountZ;
        if (desc.CountX <= 0 || desc.CountZ <= 0 || count > heights.Length || count > materialIds.Length || count > packedRgb8.Length)
            return false;
        int capacity = (int)count;
        fixed (AstraVoxelTerrainColumnsDesc* pd = &desc)
        fixed (float* ph = heights)
        fixed (byte* pm = materialIds)
        fixed (uint* pc = packedRgb8)
        {
            return AstraVoxelAbi.GenerateTerrainColumnsFn(pd, ph, pm, pc, capacity) == capacity;
        }
    }

    public static bool MeshHeightfieldChunk(
        long planetId, int lod, long cx, long cz,
        float voxelSizeM, uint seed,
        ReadOnlySpan<float> heights,
        ReadOnlySpan<byte> materialIds,
        ReadOnlySpan<uint> packedRgb8,
        bool extractColliderFaces,
        bool extractHeightmap,
        Span<AstraVoxelVertex> verts,
        Span<int> indices,
        Span<float> colliderXyz,
        Span<float> heightmap,
        out int vertCount,
        out int indexCount,
        out int colliderFloatCount)
    {
        vertCount = 0;
        indexCount = 0;
        colliderFloatCount = 0;
        // The three sample arrays must describe the same square chunk; its size comes from them.
        int paddedSide = HeightfieldPaddedSide(heights.Length);
        if (paddedSide == 0 || materialIds.Length != heights.Length || packedRgb8.Length != heights.Length ||
            verts.IsEmpty || indices.IsEmpty || voxelSizeM <= 0f)
        {
            return false;
        }

        if (AstraVoxelAbi.HasHeightfieldMesher)
        {
            fixed (float* ph = heights)
            fixed (byte* pm = materialIds)
            fixed (uint* pc = packedRgb8)
            fixed (AstraVoxelVertex* pv = verts)
            fixed (int* pi = indices)
            fixed (float* pcol = colliderXyz)
            fixed (float* phm = heightmap)
            {
                var desc = new AstraVoxelHeightfieldChunkDesc
                {
                    PlanetId = planetId,
                    Lod = lod,
                    Cx = cx,
                    Cz = cz,
                    VoxelSizeM = voxelSizeM,
                    Seed = seed,
                    PaddedSide = paddedSide,
                    Heights = (IntPtr)ph,
                    MaterialIds = (IntPtr)pm,
                    PackedRgb8 = (IntPtr)pc,
                    ExtractColliderFaces = extractColliderFaces ? 1 : 0,
                    ExtractHeightmap = extractHeightmap ? 1 : 0,
                };
                int vc = 0, ic = 0, cc = 0;
                int ok = AstraVoxelAbi.MeshHeightfieldChunkFn(
                    &desc, pv, verts.Length, &vc, pi, indices.Length, &ic,
                    pcol, colliderXyz.Length, &cc, phm, heightmap.Length);
                vertCount = vc;
                indexCount = ic;
                colliderFloatCount = cc;
                return ok != 0;
            }
        }

        return MeshHeightfieldChunkManaged(
            planetId, lod, cx, cz, voxelSizeM, seed,
            heights, materialIds, packedRgb8, extractColliderFaces, extractHeightmap,
            verts, indices, colliderXyz, heightmap,
            out vertCount, out indexCount, out colliderFloatCount);
    }

    public static int ApplyBoxEdit(long planetId, in AstraVoxelBoxEditOp op, Span<AstraVoxelChunkKey> touchedChunks)
    {
        if (planetId <= 0) return 0;
        if (!AstraVoxelAbi.HasBoxEdit) return 0; // needs the rebuilt native module
        fixed (AstraVoxelBoxEditOp* pOp = &op)
        fixed (AstraVoxelChunkKey* pOut = touchedChunks)
        {
            return AstraVoxelAbi.ApplyBoxEditFn(planetId, pOp, pOut, touchedChunks.Length);
        }
    }

    public static int ApplyCapsuleEdit(long planetId, in AstraVoxelCapsuleEditOp op, Span<AstraVoxelChunkKey> touchedChunks)
    {
        if (planetId <= 0) return 0;
        if (AstraVoxelAbi.HasHeightfieldMesher)
        {
            fixed (AstraVoxelCapsuleEditOp* pOp = &op)
            fixed (AstraVoxelChunkKey* pOut = touchedChunks)
            {
                return AstraVoxelAbi.ApplyCapsuleEditFn(planetId, pOp, pOut, touchedChunks.Length);
            }
        }

        lock (LockObj)
        {
            if (!ManagedPlanets.TryGetValue(planetId, out var st)) return 0;
            st.CapsuleEdits.Add(op);
            double cs = Math.Max(4, st.Desc.ChunkSpan) * Math.Max(0.25, st.Desc.BaseVoxelSizeM);
            double pad = op.RadiusM + op.SmoothnessM + cs * 0.25;
            double minX = Math.Min(op.X1, op.X2) - pad;
            double maxX = Math.Max(op.X1, op.X2) + pad;
            double minY = Math.Min(op.Y1, op.Y2) - pad;
            double maxY = Math.Max(op.Y1, op.Y2) + pad;
            double minZ = Math.Min(op.Z1, op.Z2) - pad;
            double maxZ = Math.Max(op.Z1, op.Z2) + pad;
            long x0 = (long)Math.Floor(minX / cs);
            long x1 = (long)Math.Floor(maxX / cs);
            long y0 = (long)Math.Floor(minY / cs);
            long y1 = (long)Math.Floor(maxY / cs);
            long z0 = (long)Math.Floor(minZ / cs);
            long z1 = (long)Math.Floor(maxZ / cs);
            int written = 0;
            for (long cz = z0; cz <= z1; cz++)
                for (long cy = y0; cy <= y1; cy++)
                    for (long cx = x0; cx <= x1; cx++)
                    {
                        if (written < touchedChunks.Length)
                            touchedChunks[written] = new AstraVoxelChunkKey { Lod = 0, Cx = cx, Cy = cy, Cz = cz };
                        written++;
                    }
            return written;
        }
    }

    public static int SampleSdfGrid(
        long planetId,
        double boxMinX, double boxMinY, double boxMinZ,
        float stepX, float stepY, float stepZ,
        int nx, int ny, int nz,
        ReadOnlySpan<float> terrainHeightsXz,
        int heightsStrideX,
        Span<float> outSdf)
    {
        if (nx <= 0 || ny <= 0 || nz <= 0 || outSdf.Length < nx * ny * nz) return 0;
        if (!terrainHeightsXz.IsEmpty && heightsStrideX <= 0) return 0;

        if (AstraVoxelAbi.HasHeightfieldMesher)
        {
            fixed (float* ph = terrainHeightsXz)
            fixed (float* po = outSdf)
            {
                return AstraVoxelAbi.SampleSdfGridFn(
                    planetId, boxMinX, boxMinY, boxMinZ, stepX, stepY, stepZ,
                    nx, ny, nz, ph, heightsStrideX, po);
            }
        }

        AstraVoxelEditOp[] edits;
        AstraVoxelCapsuleEditOp[] capsules;
        AstraVoxelPlanetDesc desc = default;
        bool hasPlanet = false;
        lock (LockObj)
        {
            if (ManagedPlanets.TryGetValue(planetId, out var st))
            {
                desc = st.Desc;
                edits = st.Edits.ToArray();
                capsules = st.CapsuleEdits.ToArray();
                hasPlanet = true;
            }
            else
            {
                edits = Array.Empty<AstraVoxelEditOp>();
                capsules = Array.Empty<AstraVoxelCapsuleEditOp>();
            }
        }

        for (int iz = 0; iz < nz; iz++)
        {
            double wz = boxMinZ + iz * (double)stepZ;
            for (int iy = 0; iy < ny; iy++)
            {
                double wy = boxMinY + iy * (double)stepY;
                for (int ix = 0; ix < nx; ix++)
                {
                    double wx = boxMinX + ix * (double)stepX;
                    float sdf;
                    if (!terrainHeightsXz.IsEmpty)
                    {
                        float h = terrainHeightsXz[iz * heightsStrideX + ix];
                        sdf = (float)(wy - h);
                        float naturalSdf = sdf;
                        int mat = 0;
                        int naturalMat = mat;
                        for (int e = 0; e < edits.Length; e++)
                        {
                            sdf = ApplyEditOpManaged(edits[e], sdf, naturalSdf, wx, wy, wz, ref mat);
                            if (mat == 0) mat = naturalMat;
                        }
                        for (int c = 0; c < capsules.Length; c++)
                            sdf = ApplyCapsuleOpManaged(capsules[c], sdf, wx, wy, wz, ref mat);
                    }
                    else if (hasPlanet)
                    {
                        sdf = EvalManagedSdfValues(desc, edits, capsules, wx, wy, wz, out _);
                    }
                    else
                    {
                        sdf = 1000f;
                    }
                    outSdf[(iz * ny + iy) * nx + ix] = sdf;
                }
            }
        }
        return nx * ny * nz;
    }

    internal static int SetWaterChunk(long planetId, long cx, long cy, long cz, ReadOnlySpan<AstraVoxelWaterCell> cells)
    {
        if (planetId <= 0) return 0;
        if (AstraVoxelAbi.HasWaterChunks)
        {
            if (cells.IsEmpty) return AstraVoxelAbi.SetWaterChunkFn(planetId, cx, cy, cz, null, 0);
            fixed (AstraVoxelWaterCell* p = cells)
            {
                return AstraVoxelAbi.SetWaterChunkFn(planetId, cx, cy, cz, p, cells.Length);
            }
        }
        lock (LockObj)
        {
            if (!ManagedPlanets.TryGetValue(planetId, out var st)) return 0;
            var key = (cx, cy, cz);
            if (cells.IsEmpty)
            {
                st.WaterChunks.Remove(key);
                return 1;
            }
            bool anyWet = false;
            for (int i = 0; i < cells.Length; i++)
            {
                if (cells[i].DepthM > 0.0005f) { anyWet = true; break; }
            }
            if (!anyWet)
            {
                st.WaterChunks.Remove(key);
                return 1;
            }
            st.WaterChunks[key] = cells.ToArray();
            return cells.Length;
        }
    }

    internal static int GetWaterChunk(long planetId, long cx, long cy, long cz, Span<AstraVoxelWaterCell> outCells)
    {
        if (planetId <= 0) return -1;
        if (AstraVoxelAbi.HasWaterChunks)
        {
            fixed (AstraVoxelWaterCell* p = outCells)
            {
                return AstraVoxelAbi.GetWaterChunkFn(planetId, cx, cy, cz, p, outCells.Length);
            }
        }
        lock (LockObj)
        {
            if (!ManagedPlanets.TryGetValue(planetId, out var st)) return -1;
            if (!st.WaterChunks.TryGetValue((cx, cy, cz), out var arr)) return 0;
            int copyN = Math.Min(arr.Length, outCells.Length);
            arr.AsSpan(0, copyN).CopyTo(outCells);
            return arr.Length;
        }
    }

    internal static int GetWaterChunkCount(long planetId)
    {
        if (planetId <= 0) return 0;
        if (AstraVoxelAbi.HasWaterChunks) return AstraVoxelAbi.GetWaterChunkCountFn(planetId);
        lock (LockObj)
        {
            return ManagedPlanets.TryGetValue(planetId, out var st) ? st.WaterChunks.Count : 0;
        }
    }

    internal static bool MeshWaterChunk(
        long planetId, int lod, long cx, long cy, long cz,
        Span<AstraVoxelVertex> verts,
        Span<int> indices,
        out int vertCount,
        out int indexCount)
    {
        if (AstraVoxelAbi.HasWaterChunks)
        {
            int vc = 0, ic = 0;
            fixed (AstraVoxelVertex* pv = verts)
            fixed (int* pi = indices)
            {
                int ok = AstraVoxelAbi.MeshWaterChunkFn(planetId, lod, cx, cy, cz, pv, verts.Length, pi, indices.Length, &vc, &ic);
                vertCount = vc;
                indexCount = ic;
                return ok != 0;
            }
        }
        vertCount = 0;
        indexCount = 0;
        return true;
    }

    public static int SaveRegion(long planetId, string directory)
    {
        if (string.IsNullOrWhiteSpace(directory) || planetId <= 0) return 0;
        if (AstraVoxelAbi.IsAvailable)
        {
            byte[] utf8 = Encoding.UTF8.GetBytes(directory + '\0');
            fixed (byte* p = utf8)
            {
                return AstraVoxelAbi.SaveRegionFn(planetId, p);
            }
        }

        lock (LockObj)
        {
            if (!ManagedPlanets.TryGetValue(planetId, out var st)) return 0;
            if (st.Edits.Count == 0 && st.CapsuleEdits.Count == 0) return 0;
            Directory.CreateDirectory(directory);
            int saved = 0;
            if (st.Edits.Count > 0)
            {
                string path = Path.Combine(directory, $"planet_{st.Desc.Seed}.avox");
                using var fs = new FileStream(path, FileMode.Create, FileAccess.Write);
                using var bw = new BinaryWriter(fs);
                bw.Write((byte)'A'); bw.Write((byte)'V'); bw.Write((byte)'O'); bw.Write((byte)'X');
                bw.Write((uint)1);
                bw.Write((uint)st.Edits.Count);
                foreach (var e in st.Edits)
                {
                    ReadOnlySpan<byte> bytes = MemoryMarshal.AsBytes(MemoryMarshal.CreateReadOnlySpan(ref UnsafeRef(e), 1));
                    bw.Write(bytes);
                }
                saved += st.Edits.Count;
            }
            if (st.CapsuleEdits.Count > 0)
            {
                string capsulePath = Path.Combine(directory, $"planet_{st.Desc.Seed}.acaps");
                using var cfs = new FileStream(capsulePath, FileMode.Create, FileAccess.Write);
                using var cbw = new BinaryWriter(cfs);
                cbw.Write((byte)'A'); cbw.Write((byte)'C'); cbw.Write((byte)'A'); cbw.Write((byte)'P');
                cbw.Write((uint)1);
                cbw.Write((uint)st.CapsuleEdits.Count);
                foreach (var e in st.CapsuleEdits)
                {
                    ReadOnlySpan<byte> bytes = MemoryMarshal.AsBytes(MemoryMarshal.CreateReadOnlySpan(ref UnsafeRefCapsule(e), 1));
                    cbw.Write(bytes);
                }
                saved += st.CapsuleEdits.Count;
            }
            return saved;
        }
    }

    public static int LoadRegion(long planetId, string directory)
    {
        if (string.IsNullOrWhiteSpace(directory) || planetId <= 0) return 0;
        if (AstraVoxelAbi.IsAvailable)
        {
            byte[] utf8 = Encoding.UTF8.GetBytes(directory + '\0');
            fixed (byte* p = utf8)
            {
                return AstraVoxelAbi.LoadRegionFn(planetId, p);
            }
        }

        lock (LockObj)
        {
            if (!ManagedPlanets.TryGetValue(planetId, out var st)) return 0;

            string avoxPath = Path.Combine(directory, $"planet_{st.Desc.Seed}.avox");
            if (File.Exists(avoxPath))
            {
                using var fs = new FileStream(avoxPath, FileMode.Open, FileAccess.Read);
                using var br = new BinaryReader(fs);
                if (fs.Length >= 12 &&
                    br.ReadByte() == 'A' && br.ReadByte() == 'V' && br.ReadByte() == 'O' && br.ReadByte() == 'X')
                {
                    uint version = br.ReadUInt32();
                    uint count = br.ReadUInt32();
                    if (version == 1 && count <= 1_000_000U)
                    {
                        int sz = sizeof(AstraVoxelEditOp);
                        long payloadBytes = (long)count * sz;
                        st.Edits.Clear();
                        if (fs.Length - fs.Position >= payloadBytes)
                        {
                            byte[] payload = br.ReadBytes((int)payloadBytes);
                            var ops = MemoryMarshal.Cast<byte, AstraVoxelEditOp>(payload);
                            for (int i = 0; i < ops.Length; i++) st.Edits.Add(ops[i]);
                        }
                    }
                }
            }

            string capsPath = Path.Combine(directory, $"planet_{st.Desc.Seed}.acaps");
            if (File.Exists(capsPath))
            {
                using var fs = new FileStream(capsPath, FileMode.Open, FileAccess.Read);
                using var br = new BinaryReader(fs);
                if (fs.Length >= 12 &&
                    br.ReadByte() == 'A' && br.ReadByte() == 'C' && br.ReadByte() == 'A' && br.ReadByte() == 'P')
                {
                    uint version = br.ReadUInt32();
                    uint count = br.ReadUInt32();
                    if (version == 1 && count <= 1_000_000U)
                    {
                        int sz = sizeof(AstraVoxelCapsuleEditOp);
                        long payloadBytes = (long)count * sz;
                        st.CapsuleEdits.Clear();
                        if (fs.Length - fs.Position >= payloadBytes)
                        {
                            byte[] payload = br.ReadBytes((int)payloadBytes);
                            var ops = MemoryMarshal.Cast<byte, AstraVoxelCapsuleEditOp>(payload);
                            for (int i = 0; i < ops.Length; i++) st.CapsuleEdits.Add(ops[i]);
                        }
                    }
                }
            }

            return st.Edits.Count + st.CapsuleEdits.Count;
        }
    }

    public static int GetEditCount(long planetId)
    {
        if (AstraVoxelAbi.IsAvailable) return AstraVoxelAbi.GetEditCountFn(planetId);
        lock (LockObj)
        {
            return ManagedPlanets.TryGetValue(planetId, out var st) ? st.Edits.Count + st.CapsuleEdits.Count : 0;
        }
    }

    private static ref AstraVoxelEditOp UnsafeRef(in AstraVoxelEditOp op)
        => ref System.Runtime.CompilerServices.Unsafe.AsRef(in op);

    private static ref AstraVoxelCapsuleEditOp UnsafeRefCapsule(in AstraVoxelCapsuleEditOp op)
        => ref System.Runtime.CompilerServices.Unsafe.AsRef(in op);

    private static double CapsuleSegmentDistance(
        double px, double py, double pz,
        double x1, double y1, double z1,
        double x2, double y2, double z2)
    {
        double abx = x2 - x1, aby = y2 - y1, abz = z2 - z1;
        double apx = px - x1, apy = py - y1, apz = pz - z1;
        double ab2 = abx * abx + aby * aby + abz * abz;
        double t = ab2 > 1e-12 ? (apx * abx + apy * aby + apz * abz) / ab2 : 0.0;
        t = Math.Clamp(t, 0.0, 1.0);
        double qx = x1 + abx * t, qy = y1 + aby * t, qz = z1 + abz * t;
        double dx = px - qx, dy = py - qy, dz = pz - qz;
        return Math.Sqrt(dx * dx + dy * dy + dz * dz);
    }

    private static float SmoothMin(float a, float b, float k)
    {
        if (k <= 1e-4f) return MathF.Min(a, b);
        float h = MathF.Max(k - MathF.Abs(a - b), 0f) / k;
        return MathF.Min(a, b) - h * h * k * 0.25f;
    }

    private static float SmoothMax(float a, float b, float k) => -SmoothMin(-a, -b, k);

    private static float Smoothstep01(float edge0, float edge1, float x)
    {
        if (MathF.Abs(edge1 - edge0) <= 1e-6f) return x >= edge0 ? 1f : 0f;
        float t = Math.Clamp((x - edge0) / (edge1 - edge0), 0f, 1f);
        return t * t * (3f - 2f * t);
    }

    private static float Hash31(long x, long y, long z, uint seed)
    {
        unchecked
        {
            ulong h = (ulong)x * 374761393UL + (ulong)y * 668265263UL + (ulong)z * 2147483647UL + (ulong)seed * 1597334677UL;
            h = (h ^ (h >> 13)) * 1274126177UL;
            h ^= h >> 16;
            return (float)(h & 0x00FFFFFFUL) / 16777216f;
        }
    }

    private static float ValueNoise3D(double x, double y, double z, uint seed)
    {
        long ix = (long)Math.Floor(x), iy = (long)Math.Floor(y), iz = (long)Math.Floor(z);
        float fx = (float)(x - (double)ix), fy = (float)(y - (double)iy), fz = (float)(z - (double)iz);
        fx = fx * fx * (3f - 2f * fx);
        fy = fy * fy * (3f - 2f * fy);
        fz = fz * fz * (3f - 2f * fz);

        float c000 = Hash31(ix, iy, iz, seed);
        float c100 = Hash31(ix + 1, iy, iz, seed);
        float c010 = Hash31(ix, iy + 1, iz, seed);
        float c110 = Hash31(ix + 1, iy + 1, iz, seed);
        float c001 = Hash31(ix, iy, iz + 1, seed);
        float c101 = Hash31(ix + 1, iy, iz + 1, seed);
        float c011 = Hash31(ix, iy + 1, iz + 1, seed);
        float c111 = Hash31(ix + 1, iy + 1, iz + 1, seed);

        float x00 = c000 + (c100 - c000) * fx;
        float x10 = c010 + (c110 - c010) * fx;
        float x01 = c001 + (c101 - c001) * fx;
        float x11 = c011 + (c111 - c011) * fx;
        float y0 = x00 + (x10 - x00) * fy;
        float y1 = x01 + (x11 - x01) * fy;
        return (y0 + (y1 - y0) * fz) * 2f - 1f;
    }

    private static float Fbm3D(double x, double y, double z, uint seed, int octaves)
    {
        float sum = 0f;
        float amp = 0.5f;
        double freq = 1.0;
        for (int i = 0; i < octaves; i++)
        {
            sum += amp * ValueNoise3D(x * freq, y * freq, z * freq, seed + (uint)(i * 101));
            freq *= 2.03;
            amp *= 0.5f;
        }
        return sum;
    }

    private static float ApplyEditOpManaged(in AstraVoxelEditOp op, float baseSdf, float naturalSdf, double wx, double wy, double wz, ref int matId)
    {
        float dx = (float)(wx - op.CenterX);
        float dy = (float)(wy - op.CenterY);
        float dz = (float)(wz - op.CenterZ);
        float dist = MathF.Sqrt(dx * dx + dy * dy + dz * dz);

        if (op.Kind == (int)AstraVoxelEditKind.RestoreSphere)
        {
            if (dist < op.RadiusM)
            {
                float innerR = MathF.Max(0f, op.RadiusM - MathF.Max(0.25f, op.SmoothnessM));
                float blend = op.RadiusM > innerR + 1e-4f ? Smoothstep01(op.RadiusM, innerR, dist) : 1f;
                if (blend > 0.35f) matId = 0;
                return baseSdf + (naturalSdf - baseSdf) * blend;
            }
            return baseSdf;
        }

        float fracture = 0f;
        if (op.BrushProfile == (int)AstraVoxelBrushProfile.VoronoiFracture ||
            op.BrushProfile == (int)AstraVoxelBrushProfile.GeologicalFull)
        {
            fracture = ValueNoise3D(wx * 0.35, wy * 0.35, wz * 0.35, op.Seed) * (op.RadiusM * 0.14f);
        }

        float dSphere = dist - (op.RadiusM + fracture);
        if (op.Kind == (int)AstraVoxelEditKind.CarveSphere)
        {
            float outSdf = SmoothMax(baseSdf, -dSphere, op.SmoothnessM);
            if (op.BrushProfile == (int)AstraVoxelBrushProfile.CraterEjectaRim ||
                op.BrushProfile == (int)AstraVoxelBrushProfile.GeologicalFull)
            {
                float rimBand = MathF.Exp(-MathF.Pow((dist - op.RadiusM * 1.12f) / MathF.Max(0.5f, op.RadiusM * 0.22f), 2f));
                outSdf -= rimBand * (op.RadiusM * 0.16f);
            }
            if (dSphere < op.SmoothnessM && op.MaterialId > 0) matId = op.MaterialId;
            return outSdf;
        }

        float addSdf = SmoothMin(baseSdf, dSphere, op.SmoothnessM);
        if (dSphere < op.SmoothnessM && op.MaterialId > 0) matId = op.MaterialId;
        return addSdf;
    }

    private static float ApplyCapsuleOpManaged(in AstraVoxelCapsuleEditOp op, float baseSdf, double wx, double wy, double wz, ref int matId)
    {
        double dist = CapsuleSegmentDistance(wx, wy, wz, op.X1, op.Y1, op.Z1, op.X2, op.Y2, op.Z2);

        float fracture = 0f;
        if (op.BrushProfile == (int)AstraVoxelBrushProfile.VoronoiFracture ||
            op.BrushProfile == (int)AstraVoxelBrushProfile.GeologicalFull)
        {
            fracture = ValueNoise3D(wx * 0.35, wy * 0.35, wz * 0.35, op.Seed) * (op.RadiusM * 0.14f);
        }

        float dCap = (float)dist - (op.RadiusM + fracture);
        float outSdf = SmoothMax(baseSdf, -dCap, op.SmoothnessM);
        if (dCap < op.SmoothnessM && op.MaterialId > 0) matId = op.MaterialId;
        return outSdf;
    }

    private static float EvalManagedSdfValues(
        in AstraVoxelPlanetDesc desc,
        ReadOnlySpan<AstraVoxelEditOp> edits,
        ReadOnlySpan<AstraVoxelCapsuleEditOp> capsules,
        double wx, double wy, double wz,
        out int materialId,
        in AstraVoxelBodyShapeDesc shape = default)
    {
        double dx = wx - desc.CenterX, dy = wy - desc.CenterY, dz = wz - desc.CenterZ;
        float sdf;
        int mat;

        if (shape.Shape == (int)AstraVoxelBodyShape.Sphere)
        {
            double r = Math.Sqrt(dx * dx + dy * dy + dz * dz);
            double invR = r > 1e-6 ? 1.0 / r : 1.0;
            double ux = dx * invR, uy = dy * invR, uz = dz * invR;

            bool isMicro = desc.RadiusM < 2000.0;
            double scaleRatio = isMicro ? Math.Clamp(desc.RadiusM / 2000.0, 0.005, 1.0) : 1.0;

            double noiseScale = Math.Max(1.0, desc.RadiusM * (double)MathF.Max(1e-5f, desc.MacroFrequency));
            if (desc.RadiusM < 500.0)
            {
                noiseScale = Math.Clamp(noiseScale, 2.5, 16.0);
            }
            float h = Fbm3D(ux * noiseScale, uy * noiseScale, uz * noiseScale, desc.Seed, 4);

            double surfR = desc.RadiusM + (double)h * (double)desc.TerrainAmplitudeM;
            sdf = (float)(r - surfR);
            float stratumDepth = isMicro ? MathF.Max(0.8f, 8f * (float)scaleRatio) : 8f;
            mat = sdf < -stratumDepth ? 2 : 1;

            uint cseed = desc.Seed + 777U;
            float caveMinDepth = isMicro ? MathF.Max(0.5f, 1.5f * (float)scaleRatio) : 1.5f;
            float caveMaxDepth = isMicro ? MathF.Min((float)desc.RadiusM * 0.55f, MathF.Max(3.5f, 140f * (float)scaleRatio)) : 140f;
            if (desc.CaveStrength > 0.01f && sdf < -caveMinDepth && sdf > -caveMaxDepth)
            {
                double caveFreq = isMicro ? (0.045 * Math.Clamp(2000.0 / desc.RadiusM, 1.0, 12.0)) : 0.045;
                float caveCarveScale = isMicro ? MathF.Max(2.5f, 18f * (float)scaleRatio) : 18f;
                float caveN = ValueNoise3D(wx * caveFreq, wy * caveFreq, wz * caveFreq, cseed);
                float thresh = 0.68f - Math.Clamp(desc.CaveStrength, 0f, 1f) * 0.25f;
                if (caveN > thresh)
                {
                    sdf = MathF.Max(sdf, (caveN - thresh) * caveCarveScale);
                }
            }
        }
        else
        {
            double baseSdf;
            double refR;
            switch ((AstraVoxelBodyShape)shape.Shape)
            {
                case AstraVoxelBodyShape.Capsule:
                {
                    double halfLen = Math.Max(0.0, (double)shape.ParamA);
                    double tubeR = Math.Max(1.0, (double)shape.ParamB);
                    double cy = Math.Clamp(dy, -halfLen, halfLen);
                    double qy = dy - cy;
                    baseSdf = Math.Sqrt(dx * dx + qy * qy + dz * dz) - tubeR;
                    refR = tubeR;
                    break;
                }
                case AstraVoxelBodyShape.Disk:
                {
                    double diskR = Math.Max(1.0, (double)shape.ParamA);
                    double halfThick = Math.Max(0.5, (double)shape.ParamB);
                    double rXz = Math.Sqrt(dx * dx + dz * dz);
                    double dR = rXz - diskR;
                    double dY = Math.Abs(dy) - halfThick;
                    baseSdf = Math.Min(Math.Max(dR, dY), 0.0)
                        + Math.Sqrt(Math.Max(dR, 0.0) * Math.Max(dR, 0.0) + Math.Max(dY, 0.0) * Math.Max(dY, 0.0));
                    refR = Math.Min(diskR, halfThick * 2.0);
                    break;
                }
                case AstraVoxelBodyShape.Torus:
                {
                    double majorR = Math.Max(2.0, (double)shape.ParamA);
                    double minorR = Math.Max(0.5, Math.Min(majorR * 0.9, (double)shape.ParamB));
                    double rXz = Math.Sqrt(dx * dx + dz * dz);
                    double qx = rXz - majorR;
                    baseSdf = Math.Sqrt(qx * qx + dy * dy) - minorR;
                    refR = minorR;
                    break;
                }
                case AstraVoxelBodyShape.HollowShell:
                {
                    double outerR = Math.Max(2.0, (double)shape.ParamA);
                    double thickness = Math.Clamp((double)shape.ParamB, 0.5, outerR - 1.0);
                    double innerR = outerR - thickness;
                    double r = Math.Sqrt(dx * dx + dy * dy + dz * dz);
                    baseSdf = Math.Max(r - outerR, innerR - r);
                    refR = thickness * 0.5;
                    break;
                }
                default:
                {
                    double r = Math.Sqrt(dx * dx + dy * dy + dz * dz);
                    baseSdf = r - Math.Max(1.0, desc.RadiusM);
                    refR = Math.Max(1.0, desc.RadiusM);
                    break;
                }
            }

            double invRef = 1.0 / Math.Max(1.0, refR);
            double nfreq = Math.Clamp((double)MathF.Max(1e-5f, desc.MacroFrequency) * Math.Max(1.0, refR), 0.5, 8.0) * invRef;
            float h = Fbm3D(dx * nfreq, dy * nfreq, dz * nfreq, desc.Seed, 4);
            double maxAmp = refR * 0.25;
            double amp = Math.Min((double)MathF.Max(0f, desc.TerrainAmplitudeM), maxAmp);
            sdf = (float)(baseSdf - (double)h * amp);

            double scaleRatio = Math.Clamp(refR / 2000.0, 0.005, 1.0);
            float stratumDepth = MathF.Max(0.8f, 8f * (float)scaleRatio);
            mat = sdf < -stratumDepth ? 2 : 1;
        }

        float naturalSdf = sdf;
        int naturalMat = mat;
        for (int i = 0; i < edits.Length; i++)
        {
            sdf = ApplyEditOpManaged(edits[i], sdf, naturalSdf, wx, wy, wz, ref mat);
            if (mat == 0) mat = naturalMat;
        }
        for (int i = 0; i < capsules.Length; i++)
            sdf = ApplyCapsuleOpManaged(capsules[i], sdf, wx, wy, wz, ref mat);

        materialId = mat;
        return sdf;
    }

    private static float EvalManagedSdf(ManagedPlanet st, double wx, double wy, double wz, out int materialId)
        => EvalManagedSdfValues(
            st.Desc,
            CollectionsMarshal.AsSpan(st.Edits),
            CollectionsMarshal.AsSpan(st.CapsuleEdits),
            wx, wy, wz,
            out materialId,
            st.BodyShape);

    private static readonly int[,,] HfEdges = new int[,,]
    {
        { { 0, 0, 0 }, { 1, 0, 0 } },
        { { 0, 1, 0 }, { 1, 1, 0 } },
        { { 0, 0, 1 }, { 1, 0, 1 } },
        { { 0, 1, 1 }, { 1, 1, 1 } },
        { { 0, 0, 0 }, { 0, 1, 0 } },
        { { 1, 0, 0 }, { 1, 1, 0 } },
        { { 0, 0, 1 }, { 0, 1, 1 } },
        { { 1, 0, 1 }, { 1, 1, 1 } },
        { { 0, 0, 0 }, { 0, 0, 1 } },
        { { 1, 0, 0 }, { 1, 0, 1 } },
        { { 0, 1, 0 }, { 0, 1, 1 } },
        { { 1, 1, 0 }, { 1, 1, 1 } },
    };

    private ref struct HeightfieldEmitter
    {
        public Span<AstraVoxelVertex> Verts;
        public Span<int> Indices;
        public Span<float> ColliderXyz;
        public bool CollectCollider;
        public int IndexCount;
        public int ColliderFloatCount;

        public void EmitTri(int a, int b, int c, bool addCollider)
        {
            if (a < 0 || b < 0 || c < 0) return;
            if (IndexCount + 3 > Indices.Length) return;
            Indices[IndexCount++] = a;
            Indices[IndexCount++] = b;
            Indices[IndexCount++] = c;
            if (!addCollider || !CollectCollider || ColliderFloatCount + 9 > ColliderXyz.Length) return;
            int dst = ColliderFloatCount;
            ColliderXyz[dst] = Verts[a].Px;
            ColliderXyz[dst + 1] = Verts[a].Py;
            ColliderXyz[dst + 2] = Verts[a].Pz;
            ColliderXyz[dst + 3] = Verts[b].Px;
            ColliderXyz[dst + 4] = Verts[b].Py;
            ColliderXyz[dst + 5] = Verts[b].Pz;
            ColliderXyz[dst + 6] = Verts[c].Px;
            ColliderXyz[dst + 7] = Verts[c].Py;
            ColliderXyz[dst + 8] = Verts[c].Pz;
            ColliderFloatCount += 9;
        }

        public void EmitQuad(int a, int b, int c, int d, float nrmX, float nrmY, float nrmZ, bool addCollider)
        {
            if (a < 0 || b < 0 || c < 0 || d < 0) return;
            if (IndexCount + 6 > Indices.Length) return;
            AstraVoxelVertex p0 = Verts[a];
            AstraVoxelVertex p1 = Verts[b];
            AstraVoxelVertex p2 = Verts[c];
            float e1x = p2.Px - p0.Px, e1y = p2.Py - p0.Py, e1z = p2.Pz - p0.Pz;
            float e2x = p1.Px - p0.Px, e2y = p1.Py - p0.Py, e2z = p1.Pz - p0.Pz;
            float cx = e1y * e2z - e1z * e2y;
            float cy = e1z * e2x - e1x * e2z;
            float cz = e1x * e2y - e1y * e2x;
            bool flip = (cx * nrmX + cy * nrmY + cz * nrmZ) < 0f;
            if (!flip)
            {
                EmitTri(a, b, c, addCollider);
                EmitTri(a, c, d, addCollider);
            }
            else
            {
                EmitTri(a, c, b, addCollider);
                EmitTri(a, d, c, addCollider);
            }
        }

        public void EmitSurfaceQuad(int a, int b, int c, int d)
        {
            float nx = 0f, ny = 0f, nz = 0f;
            if (a >= 0) { nx += Verts[a].Nx; ny += Verts[a].Ny; nz += Verts[a].Nz; }
            if (b >= 0) { nx += Verts[b].Nx; ny += Verts[b].Ny; nz += Verts[b].Nz; }
            if (c >= 0) { nx += Verts[c].Nx; ny += Verts[c].Ny; nz += Verts[c].Nz; }
            if (d >= 0) { nx += Verts[d].Nx; ny += Verts[d].Ny; nz += Verts[d].Nz; }
            float nl = MathF.Sqrt(nx * nx + ny * ny + nz * nz);
            if (nl > 1e-6f)
            {
                nx /= nl;
                ny /= nl;
                nz /= nl;
            }
            else
            {
                nx = 0f;
                ny = 1f;
                nz = 0f;
            }
            EmitQuad(a, b, c, d, nx, ny, nz, true);
        }
    }

    // Both helpers below read the square sample arrays of a heightfield chunk; `side` is its
    // padded side (cells per side + 2) and out-of-range corners are clamped to the edge.
    private static float HfHeightNode(ReadOnlySpan<float> heights, int side, int ix, int iz)
    {
        ix = Math.Clamp(ix, 0, side - 1);
        iz = Math.Clamp(iz, 0, side - 1);
        return heights[iz * side + ix];
    }

    private static uint HfColorAt(ReadOnlySpan<uint> packedRgb8, int side, int ix, int iz)
    {
        ix = Math.Clamp(ix, 0, side - 1);
        iz = Math.Clamp(iz, 0, side - 1);
        return packedRgb8[iz * side + ix];
    }

    private static void HfSkirtNormal(
        ReadOnlySpan<float> heights, int side, float step, int bx, int bz,
        out float nx, out float ny, out float nz)
    {
        float dhx = (HfHeightNode(heights, side, bx + 1, bz) - HfHeightNode(heights, side, bx - 1, bz)) / (2f * step);
        float dhz = (HfHeightNode(heights, side, bx, bz + 1) - HfHeightNode(heights, side, bx, bz - 1)) / (2f * step);
        nx = -dhx;
        ny = 1f;
        nz = -dhz;
        float nl = MathF.Sqrt(nx * nx + ny * ny + nz * nz);
        if (nl < 1e-6f)
        {
            nx = 0f;
            ny = 1f;
            nz = 0f;
        }
        else
        {
            nx /= nl;
            ny /= nl;
            nz /= nl;
        }
        float bx2 = nx * 0.12f, by2 = ny * 0.12f + 1f, bz2 = nz * 0.12f;
        float bl = MathF.Sqrt(bx2 * bx2 + by2 * by2 + bz2 * bz2);
        nx = bx2 / bl;
        ny = by2 / bl;
        nz = bz2 / bl;
    }

    private static bool MeshHeightfieldChunkManaged(
        long planetId, int lod, long chunkX, long chunkZ,
        float voxelSizeM, uint seed,
        ReadOnlySpan<float> heights,
        ReadOnlySpan<byte> materialIds,
        ReadOnlySpan<uint> packedRgb8,
        bool extractColliderFaces,
        bool extractHeightmap,
        Span<AstraVoxelVertex> verts,
        Span<int> indices,
        Span<float> colliderXyz,
        Span<float> heightmap,
        out int vertCount,
        out int indexCount,
        out int colliderFloatCount)
    {
        vertCount = 0;
        indexCount = 0;
        colliderFloatCount = 0;

        // Every size follows the length of the square sample arrays: a chunk of N cells per side
        // arrives as N + 2 padded samples, one per cell centre including the border cells. The
        // mesh has one cell per chunk corner, so it meshes N + 1 cells per side and its heightmap
        // has N + 1 samples per side (the same rule as the native mesher).
        int side = HeightfieldPaddedSide(heights.Length);
        if (side == 0 || materialIds.Length != heights.Length || packedRgb8.Length != heights.Length ||
            verts.IsEmpty || indices.IsEmpty || voxelSizeM <= 0f)
        {
            return false;
        }
        int cellsXz = side - 1; // cells meshed per side, one per chunk corner (N + 1)
        int heightmapSide = side - 1; // heightmap samples per side, one per chunk corner (N + 1)
        int chunkCells = side - 2; // cells per side of the chunk itself (N)

        // An output that was asked for must have room for at least its smallest useful result
        // (the same rule as the native mesher); larger outputs stop at the end of their buffer.
        if (extractHeightmap && heightmap.Length < heightmapSide * heightmapSide) return false;
        if (extractColliderFaces && colliderXyz.Length < 9) return false;

        float step = voxelSizeM;
        int clampedLod = Math.Clamp(lod, 0, 6);
        double originX = (double)chunkX * (double)chunkCells * (double)step;
        double originZ = (double)chunkZ * (double)chunkCells * (double)step;
        double boundsMinX = originX - (double)step;
        double boundsMaxX = originX + (double)cellsXz * (double)step;
        double boundsMinZ = originZ - (double)step;
        double boundsMaxZ = originZ + (double)cellsXz * (double)step;

        AstraVoxelEditOp[] snapshotEdits;
        AstraVoxelCapsuleEditOp[] snapshotCapsules;
        lock (LockObj)
        {
            if (ManagedPlanets.TryGetValue(planetId, out var st))
            {
                snapshotEdits = st.Edits.ToArray();
                snapshotCapsules = st.CapsuleEdits.ToArray();
            }
            else
            {
                snapshotEdits = Array.Empty<AstraVoxelEditOp>();
                snapshotCapsules = Array.Empty<AstraVoxelCapsuleEditOp>();
            }
        }

        var edits = new List<AstraVoxelEditOp>();
        foreach (var op in snapshotEdits)
        {
            double pad = (double)op.RadiusM + (double)op.SmoothnessM + 2.0;
            if ((double)op.CenterX + pad < boundsMinX || (double)op.CenterX - pad > boundsMaxX) continue;
            if ((double)op.CenterZ + pad < boundsMinZ || (double)op.CenterZ - pad > boundsMaxZ) continue;
            edits.Add(op);
        }

        var capsules = new List<AstraVoxelCapsuleEditOp>();
        foreach (var cap in snapshotCapsules)
        {
            double pad = (double)cap.RadiusM + (double)cap.SmoothnessM + 2.0;
            double capMinX = Math.Min(cap.X1, cap.X2) - pad;
            double capMaxX = Math.Max(cap.X1, cap.X2) + pad;
            double capMinZ = Math.Min(cap.Z1, cap.Z2) - pad;
            double capMaxZ = Math.Max(cap.Z1, cap.Z2) + pad;
            if (capMaxX < boundsMinX || capMinX > boundsMaxX) continue;
            if (capMaxZ < boundsMinZ || capMinZ > boundsMaxZ) continue;
            capsules.Add(cap);
        }

        float minH = heights[0];
        float maxH = heights[0];
        for (int i = 1; i < side * side; i++)
        {
            minH = MathF.Min(minH, heights[i]);
            maxH = MathF.Max(maxH, heights[i]);
        }
        foreach (var op in edits)
        {
            float pad = op.RadiusM + op.SmoothnessM + 2f;
            minH = MathF.Min(minH, (float)op.CenterY - pad);
            maxH = MathF.Max(maxH, (float)op.CenterY + pad);
        }
        foreach (var cap in capsules)
        {
            float pad = cap.RadiusM + cap.SmoothnessM + 2f;
            minH = MathF.Min(minH, (float)Math.Min(cap.Y1, cap.Y2) - pad);
            maxH = MathF.Max(maxH, (float)Math.Max(cap.Y1, cap.Y2) + pad);
        }

        float vStep = MathF.Max(1f, step * 0.75f);
        float padMeters = MathF.Max(5f, vStep * 3f);
        float yBase = MathF.Floor((minH - padMeters) / vStep) * vStep;
        float yTop = MathF.Ceiling((maxH + padMeters) / vStep) * vStep;
        int yCorners = (int)Math.Clamp((long)Math.Ceiling((yTop - yBase) / vStep) + 1, 4L, 96L);
        if (yCorners == 96)
        {
            vStep = MathF.Max(vStep, (yTop - yBase) / 95f);
        }

        var sdfGrid = new float[yCorners * side * side];
        var matGrid = new int[yCorners * side * side];
        var editGrid = new byte[yCorners * side * side];
        int Gidx(int gx, int gy, int gz) => (gy * side + gz) * side + gx;

        for (int gy = 0; gy < yCorners; gy++)
        {
            double wy = (double)yBase + (double)gy * (double)vStep;
            for (int gz = 0; gz < side; gz++)
            {
                double wz = originZ + ((double)gz - 0.5) * (double)step;
                for (int gx = 0; gx < side; gx++)
                {
                    double wx = originX + ((double)gx - 0.5) * (double)step;
                    float baseSdf = (float)(wy - (double)heights[gz * side + gx]);

                    if (clampedLod <= 2 && MathF.Abs(baseSdf) < 7f)
                    {
                        float dhx = HfHeightNode(heights, side, gx + 1, gz) - HfHeightNode(heights, side, gx - 1, gz);
                        float dhz = HfHeightNode(heights, side, gx, gz + 1) - HfHeightNode(heights, side, gx, gz - 1);
                        float slopeMag = MathF.Sqrt(dhx * dhx + dhz * dhz) / (2f * step);
                        float overhangMask = Math.Clamp((slopeMag - 0.35f) * 1.4f, 0f, 1f) *
                            MathF.Max(0f, 1f - MathF.Abs(baseSdf) / 7f);
                        if (overhangMask > 0.001f)
                        {
                            float noise01 = 0.5f * (ValueNoise3D(wx * 0.045, wy * 0.055, wz * 0.045, seed) + 1f);
                            baseSdf += (noise01 - 0.5f) * 3.6f * overhangMask;
                        }
                    }

                    float naturalSdf = baseSdf;
                    int editedMat = 0;
                    for (int e = 0; e < edits.Count; e++)
                        baseSdf = ApplyEditOpManaged(edits[e], baseSdf, naturalSdf, wx, wy, wz, ref editedMat);
                    for (int c = 0; c < capsules.Count; c++)
                        baseSdf = ApplyCapsuleOpManaged(capsules[c], baseSdf, wx, wy, wz, ref editedMat);

                    int gi = Gidx(gx, gy, gz);
                    sdfGrid[gi] = baseSdf;
                    matGrid[gi] = editedMat > 0 ? editedMat : materialIds[gz * side + gx];
                    editGrid[gi] = (editedMat > 0 || MathF.Abs(baseSdf - naturalSdf) > 0.01f) ? (byte)1 : (byte)0;
                }
            }
        }

        int cellsY = yCorners - 1;
        var cellVert = new int[cellsXz * cellsXz * cellsY];
        Array.Fill(cellVert, -1);
        int Cidx(int ccx, int ccy, int ccz) => (ccy * cellsXz + ccz) * cellsXz + ccx;

        int vCount = 0;
        bool vertsFull = false;
        for (int cy = 0; cy < cellsY && !vertsFull; cy++)
        {
            for (int cz = 0; cz < cellsXz && !vertsFull; cz++)
            {
                for (int ccx = 0; ccx < cellsXz; ccx++)
                {
                    float accumX = 0f, accumY = 0f, accumZ = 0f;
                    int crossCount = 0;
                    for (int e = 0; e < 12; e++)
                    {
                        int x0 = ccx + HfEdges[e, 0, 0], y0 = cy + HfEdges[e, 0, 1], z0 = cz + HfEdges[e, 0, 2];
                        int x1 = ccx + HfEdges[e, 1, 0], y1 = cy + HfEdges[e, 1, 1], z1 = cz + HfEdges[e, 1, 2];
                        float s0 = sdfGrid[Gidx(x0, y0, z0)];
                        float s1 = sdfGrid[Gidx(x1, y1, z1)];
                        if ((s0 < 0f) == (s1 < 0f)) continue;
                        float t = Math.Clamp(s0 / (s0 - s1), 0.02f, 0.98f);
                        accumX += x0 + (x1 - x0) * t;
                        accumY += y0 + (y1 - y0) * t;
                        accumZ += z0 + (z1 - z0) * t;
                        crossCount++;
                    }
                    if (crossCount == 0) continue;
                    if (vCount >= verts.Length)
                    {
                        vertsFull = true;
                        break;
                    }

                    float fnx = accumX / crossCount;
                    float fny = accumY / crossCount;
                    float fnz = accumZ / crossCount;
                    float px = (fnx - 0.5f) * step;
                    float py = yBase + fny * vStep;
                    float pz = (fnz - 0.5f) * step;

                    int xm = Math.Max(0, ccx - 1), xp = Math.Min(side - 1, ccx + 1);
                    int ym = Math.Max(0, cy - 1), yp = Math.Min(yCorners - 1, cy + 1);
                    int zm = Math.Max(0, cz - 1), zp = Math.Min(side - 1, cz + 1);
                    float gx = sdfGrid[Gidx(xp, cy, cz)] - sdfGrid[Gidx(xm, cy, cz)];
                    float gy = sdfGrid[Gidx(ccx, yp, cz)] - sdfGrid[Gidx(ccx, ym, cz)];
                    float gz = sdfGrid[Gidx(ccx, cy, zp)] - sdfGrid[Gidx(ccx, cy, zm)];
                    float glen = MathF.Sqrt(gx * gx + gy * gy + gz * gz);
                    if (glen < 1e-6f)
                    {
                        gx = 0f;
                        gy = 1f;
                        gz = 0f;
                    }
                    else
                    {
                        gx /= glen;
                        gy /= glen;
                        gz /= glen;
                    }

                    float fx = Math.Clamp(fnx - ccx, 0f, 1f);
                    float fz = Math.Clamp(fnz - cz, 0f, 1f);
                    uint c00 = HfColorAt(packedRgb8, side, ccx, cz);
                    uint c10 = HfColorAt(packedRgb8, side, ccx + 1, cz);
                    uint c01 = HfColorAt(packedRgb8, side, ccx, cz + 1);
                    uint c11 = HfColorAt(packedRgb8, side, ccx + 1, cz + 1);
                    float r00 = (float)((c00 >> 16) & 0xFFu) / 255f;
                    float g00 = (float)((c00 >> 8) & 0xFFu) / 255f;
                    float b00 = (float)(c00 & 0xFFu) / 255f;
                    float r10 = (float)((c10 >> 16) & 0xFFu) / 255f;
                    float g10 = (float)((c10 >> 8) & 0xFFu) / 255f;
                    float b10 = (float)(c10 & 0xFFu) / 255f;
                    float r01 = (float)((c01 >> 16) & 0xFFu) / 255f;
                    float g01 = (float)((c01 >> 8) & 0xFFu) / 255f;
                    float b01 = (float)(c01 & 0xFFu) / 255f;
                    float r11 = (float)((c11 >> 16) & 0xFFu) / 255f;
                    float g11 = (float)((c11 >> 8) & 0xFFu) / 255f;
                    float b11 = (float)(c11 & 0xFFu) / 255f;
                    float r0 = r00 + (r10 - r00) * fx;
                    float g0 = g00 + (g10 - g00) * fx;
                    float b0 = b00 + (b10 - b00) * fx;
                    float r1 = r01 + (r11 - r01) * fx;
                    float g1 = g01 + (g11 - g01) * fx;
                    float b1 = b01 + (b11 - b01) * fx;
                    float cr = r0 + (r1 - r0) * fz;
                    float cg = g0 + (g1 - g0) * fz;
                    float cb = b0 + (b1 - b0) * fz;

                    float h00 = HfHeightNode(heights, side, ccx, cz);
                    float h10 = HfHeightNode(heights, side, ccx + 1, cz);
                    float h01 = HfHeightNode(heights, side, ccx, cz + 1);
                    float h11 = HfHeightNode(heights, side, ccx + 1, cz + 1);
                    float exactH = h00 * (1f - fx) * (1f - fz) + h10 * fx * (1f - fz) +
                        h01 * (1f - fx) * fz + h11 * fx * fz;
                    bool cellHasEdit = false;
                    for (int dz = 0; dz <= 1 && !cellHasEdit; dz++)
                    {
                        for (int dy = 0; dy <= 1 && !cellHasEdit; dy++)
                        {
                            for (int dx = 0; dx <= 1; dx++)
                            {
                                if (editGrid[Gidx(ccx + dx, cy + dy, cz + dz)] != 0)
                                {
                                    cellHasEdit = true;
                                    break;
                                }
                            }
                        }
                    }
                    if (!cellHasEdit && (clampedLod >= 1 || MathF.Abs(py - exactH) <= 1.25f))
                    {
                        py = exactH;
                    }

                    int matId = matGrid[Gidx(ccx, cy, cz)];
                    if (matId <= 0)
                    {
                        for (int dz = 0; dz <= 1 && matId <= 0; dz++)
                        {
                            for (int dy = 0; dy <= 1 && matId <= 0; dy++)
                            {
                                for (int dx = 0; dx <= 1; dx++)
                                {
                                    int m = matGrid[Gidx(ccx + dx, cy + dy, cz + dz)];
                                    if (m > 0)
                                    {
                                        matId = m;
                                        break;
                                    }
                                }
                            }
                        }
                    }

                    verts[vCount] = new AstraVoxelVertex
                    {
                        Px = px,
                        Py = py,
                        Pz = pz,
                        Nx = gx,
                        Ny = gy,
                        Nz = gz,
                        R = cr,
                        G = cg,
                        B = cb,
                        A = 1f,
                        U = clampedLod,
                        V = matId,
                    };
                    cellVert[Cidx(ccx, cy, cz)] = vCount++;
                }
            }
        }

        bool collectCollider = extractColliderFaces && colliderXyz.Length >= 9;
        var emitter = new HeightfieldEmitter
        {
            Verts = verts,
            Indices = indices,
            ColliderXyz = colliderXyz,
            CollectCollider = collectCollider,
        };

        for (int gy = 1; gy < yCorners - 1; gy++)
        {
            for (int gz = 1; gz < side - 1; gz++)
            {
                for (int gx = 0; gx < side - 1; gx++)
                {
                    float s0 = sdfGrid[Gidx(gx, gy, gz)];
                    float s1 = sdfGrid[Gidx(gx + 1, gy, gz)];
                    if ((s0 < 0f) == (s1 < 0f)) continue;
                    emitter.EmitSurfaceQuad(
                        cellVert[Cidx(gx, gy - 1, gz - 1)],
                        cellVert[Cidx(gx, gy, gz - 1)],
                        cellVert[Cidx(gx, gy, gz)],
                        cellVert[Cidx(gx, gy - 1, gz)]);
                }
            }
        }

        for (int gy = 0; gy < yCorners - 1; gy++)
        {
            for (int gz = 1; gz < side - 1; gz++)
            {
                for (int gx = 1; gx < side - 1; gx++)
                {
                    float s0 = sdfGrid[Gidx(gx, gy, gz)];
                    float s1 = sdfGrid[Gidx(gx, gy + 1, gz)];
                    if ((s0 < 0f) == (s1 < 0f)) continue;
                    emitter.EmitSurfaceQuad(
                        cellVert[Cidx(gx - 1, gy, gz - 1)],
                        cellVert[Cidx(gx, gy, gz - 1)],
                        cellVert[Cidx(gx, gy, gz)],
                        cellVert[Cidx(gx - 1, gy, gz)]);
                }
            }
        }

        for (int gy = 1; gy < yCorners - 1; gy++)
        {
            for (int gz = 0; gz < side - 1; gz++)
            {
                for (int gx = 1; gx < side - 1; gx++)
                {
                    float s0 = sdfGrid[Gidx(gx, gy, gz)];
                    float s1 = sdfGrid[Gidx(gx, gy, gz + 1)];
                    if ((s0 < 0f) == (s1 < 0f)) continue;
                    emitter.EmitSurfaceQuad(
                        cellVert[Cidx(gx - 1, gy - 1, gz)],
                        cellVert[Cidx(gx, gy - 1, gz)],
                        cellVert[Cidx(gx, gy, gz)],
                        cellVert[Cidx(gx - 1, gy, gz)]);
                }
            }
        }

        if (clampedLod > 0)
        {
            float skirtDrop = MathF.Min(4.5f, step * 0.9f);

            for (int edge = 0; edge < 4; edge++)
            {
                // One entry per cell along the edge of the chunk.
                var topIds = new int[cellsXz];
                var botIds = new int[cellsXz];
                var edgeMats = new int[cellsXz];
                for (int i = 0; i < cellsXz; i++)
                {
                    topIds[i] = -1;
                    botIds[i] = -1;
                    int ccx = 0, ccz = 0;
                    if (edge == 0)
                    {
                        ccx = 0;
                        ccz = i;
                    }
                    else if (edge == 1)
                    {
                        ccx = cellsXz - 1;
                        ccz = i;
                    }
                    else if (edge == 2)
                    {
                        ccx = i;
                        ccz = 0;
                    }
                    else
                    {
                        ccx = i;
                        ccz = cellsXz - 1;
                    }
                    float cornerH = 0.25f * (HfHeightNode(heights, side, ccx, ccz) + HfHeightNode(heights, side, ccx + 1, ccz) +
                        HfHeightNode(heights, side, ccx, ccz + 1) + HfHeightNode(heights, side, ccx + 1, ccz + 1));
                    float px = (float)ccx * step;
                    float pz = (float)ccz * step;
                    HfSkirtNormal(heights, side, step, ccx, ccz, out float nrmX, out float nrmY, out float nrmZ);
                    int matId = materialIds[ccz * side + ccx];
                    edgeMats[i] = matId;
                    uint rgb = HfColorAt(packedRgb8, side, ccx, ccz);
                    float cr = (float)((rgb >> 16) & 0xFFu) / 255f;
                    float cg = (float)((rgb >> 8) & 0xFFu) / 255f;
                    float cb = (float)(rgb & 0xFFu) / 255f;

                    if (vCount + 2 > verts.Length) continue;
                    verts[vCount] = new AstraVoxelVertex
                    {
                        Px = px,
                        Py = cornerH,
                        Pz = pz,
                        Nx = nrmX,
                        Ny = nrmY,
                        Nz = nrmZ,
                        R = cr,
                        G = cg,
                        B = cb,
                        A = 1f,
                        U = clampedLod,
                        V = matId,
                    };
                    topIds[i] = vCount++;

                    verts[vCount] = new AstraVoxelVertex
                    {
                        Px = px,
                        Py = cornerH - skirtDrop,
                        Pz = pz,
                        Nx = nrmX,
                        Ny = nrmY,
                        Nz = nrmZ,
                        R = cr,
                        G = cg,
                        B = cb,
                        A = 1f,
                        U = clampedLod,
                        V = matId,
                    };
                    botIds[i] = vCount++;
                }

                float outX = 0f, outZ = 0f;
                if (edge == 0) outX = -1f;
                else if (edge == 1) outX = 1f;
                else if (edge == 2) outZ = -1f;
                else outZ = 1f;

                for (int i = 0; i + 1 < cellsXz; i++)
                {
                    if (topIds[i] < 0 || topIds[i + 1] < 0 || botIds[i] < 0 || botIds[i + 1] < 0) continue;
                    if (edgeMats[i] == 0 && edgeMats[i + 1] == 0) continue;
                    emitter.EmitQuad(topIds[i], topIds[i + 1], botIds[i + 1], botIds[i], outX, 0f, outZ, false);
                }
            }
        }

        if (extractHeightmap && heightmap.Length >= heightmapSide * heightmapSide)
        {
            for (int gz = 0; gz < heightmapSide; gz++)
            {
                for (int gx = 0; gx < heightmapSide; gx++)
                {
                    float hgt = 0.25f * (heights[gz * side + gx] +
                        heights[gz * side + gx + 1] +
                        heights[(gz + 1) * side + gx] +
                        heights[(gz + 1) * side + gx + 1]);
                    double wx = originX + (double)gx * (double)step;
                    double wz = originZ + (double)gz * (double)step;
                    float naturalHgt = hgt;
                    foreach (var op in edits)
                    {
                        if (op.Kind == (int)AstraVoxelEditKind.RestoreSphere)
                        {
                            double rdx = wx - op.CenterX;
                            double rdz = wz - op.CenterZ;
                            double rHoriz2 = rdx * rdx + rdz * rdz;
                            double rr2 = (double)op.RadiusM * (double)op.RadiusM;
                            if (rHoriz2 >= rr2) continue;
                            hgt = hgt + (naturalHgt - hgt) * Smoothstep01(op.RadiusM,
                                MathF.Max(0f, op.RadiusM - MathF.Max(0.25f, op.SmoothnessM)),
                                (float)Math.Sqrt(rHoriz2));
                            continue;
                        }
                        if (op.Kind != (int)AstraVoxelEditKind.CarveSphere) continue;
                        double dx = wx - op.CenterX;
                        double dz = wz - op.CenterZ;
                        double horiz2 = dx * dx + dz * dz;
                        double r2 = (double)op.RadiusM * (double)op.RadiusM;
                        if (horiz2 >= r2) continue;
                        double bottom = op.CenterY - Math.Sqrt(r2 - horiz2);
                        if ((float)bottom < hgt && (float)(op.CenterY + op.RadiusM) > hgt)
                        {
                            hgt = (float)bottom;
                        }
                    }
                    foreach (var cap in capsules)
                    {
                        double abx = cap.X2 - cap.X1;
                        double abz = cap.Z2 - cap.Z1;
                        double ab2 = abx * abx + abz * abz;
                        double t = ab2 > 1e-12 ? ((wx - cap.X1) * abx + (wz - cap.Z1) * abz) / ab2 : 0.0;
                        t = Math.Clamp(t, 0.0, 1.0);
                        double qx = cap.X1 + abx * t;
                        double qz = cap.Z1 + abz * t;
                        double dx = wx - qx;
                        double dz = wz - qz;
                        double horiz2 = dx * dx + dz * dz;
                        double r2 = (double)cap.RadiusM * (double)cap.RadiusM;
                        if (horiz2 >= r2) continue;
                        double qy = cap.Y1 + (cap.Y2 - cap.Y1) * t;
                        double bottom = qy - Math.Sqrt(r2 - horiz2);
                        if ((float)bottom < hgt && (float)(qy + (double)cap.RadiusM) > hgt)
                        {
                            hgt = (float)bottom;
                        }
                    }
                    heightmap[gz * heightmapSide + gx] = hgt;
                }
            }
        }

        vertCount = vCount;
        indexCount = emitter.IndexCount;
        colliderFloatCount = emitter.ColliderFloatCount;
        return true;
    }
}
