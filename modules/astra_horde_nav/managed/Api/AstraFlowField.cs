using System;
using System.Buffers;
using System.Collections.Generic;
using System.Diagnostics;
using System.Numerics;
using System.Runtime.InteropServices;

namespace Astra.HordeNav;

public readonly record struct AstraFlowChannelInfo(
    int ChannelIndex,
    string Name,
    Vector3 PrimaryGoalWorld,
    bool HasGoal,
    bool Dirty,
    int ReachableCellCount,
    double LastBuildMs);

/// <summary>
/// Multi-channel 2D Dijkstra flow-field grid backed by the C++ <c>astra_horde_nav</c> ABI when running
/// inside Ad Astra Engine, with transparent managed fallback for standalone unit testing.
/// </summary>
public sealed unsafe class AstraFlowField : IDisposable
{
    public const byte CostNormal = 1;
    public const byte CostImpassable = 255;
    public const int IntegrationMax = int.MaxValue / 4;

    private static readonly int[] NeighDx = { 1, -1, 0, 0, 1, 1, -1, -1 };
    private static readonly int[] NeighDz = { 0, 0, 1, -1, 1, -1, 1, -1 };
    private static readonly int[] NeighStepScale = { 10, 10, 10, 10, 14, 14, 14, 14 };

    private void* _native;
    private bool _disposed;

    // Managed fallback state (only allocated if native ABI is unavailable)
    private readonly byte[] _costField;
    private readonly byte[] _recenterCosts;
    private readonly ManagedChannel[] _channels;
    private readonly PriorityQueue<int, int> _open;
    private readonly Stopwatch _sw;
    private readonly string[] _channelNames;

    private sealed class ManagedChannel
    {
        public int[] IntegrationField;
        public Vector2[] FlowVectors;
        public Vector3 PrimaryGoalWorld;
        public bool HasGoal;
        public bool Dirty;
        public int ReachableCellCount;
        public double LastBuildMs;
    }

    public bool IsNativeBacked => _native != null;
    public int Width { get; private set; }
    public int Height { get; private set; }
    public int Depth => Height;
    public float CellSize { get; private set; }
    public Vector2 OriginWorldXZ { get; private set; }
    public int ChannelCount { get; private set; }
    public int ImpassableCellCount { get; private set; }

    internal void* NativeHandle => _native;

    public AstraFlowField(int width = 128, int height = 128, float cellSizeMeters = 2f, int channelCount = 1, Vector2 centerWorldXZ = default)
    {
        Width = Math.Clamp(width, 8, 512);
        Height = Math.Clamp(height, 8, 512);
        CellSize = MathF.Max(0.5f, cellSizeMeters);
        ChannelCount = Math.Clamp(channelCount, 1, 8);
        OriginWorldXZ = ComputeOrigin(centerWorldXZ);

        _channelNames = new string[ChannelCount];
        for (int i = 0; i < ChannelCount; i++)
            _channelNames[i] = i == 0 ? "PrimaryAssault" : "Channel_" + i;

        if (AstraHordeNavNativeAbi.IsAvailable)
        {
            _native = AstraHordeNavNativeAbi.FlowCreateFn(
                Width, Height, CellSize, ChannelCount, centerWorldXZ.X, centerWorldXZ.Y);
            RefreshNativeHeader();
            return;
        }

        int total = Width * Height;
        _costField = new byte[total];
        Array.Fill(_costField, CostNormal);
        _recenterCosts = new byte[total];
        _open = new PriorityQueue<int, int>();
        _sw = new Stopwatch();
        _channels = new ManagedChannel[ChannelCount];
        for (int i = 0; i < ChannelCount; i++)
        {
            var ch = new ManagedChannel
            {
                IntegrationField = new int[total],
                FlowVectors = new Vector2[total],
            };
            Array.Fill(ch.IntegrationField, IntegrationMax);
            _channels[i] = ch;
        }
    }

    ~AstraFlowField() => ReleaseNative();

    public void Dispose()
    {
        _disposed = true;
        ReleaseNative();
        GC.SuppressFinalize(this);
    }

    private void ReleaseNative()
    {
        if (_native != null)
        {
            AstraHordeNavNativeAbi.FlowDestroyFn(_native);
            _native = null;
        }
    }

    private void RefreshNativeHeader()
    {
        if (_native == null) return;
        AstraHordeFlowInfoNative info;
        if (AstraHordeNavNativeAbi.FlowGetInfoFn(_native, &info) != 0)
        {
            Width = info.Width;
            Height = info.Height;
            CellSize = info.CellSize;
            OriginWorldXZ = new Vector2(info.OriginX, info.OriginZ);
            ChannelCount = info.ChannelCount;
            ImpassableCellCount = info.ImpassableCount;
        }
    }

    /// <summary>
    /// Synchronously copies the full cost field (Width * Height bytes) into <paramref name="destination"/>.
    /// The entire copy completes before this method returns, so the snapshot stays valid across
    /// <see cref="Recenter"/> and obstacle edits.
    /// </summary>
    /// <returns>
    /// The number of elements copied, or 0 when the field is disposed, <paramref name="destination"/>
    /// is null, or the destination is smaller than the field (the destination is left untouched).
    /// </returns>
    public int CopyCostField(byte[] destination)
    {
        if (_disposed || destination == null) return 0;
        if (_native != null)
        {
            int count = 0;
            byte* ptr = AstraHordeNavNativeAbi.FlowCostPtrFn(_native, &count);
            if (ptr == null || count <= 0 || destination.Length < count) return 0;
            fixed (byte* pDest = destination)
                new ReadOnlySpan<byte>(ptr, count).CopyTo(new Span<byte>(pDest, count));
            return count;
        }
        if (destination.Length < _costField.Length) return 0;
        Array.Copy(_costField, 0, destination, 0, _costField.Length);
        return _costField.Length;
    }

    /// <summary>
    /// Synchronously copies the full flow-vector field of <paramref name="channelIdx"/>
    /// (one Vector2 per cell) into <paramref name="destination"/>.
    /// The entire copy completes before this method returns, so the snapshot stays valid across
    /// <see cref="Recenter"/> and channel rebuilds.
    /// </summary>
    /// <returns>
    /// The number of elements copied, or 0 when the field is disposed, the channel index is out of
    /// range, <paramref name="destination"/> is null, or the destination is smaller than the field
    /// (the destination is left untouched).
    /// </returns>
    public int CopyChannelFlowVectors(int channelIdx, Vector2[] destination)
    {
        if (_disposed || destination == null) return 0;
        if (channelIdx < 0 || channelIdx >= ChannelCount) return 0;
        if (_native != null)
        {
            int count = 0;
            float* ptr = AstraHordeNavNativeAbi.FlowVecPtrFn(_native, channelIdx, &count);
            if (ptr == null || count <= 0 || destination.Length < count) return 0;
            fixed (Vector2* pDest = destination)
                new ReadOnlySpan<Vector2>((void*)ptr, count).CopyTo(new Span<Vector2>(pDest, count));
            return count;
        }
        var src = _channels[channelIdx].FlowVectors;
        if (destination.Length < src.Length) return 0;
        Array.Copy(src, 0, destination, 0, src.Length);
        return src.Length;
    }

    /// <summary>
    /// Synchronously copies the full integration field of <paramref name="channelIdx"/>
    /// (one int per cell) into <paramref name="destination"/>.
    /// The entire copy completes before this method returns, so the snapshot stays valid across
    /// <see cref="Recenter"/> and channel rebuilds.
    /// </summary>
    /// <returns>
    /// The number of elements copied, or 0 when the field is disposed, the channel index is out of
    /// range, <paramref name="destination"/> is null, or the destination is smaller than the field
    /// (the destination is left untouched).
    /// </returns>
    public int CopyChannelIntegration(int channelIdx, int[] destination)
    {
        if (_disposed || destination == null) return 0;
        if (channelIdx < 0 || channelIdx >= ChannelCount) return 0;
        if (_native != null)
        {
            int count = 0;
            int* ptr = AstraHordeNavNativeAbi.FlowIntegPtrFn(_native, channelIdx, &count);
            if (ptr == null || count <= 0 || destination.Length < count) return 0;
            fixed (int* pDest = destination)
                new ReadOnlySpan<int>(ptr, count).CopyTo(new Span<int>(pDest, count));
            return count;
        }
        var src = _channels[channelIdx].IntegrationField;
        if (destination.Length < src.Length) return 0;
        Array.Copy(src, 0, destination, 0, src.Length);
        return src.Length;
    }

    public bool TryGetChannelInfo(int channelIdx, out AstraFlowChannelInfo info)
    {
        if (channelIdx < 0 || channelIdx >= ChannelCount)
        {
            info = default;
            return false;
        }
        if (_native != null)
        {
            AstraHordeChannelInfoNative nat;
            if (AstraHordeNavNativeAbi.FlowGetChannelInfoFn(_native, channelIdx, &nat) == 0)
            {
                info = default;
                return false;
            }
            info = new AstraFlowChannelInfo(
                nat.ChannelIndex,
                _channelNames[channelIdx],
                new Vector3(nat.GoalX, nat.GoalY, nat.GoalZ),
                nat.HasGoal != 0,
                nat.Dirty != 0,
                nat.ReachableCellCount,
                nat.LastBuildMs);
            return true;
        }

        var ch = _channels[channelIdx];
        info = new AstraFlowChannelInfo(
            channelIdx,
            _channelNames[channelIdx],
            ch.PrimaryGoalWorld,
            ch.HasGoal,
            ch.Dirty,
            ch.ReachableCellCount,
            ch.LastBuildMs);
        return true;
    }

    public bool WorldToCell(float worldX, float worldZ, out int cx, out int cz)
    {
        if (!float.IsFinite(worldX) || !float.IsFinite(worldZ))
        {
            cx = cz = -1;
            return false;
        }
        cx = (int)MathF.Floor((worldX - OriginWorldXZ.X) / CellSize);
        cz = (int)MathF.Floor((worldZ - OriginWorldXZ.Y) / CellSize);
        return cx >= 0 && cx < Width && cz >= 0 && cz < Height;
    }

    public Vector3 CellToWorldCenter(int cx, int cz, float y = 0f) => new(
        OriginWorldXZ.X + (cx + 0.5f) * CellSize,
        y,
        OriginWorldXZ.Y + (cz + 0.5f) * CellSize);

    private Vector2 ComputeOrigin(Vector2 center) => new(
        (MathF.Floor(center.X / CellSize) - Width / 2) * CellSize,
        (MathF.Floor(center.Y / CellSize) - Height / 2) * CellSize);

    public void Recenter(Vector2 center, bool clearObstacles = false)
    {
        if (_native != null)
        {
            AstraHordeNavNativeAbi.FlowRecenterFn(_native, center.X, center.Y, clearObstacles ? 1 : 0);
            RefreshNativeHeader();
            return;
        }

        if (!float.IsFinite(center.X) || !float.IsFinite(center.Y)) return;
        Vector2 origin = ComputeOrigin(center);
        Vector2 delta = (origin - OriginWorldXZ) / CellSize;
        if (clearObstacles || MathF.Abs(delta.X) >= Width || MathF.Abs(delta.Y) >= Height)
        {
            OriginWorldXZ = origin;
            ClearAllObstacles();
            return;
        }

        int dx = (int)MathF.Round(delta.X), dz = (int)MathF.Round(delta.Y);
        if (dx == 0 && dz == 0) return;

        Array.Fill(_recenterCosts, CostNormal);
        int startX = Math.Max(0, -dx);
        int length = Width - Math.Abs(dx);
        for (int z = Math.Max(0, -dz); z < Math.Min(Height, Height - dz); z++)
            Array.Copy(_costField, (z + dz) * Width + startX + dx, _recenterCosts, z * Width + startX, length);
        Array.Copy(_recenterCosts, _costField, _costField.Length);
        int imp = 0;
        for (int i = 0; i < _costField.Length; i++)
            if (_costField[i] == CostImpassable) imp++;
        ImpassableCellCount = imp;
        OriginWorldXZ = origin;
        MarkAllChannelsDirty();
    }

    public void ClearAllObstacles()
    {
        if (_native != null)
        {
            AstraHordeNavNativeAbi.FlowClearObstaclesFn(_native);
            ImpassableCellCount = 0;
            return;
        }
        Array.Fill(_costField, CostNormal);
        ImpassableCellCount = 0;
        MarkAllChannelsDirty();
    }

    public void SetCellCost(int cx, int cz, byte cost)
    {
        if (_native != null)
        {
            AstraHordeNavNativeAbi.FlowSetCellCostFn(_native, cx, cz, cost);
            RefreshNativeHeader();
            return;
        }
        if (cx < 0 || cx >= Width || cz < 0 || cz >= Height) return;
        int idx = cz * Width + cx;
        byte prev = _costField[idx];
        byte next = cost == 0 ? CostNormal : cost;
        if (prev == next) return;
        if (prev == CostImpassable) ImpassableCellCount--;
        if (next == CostImpassable) ImpassableCellCount++;
        _costField[idx] = next;
        MarkAllChannelsDirty();
    }

    public byte GetCellCost(int cx, int cz)
    {
        if (_native != null)
            return AstraHordeNavNativeAbi.FlowGetCellCostFn(_native, cx, cz);
        if (cx < 0 || cx >= Width || cz < 0 || cz >= Height) return CostImpassable;
        return _costField[cz * Width + cx];
    }

    public int StampCircleCost(float worldX, float worldZ, float radiusMeters, byte cost)
    {
        if (_native != null)
        {
            int mod = AstraHordeNavNativeAbi.FlowStampCircleFn(_native, worldX, worldZ, radiusMeters, cost);
            RefreshNativeHeader();
            return mod;
        }
        if (!float.IsFinite(radiusMeters) || radiusMeters <= 0f) return 0;
        float r = MathF.Max(CellSize * 0.5f, radiusMeters);
        float rSq = r * r;
        int minX = Math.Clamp((int)MathF.Floor((worldX - r - OriginWorldXZ.X) / CellSize), 0, Width - 1);
        int maxX = Math.Clamp((int)MathF.Floor((worldX + r - OriginWorldXZ.X) / CellSize), 0, Width - 1);
        int minZ = Math.Clamp((int)MathF.Floor((worldZ - r - OriginWorldXZ.Y) / CellSize), 0, Height - 1);
        int maxZ = Math.Clamp((int)MathF.Floor((worldZ + r - OriginWorldXZ.Y) / CellSize), 0, Height - 1);

        int modified = 0;
        for (int z = minZ; z <= maxZ; z++)
        {
            float czW = OriginWorldXZ.Y + (z + 0.5f) * CellSize;
            float dz = czW - worldZ;
            for (int x = minX; x <= maxX; x++)
            {
                float cxW = OriginWorldXZ.X + (x + 0.5f) * CellSize;
                float dx = cxW - worldX;
                if (dx * dx + dz * dz <= rSq)
                {
                    SetCellCost(x, z, cost);
                    modified++;
                }
            }
        }
        if (modified > 0) MarkAllChannelsDirty();
        return modified;
    }

    public int StampBoxCost(float centerX, float centerZ, float halfExtentX, float halfExtentZ, byte cost)
    {
        if (_native != null)
        {
            int mod = AstraHordeNavNativeAbi.FlowStampBoxFn(_native, centerX, centerZ, halfExtentX, halfExtentZ, cost);
            RefreshNativeHeader();
            return mod;
        }
        if (!float.IsFinite(centerX) || !float.IsFinite(centerZ)
            || !float.IsFinite(halfExtentX) || !float.IsFinite(halfExtentZ)
            || halfExtentX < 0f || halfExtentZ < 0f
            || centerX + halfExtentX < OriginWorldXZ.X || centerZ + halfExtentZ < OriginWorldXZ.Y
            || centerX - halfExtentX >= OriginWorldXZ.X + Width * CellSize
            || centerZ - halfExtentZ >= OriginWorldXZ.Y + Height * CellSize)
            return 0;

        int minX = Math.Clamp((int)MathF.Floor((centerX - halfExtentX - OriginWorldXZ.X) / CellSize), 0, Width - 1);
        int maxX = Math.Clamp((int)MathF.Floor((centerX + halfExtentX - OriginWorldXZ.X) / CellSize), 0, Width - 1);
        int minZ = Math.Clamp((int)MathF.Floor((centerZ - halfExtentZ - OriginWorldXZ.Y) / CellSize), 0, Height - 1);
        int maxZ = Math.Clamp((int)MathF.Floor((centerZ + halfExtentZ - OriginWorldXZ.Y) / CellSize), 0, Height - 1);

        int modified = 0;
        for (int z = minZ; z <= maxZ; z++)
        {
            for (int x = minX; x <= maxX; x++)
            {
                SetCellCost(x, z, cost);
                modified++;
            }
        }
        if (modified > 0) MarkAllChannelsDirty();
        return modified;
    }

    public int StampTerrainSlopeCosts(Func<float, float, float> sampleHeightAtXZ, float maxWalkableSlopeDeg = 42f, int steepExtraCost = 12)
    {
        if (sampleHeightAtXZ == null) return 0;

        if (_native != null)
        {
            int total = Width * Height;
            float[] hc = ArrayPool<float>.Shared.Rent(total);
            float[] hr = ArrayPool<float>.Shared.Rent(total);
            float[] hf = ArrayPool<float>.Shared.Rent(total);
            try
            {
                for (int z = 0; z < Height; z++)
                {
                    float wz = OriginWorldXZ.Y + (z + 0.5f) * CellSize;
                    int row = z * Width;
                    for (int x = 0; x < Width; x++)
                    {
                        float wx = OriginWorldXZ.X + (x + 0.5f) * CellSize;
                        int idx = row + x;
                        hc[idx] = sampleHeightAtXZ(wx, wz);
                        hr[idx] = sampleHeightAtXZ(wx + CellSize, wz);
                        hf[idx] = sampleHeightAtXZ(wx, wz + CellSize);
                    }
                }
                fixed (float* phc = hc)
                fixed (float* phr = hr)
                fixed (float* phf = hf)
                {
                    int painted = AstraHordeNavNativeAbi.FlowStampHeightsFn(
                        _native, phc, phr, phf, total, maxWalkableSlopeDeg, steepExtraCost);
                    RefreshNativeHeader();
                    return painted;
                }
            }
            finally
            {
                ArrayPool<float>.Shared.Return(hc);
                ArrayPool<float>.Shared.Return(hr);
                ArrayPool<float>.Shared.Return(hf);
            }
        }

        float maxTan = MathF.Tan(Math.Clamp(maxWalkableSlopeDeg, 10f, 80f) * (MathF.PI / 180f));
        float warnTan = maxTan * 0.65f;
        float invStep = 1.0f / CellSize;
        int managedPainted = 0;

        for (int z = 0; z < Height; z++)
        {
            float wz = OriginWorldXZ.Y + (z + 0.5f) * CellSize;
            for (int x = 0; x < Width; x++)
            {
                float wx = OriginWorldXZ.X + (x + 0.5f) * CellSize;
                float hC = sampleHeightAtXZ(wx, wz);
                float hR = sampleHeightAtXZ(wx + CellSize, wz);
                float hF = sampleHeightAtXZ(wx, wz + CellSize);

                float slope = MathF.Max(MathF.Abs(hR - hC), MathF.Abs(hF - hC)) * invStep;
                if (slope >= maxTan)
                {
                    SetCellCost(x, z, CostImpassable);
                    managedPainted++;
                }
                else if (slope >= warnTan)
                {
                    byte rough = (byte)Math.Clamp(CostNormal + steepExtraCost, 2, 250);
                    if (GetCellCost(x, z) < rough) SetCellCost(x, z, rough);
                    managedPainted++;
                }
            }
        }
        if (managedPainted > 0) MarkAllChannelsDirty();
        return managedPainted;
    }

    public void SetChannelGoal(int channelIdx, Vector3 goalWorldPos, bool rebuildNow = false)
    {
        if (channelIdx < 0 || channelIdx >= ChannelCount
            || !float.IsFinite(goalWorldPos.X) || !float.IsFinite(goalWorldPos.Y) || !float.IsFinite(goalWorldPos.Z))
            return;

        if (_native != null)
        {
            AstraHordeNavNativeAbi.FlowSetGoalFn(
                _native, channelIdx, goalWorldPos.X, goalWorldPos.Y, goalWorldPos.Z, rebuildNow ? 1 : 0);
            return;
        }

        var ch = _channels[channelIdx];
        ch.PrimaryGoalWorld = goalWorldPos;
        ch.HasGoal = true;
        ch.Dirty = true;
        if (rebuildNow)
            RebuildChannel(channelIdx);
    }

    public void MarkAllChannelsDirty()
    {
        if (_native != null) return;
        for (int i = 0; i < _channels.Length; i++)
            if (_channels[i].HasGoal) _channels[i].Dirty = true;
    }

    /// <summary>
    /// Advances the channel's rebuild by about <paramref name="maxCells"/> cells of work (0: to the end), so a large
    /// field can be spread over frames. Returns 1 when the new field is served, 0 while the build runs, -1 for a bad
    /// channel. Meanwhile sampling keeps the last finished field. Without the native entry point (older engines, or
    /// the managed fallback) it rebuilds in full and returns 1.
    /// </summary>
    public int RebuildChannelSliced(int channelIdx, int maxCells)
    {
        if (channelIdx < 0 || channelIdx >= ChannelCount) return -1;
        if (_native != null && AstraHordeNavNativeAbi.FlowRebuildChannelSlicedFn != null)
            return AstraHordeNavNativeAbi.FlowRebuildChannelSlicedFn(_native, channelIdx, null, 0, maxCells);
        return RebuildChannel(channelIdx) ? 1 : -1;
    }

    public bool RebuildChannel(int channelIdx, IReadOnlyList<Vector3> extraGoals = null)
    {
        if (channelIdx < 0 || channelIdx >= ChannelCount) return false;

        if (_native != null)
        {
            if (extraGoals == null || extraGoals.Count == 0)
                return AstraHordeNavNativeAbi.FlowRebuildChannelFn(_native, channelIdx, null, 0) != 0;

            float[] buf = ArrayPool<float>.Shared.Rent(extraGoals.Count * 3);
            try
            {
                for (int i = 0; i < extraGoals.Count; i++)
                {
                    buf[i * 3 + 0] = extraGoals[i].X;
                    buf[i * 3 + 1] = extraGoals[i].Y;
                    buf[i * 3 + 2] = extraGoals[i].Z;
                }
                fixed (float* p = buf)
                    return AstraHordeNavNativeAbi.FlowRebuildChannelFn(_native, channelIdx, p, extraGoals.Count) != 0;
            }
            finally
            {
                ArrayPool<float>.Shared.Return(buf);
            }
        }

        var ch = _channels[channelIdx];
        if (!ch.HasGoal) return false;

        _sw.Restart();
        int[] integ = ch.IntegrationField;
        Vector2[] vectors = ch.FlowVectors;
        Array.Fill(integ, IntegrationMax);
        _open.Clear();

        void EnqueueGoal(Vector3 goal)
        {
            if (!WorldToCell(goal.X, goal.Z, out int x, out int z)) return;
            int index = z * Width + x;
            if (_costField[index] == CostImpassable)
            {
                for (int n = 0; n < 4; n++)
                {
                    int nx = x + NeighDx[n], nz = z + NeighDz[n];
                    if (GetCellCost(nx, nz) == CostImpassable) continue;
                    index = nz * Width + nx;
                    break;
                }
            }
            if (_costField[index] == CostImpassable || integ[index] == 0) return;
            integ[index] = 0;
            _open.Enqueue(index, 0);
        }

        EnqueueGoal(ch.PrimaryGoalWorld);
        if (extraGoals != null)
            foreach (var g in extraGoals) EnqueueGoal(g);

        while (_open.TryDequeue(out int current, out int cost))
        {
            if (integ[current] != cost) continue;
            int x = current % Width, z = current / Width;
            for (int n = 0; n < NeighDx.Length; n++)
            {
                int nx = x + NeighDx[n], nz = z + NeighDz[n];
                if (!CanStep(x, z, nx, nz)) continue;
                int next = nz * Width + nx;
                int candidate = cost + Math.Max(1, (int)_costField[current]) * NeighStepScale[n];
                if (candidate >= integ[next]) continue;
                integ[next] = candidate;
                _open.Enqueue(next, candidate);
            }
        }

        int reachable = 0;
        for (int z = 0; z < Height; z++)
        {
            int row = z * Width;
            for (int x = 0; x < Width; x++)
            {
                int idx = row + x;
                int bestVal = integ[idx];
                if (bestVal >= IntegrationMax) { vectors[idx] = Vector2.Zero; continue; }
                reachable++;
                if (bestVal == 0) { vectors[idx] = Vector2.Zero; continue; }

                int bestDx = 0, bestDz = 0;
                for (int n = 0; n < 8; n++)
                {
                    int nx = x + NeighDx[n], nz = z + NeighDz[n];
                    if (!CanStep(x, z, nx, nz)) continue;
                    int nIdx = nz * Width + nx;
                    int nv = integ[nIdx] + Math.Max(1, (int)_costField[nIdx]) * NeighStepScale[n] - 1;
                    if (nv < bestVal) { bestVal = nv; bestDx = NeighDx[n]; bestDz = NeighDz[n]; }
                }

                var dir = new Vector2(bestDx, bestDz);
                float lenSq = dir.LengthSquared();
                vectors[idx] = lenSq > 1e-6f ? dir / MathF.Sqrt(lenSq) : Vector2.Zero;
            }
        }

        ch.ReachableCellCount = reachable;
        ch.Dirty = false;
        _sw.Stop();
        ch.LastBuildMs = _sw.Elapsed.TotalMilliseconds;
        return true;
    }

    private bool CanStep(int x, int z, int nx, int nz) =>
        GetCellCost(nx, nz) != CostImpassable
        && (x == nx || z == nz ||
            (GetCellCost(nx, z) != CostImpassable && GetCellCost(x, nz) != CostImpassable));

    public bool CanTraverse(Vector2 from, Vector2 to)
    {
        if (_native != null)
            return AstraHordeNavNativeAbi.FlowCanTraverseFn(_native, from.X, from.Y, to.X, to.Y) != 0;

        if (!WorldToCell(from.X, from.Y, out int x, out int z) || !WorldToCell(to.X, to.Y, out _, out _)) return false;
        int steps = Math.Max(1, (int)MathF.Ceiling(Vector2.Distance(from, to) / (CellSize * 0.45f)));
        for (int i = 1; i <= steps; i++)
        {
            var next = Vector2.Lerp(from, to, (float)i / steps);
            if (!WorldToCell(next.X, next.Y, out int nx, out int nz) || !CanStep(x, z, nx, nz)) return false;
            x = nx;
            z = nz;
        }
        return true;
    }

    public Vector2 SampleFlowDirection(int channelIdx, float worldX, float worldZ, out bool insideGrid)
    {
        if (_native != null)
        {
            float dx = 0f, dz = 0f;
            int inside = 0;
            AstraHordeNavNativeAbi.FlowSampleDirFn(_native, channelIdx, worldX, worldZ, &dx, &dz, &inside);
            insideGrid = inside != 0;
            return new Vector2(dx, dz);
        }

        insideGrid = WorldToCell(worldX, worldZ, out int x, out int z);
        if (!insideGrid || channelIdx < 0 || channelIdx >= ChannelCount) return Vector2.Zero;
        var ch = _channels[channelIdx];
        if (!ch.HasGoal || ch.Dirty) return Vector2.Zero;

        int current = z * Width + x;
        var cell = ch.FlowVectors[current];
        if (cell == Vector2.Zero || _costField[current] == CostImpassable) return Vector2.Zero;

        float fx = Math.Clamp((worldX - OriginWorldXZ.X) / CellSize - 0.5f, 0f, Width - 1);
        float fz = Math.Clamp((worldZ - OriginWorldXZ.Y) / CellSize - 0.5f, 0f, Height - 1);
        int x0 = (int)fx, z0 = (int)fz;
        int x1 = Math.Min(x0 + 1, Width - 1), z1 = Math.Min(z0 + 1, Height - 1);
        var vectors = ch.FlowVectors;
        var low = Vector2.Lerp(vectors[z0 * Width + x0], vectors[z0 * Width + x1], fx - x0);
        var high = Vector2.Lerp(vectors[z1 * Width + x0], vectors[z1 * Width + x1], fx - x0);
        var blended = Vector2.Lerp(low, high, fz - z0);
        if (blended.LengthSquared() < 1e-4f || Vector2.Dot(cell, blended) <= 0f) return cell;
        blended = Vector2.Normalize(blended);
        var from = new Vector2(worldX, worldZ);
        return CanTraverse(from, from + blended * CellSize * 0.5f) ? blended : cell;
    }

    public int SampleIntegrationCost(int channelIdx, float worldX, float worldZ)
    {
        if (_native != null)
            return AstraHordeNavNativeAbi.FlowSampleIntegFn(_native, channelIdx, worldX, worldZ);

        if (channelIdx < 0 || channelIdx >= ChannelCount) return IntegrationMax;
        if (_channels[channelIdx].Dirty || !WorldToCell(worldX, worldZ, out int cx, out int cz)) return IntegrationMax;
        return _channels[channelIdx].IntegrationField[cz * Width + cx];
    }

    internal bool ManagedEvaluateSteer(
        AstraSpatialHash spatial,
        in AstraHordeAgentStepIn input,
        out AstraHordeAgentStepOut output)
    {
        output = default;
        output.NewPosX = input.PosX;
        output.NewPosZ = input.PosZ;
        output.NewYaw = input.Yaw;

        if (input.FlowChannel < 0 || input.FlowChannel >= ChannelCount)
            return false;

        var ch = _channels[input.FlowChannel];
        if (!ch.HasGoal)
            return false;

        float effDt = Math.Clamp(input.Dt, 0.0001f, 0.20f);
        float toGoalX = ch.PrimaryGoalWorld.X - input.PosX;
        float toGoalZ = ch.PrimaryGoalWorld.Z - input.PosZ;
        float goalDist = MathF.Sqrt(toGoalX * toGoalX + toGoalZ * toGoalZ);
        output.LastGoalDistance = goalDist;

        float stopR = MathF.Max(0.25f, input.ArrivalStopRadius);
        float arrivalFactor = goalDist <= stopR ? 0f : Math.Clamp((goalDist - stopR) / MathF.Max(stopR, 1.5f), 0f, 1f);
        output.ArrivedAtGoal = goalDist <= stopR ? (byte)1 : (byte)0;

        Vector2 flowDir = arrivalFactor > 0.001f
            ? SampleFlowDirection(input.FlowChannel, input.PosX, input.PosZ, out _)
            : Vector2.Zero;

        Vector2 sepForce = Vector2.Zero;
        Vector2 alignVel = Vector2.Zero;
        int neighCount = 0;
        if (input.AllowSpatialQuery != 0 && spatial != null)
        {
            float sepR = input.SeparationRadius > 0.1f ? input.SeparationRadius : 1.35f;
            int maxNeigh = Math.Clamp(input.MaxNeighbors, 2, 32);
            spatial.ComputeSeparationAndAlignment(
                input.EntityId, input.PosX, input.PosZ, sepR, maxNeigh,
                out sepForce, out alignVel, out neighCount);
        }
        output.NeighborCount = Math.Min(neighCount, 255);

        float maxSpd = input.MaxSpeed > 0.1f ? input.MaxSpeed : 4.6f;
        Vector2 desiredVel = flowDir * (maxSpd * arrivalFactor * input.FlowWeight);
        desiredVel += sepForce * (maxSpd * input.SeparationWeight * input.GlobalSepMult);
        if (neighCount > 0 && arrivalFactor > 0.05f)
        {
            float alignW = input.AlignmentWeight * input.GlobalAlignMult;
            if (alignW > 0.001f)
                desiredVel += (alignVel - new Vector2(input.VelX, input.VelZ)) * alignW;
        }
        float desiredLenSq = desiredVel.LengthSquared();
        if (desiredLenSq > maxSpd * maxSpd)
            desiredVel *= maxSpd / MathF.Sqrt(desiredLenSq);

        Vector2 curVel = new(input.VelX, input.VelZ);
        float accel = input.Acceleration > 0.1f ? input.Acceleration : 14.0f;
        Vector2 deltaV = desiredVel - curVel;
        float maxDeltaV = accel * effDt;
        float deltaLenSq = deltaV.LengthSquared();
        Vector2 newVel = deltaLenSq > maxDeltaV * maxDeltaV ? curVel + deltaV * (maxDeltaV / MathF.Sqrt(deltaLenSq)) : desiredVel;

        float nextX = input.PosX + newVel.X * effDt;
        float nextZ = input.PosZ + newVel.Y * effDt;
        Vector2 start = new(input.PosX, input.PosZ);
        if (!CanTraverse(start, new Vector2(nextX, nextZ)))
        {
            bool xWalk = newVel.X != 0f && CanTraverse(start, new Vector2(nextX, input.PosZ));
            bool zWalk = newVel.Y != 0f && CanTraverse(start, new Vector2(input.PosX, nextZ));
            if (xWalk && (!zWalk || MathF.Abs(newVel.X) >= MathF.Abs(newVel.Y))) newVel.Y = 0f;
            else if (zWalk) newVel.X = 0f;
            else newVel = Vector2.Zero;
            nextX = input.PosX + newVel.X * effDt;
            nextZ = input.PosZ + newVel.Y * effDt;
        }

        float invDt = 1f / MathF.Max(effDt, 0.001f);
        Vector2 worldAccel = (newVel - curVel) * invDt;
        float cosYaw = MathF.Cos(input.Yaw);
        float sinYaw = MathF.Sin(input.Yaw);
        output.LocalAccelX = worldAccel.X * cosYaw - worldAccel.Y * sinYaw;
        output.LocalAccelZ = worldAccel.X * sinYaw + worldAccel.Y * cosYaw;

        output.NewVelX = newVel.X;
        output.NewVelZ = newVel.Y;
        output.NewPosX = input.IntegrateTransform != 0 ? nextX : input.PosX;
        output.NewPosZ = input.IntegrateTransform != 0 ? nextZ : input.PosZ;
        if (input.IntegrateTransform != 0 && newVel.LengthSquared() > 0.04f)
        {
            float targetYaw = MathF.Atan2(newVel.X, newVel.Y);
            float diff = MathF.IEEERemainder(targetYaw - input.Yaw, MathF.Tau);
            float maxTurn = (input.TurnSpeedRad > 0.1f ? input.TurnSpeedRad : 9.0f) * effDt;
            float applied = Math.Clamp(diff, -maxTurn, maxTurn);
            output.NewYaw = MathF.IEEERemainder(input.Yaw + applied, MathF.Tau);
            output.AngularVelY = applied * invDt;
        }
        output.Valid = 1;
        return true;
    }
}
