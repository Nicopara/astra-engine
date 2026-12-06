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
        if (desc.RadiusM < 50.0) desc.RadiusM = 6_371_000.0;
        _desc = desc;
        _planetId = AstraVoxelSystem.CreatePlanet(ref _desc);
    }

    public AstraVoxelPlanet(AstraVoxelPlanetExDesc exDesc)
    {
        if (exDesc.Base.ChunkSpan < 4) exDesc.Base.ChunkSpan = 16;
        if (exDesc.Base.BaseVoxelSizeM <= 0.05f) exDesc.Base.BaseVoxelSizeM = 1.0f;
        if (exDesc.Base.RadiusM < 50.0) exDesc.Base.RadiusM = 6_371_000.0;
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
        public readonly List<AstraVoxelEditOp> Edits = new();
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
            if (!ManagedPlanets.TryGetValue(planetId, out var st) || st.Edits.Count == 0) return 0;
            Directory.CreateDirectory(directory);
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
            return st.Edits.Count;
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
            string path = Path.Combine(directory, $"planet_{st.Desc.Seed}.avox");
            if (!File.Exists(path)) return 0;
            using var fs = new FileStream(path, FileMode.Open, FileAccess.Read);
            using var br = new BinaryReader(fs);
            if (br.ReadByte() != 'A' || br.ReadByte() != 'V' || br.ReadByte() != 'O' || br.ReadByte() != 'X') return 0;
            if (br.ReadUInt32() != 1) return 0;
            uint count = br.ReadUInt32();
            st.Edits.Clear();
            int sz = sizeof(AstraVoxelEditOp);
            for (uint i = 0; i < count; i++)
            {
                byte[] buf = br.ReadBytes(sz);
                if (buf.Length < sz) break;
                st.Edits.Add(MemoryMarshal.Read<AstraVoxelEditOp>(buf));
            }
            return st.Edits.Count;
        }
    }

    public static int GetEditCount(long planetId)
    {
        if (AstraVoxelAbi.IsAvailable) return AstraVoxelAbi.GetEditCountFn(planetId);
        lock (LockObj)
        {
            return ManagedPlanets.TryGetValue(planetId, out var st) ? st.Edits.Count : 0;
        }
    }

    private static ref AstraVoxelEditOp UnsafeRef(in AstraVoxelEditOp op)
        => ref System.Runtime.CompilerServices.Unsafe.AsRef(in op);

    private static float EvalManagedSdf(ManagedPlanet st, double wx, double wy, double wz, out int materialId)
    {
        double dx = wx - st.Desc.CenterX, dy = wy - st.Desc.CenterY, dz = wz - st.Desc.CenterZ;
        double r = Math.Sqrt(dx * dx + dy * dy + dz * dz);
        float sdf = (float)(r - st.Desc.RadiusM);
        materialId = sdf < -8f ? 2 : 1;
        for (int i = 0; i < st.Edits.Count; i++)
        {
            var op = st.Edits[i];
            float ex = (float)(wx - op.CenterX), ey = (float)(wy - op.CenterY), ez = (float)(wz - op.CenterZ);
            float dSphere = MathF.Sqrt(ex * ex + ey * ey + ez * ez) - op.RadiusM;
            if (op.Kind == (int)AstraVoxelEditKind.CarveSphere)
            {
                sdf = MathF.Max(sdf, -dSphere);
            }
            else
            {
                sdf = MathF.Min(sdf, dSphere);
            }
        }
        return sdf;
    }
}
