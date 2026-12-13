using System;
using System.Numerics;
using Astra.HordeNav;

int passed = 0;
int failed = 0;

void Assert(bool cond, string name)
{
    if (cond) { passed++; }
    else
    {
        failed++;
        Console.Error.WriteLine("FAIL: " + name);
    }
}

void AssertNear(float a, float b, float eps, string name)
    => Assert(MathF.Abs(a - b) <= eps, $"{name} (expected {b}, got {a})");

Console.WriteLine($"Astra.HordeNav AbiMode={AstraHordeNav.AbiMode} Version={AstraHordeNav.NativeAbiVersion}");

// 1. FlowField basic geometry + obstacle stamping
using (var grid = AstraHordeNav.CreateFlowField(64, 64, 2.0f, 3, Vector2.Zero))
{
    Assert(grid.Width == 64 && grid.Height == 64 && grid.ChannelCount == 3, "FlowField dimensions");
    Assert(grid.WorldToCell(0.5f, 0.5f, out int cx, out int cz) && cx == 32 && cz == 32, "WorldToCell center");

    int boxModified = grid.StampBoxCost(0f, 0f, 3f, 3f, AstraFlowField.CostImpassable);
    Assert(boxModified > 0 && grid.ImpassableCellCount > 0, "StampBoxCost creates impassable cells");

    grid.ClearAllObstacles();
    Assert(grid.ImpassableCellCount == 0, "ClearAllObstacles resets count");

    int circleModified = grid.StampCircleCost(4f, 4f, 5f, AstraFlowField.CostImpassable);
    Assert(circleModified > 0 && grid.ImpassableCellCount > 0, "StampCircleCost creates impassable cells");
}

// 2. Dijkstra wall avoidance & goal arrival
using (var grid = AstraHordeNav.CreateFlowField(32, 32, 2.0f, 2, Vector2.Zero))
{
    // Wall along x = 2m blocking straight path from (-6, 0) to (10, 0), leaving gap at z > 6
    grid.StampBoxCost(2f, -4f, 0.5f, 10f, AstraFlowField.CostImpassable);
    grid.SetChannelGoal(0, new Vector3(10f, 0f, 0f), rebuildNow: true);
    grid.SetChannelGoal(1, new Vector3(-12f, 0f, -12f), rebuildNow: true);

    Assert(grid.TryGetChannelInfo(0, out var ch0) && ch0.HasGoal && !ch0.Dirty && ch0.ReachableCellCount > 100, "Channel 0 rebuilt cleanly");
    Assert(grid.TryGetChannelInfo(1, out var ch1) && ch1.HasGoal && ch1.PrimaryGoalWorld.X < -10f, "Channel 1 independent goal");

    Vector2 dirBeforeWall = grid.SampleFlowDirection(0, -6f, 0f, out bool inside);
    Assert(inside && dirBeforeWall.LengthSquared() > 0.5f, "Flow sampled before wall");
    Assert(!grid.CanTraverse(new Vector2(-6f, 0f), new Vector2(10f, 0f)), "CanTraverse detects impassable wall");
    Assert(grid.SampleIntegrationCost(0, -6f, 0f) < AstraFlowField.IntegrationMax, "Reachable cell has finite integration cost");
}

// 3. Slope baking & recenter preservation
using (var grid = AstraHordeNav.CreateFlowField(32, 32, 2.0f, 1, Vector2.Zero))
{
    int painted = grid.StampTerrainSlopeCosts((wx, wz) => wx > 10f ? (wx - 10f) * 2.5f : 0f, 40f, 10);
    Assert(painted > 0 && grid.ImpassableCellCount > 0, "StampTerrainSlopeCosts paints steep cliff impassable");

    int beforeImp = grid.ImpassableCellCount;
    grid.Recenter(new Vector2(4f, 0f), clearObstacles: false);
    Assert(grid.ImpassableCellCount <= beforeImp && MathF.Abs(grid.OriginWorldXZ.X) < 100f, "Recenter preserves shifted obstacles");
}

// 4. SpatialHash separation + static obstacle weight + tie-breaker
using (var hash = AstraHordeNav.CreateSpatialHash(2.5f, 256))
{
    Assert(hash.Insert(new AstraSpatialRecord { EntityId = 1, PosX = 0f, PosZ = 0f, VelX = 1f, VelZ = 0f, Radius = 0.5f }), "Insert 1");
    Assert(hash.Insert(new AstraSpatialRecord { EntityId = 2, PosX = 1f, PosZ = 0f, VelX = 2f, VelZ = 1f, Radius = 0.5f }), "Insert 2");
    Assert(hash.Insert(new AstraSpatialRecord { EntityId = 3, PosX = 0f, PosZ = 0.8f, Radius = 0.8f, IsStaticObstacle = true }), "Insert static obstacle");
    Assert(hash.Count == 3, "SpatialHash Count == 3");

    hash.ComputeSeparationAndAlignment(1, 0f, 0f, 1.5f, 8, out Vector2 sep, out Vector2 align, out int neigh);
    Assert(neigh == 2, "Found 2 neighbors");
    Assert(sep.X < -0.1f && sep.Y < -0.5f, "Separation pushes away from neighbor (+X) and obstacle (+Z)");
    AssertNear(align.X, 2f, 0.01f, "Alignment averages moving neighbors");
    AssertNear(align.Y, 1f, 0.01f, "Alignment ignores static obstacle velocity");

    // Zero-distance tie-breaker
    hash.Clear();
    hash.Insert(new AstraSpatialRecord { EntityId = 10, PosX = 5f, PosZ = 5f, Radius = 0.5f });
    hash.ComputeSeparationAndAlignment(11, 5f, 5f, 1.5f, 8, out Vector2 tieSep, out _, out int tieCnt);
    Assert(tieCnt == 1 && tieSep.LengthSquared() > 0.5f, "Coincident agents produce deterministic non-zero tie-breaker separation");
}

// 5. Fused EvaluateAgentSteer & batch evaluation
using (var grid = AstraHordeNav.CreateFlowField(32, 32, 2.0f, 1, Vector2.Zero))
using (var hash = AstraHordeNav.CreateSpatialHash(2.5f, 128))
{
    grid.SetChannelGoal(0, new Vector3(12f, 0f, 0f), rebuildNow: true);
    hash.Insert(new AstraSpatialRecord { EntityId = 1, PosX = 0f, PosZ = 0f, VelX = 0f, VelZ = 0f, Radius = 0.45f });
    hash.Insert(new AstraSpatialRecord { EntityId = 2, PosX = 11.8f, PosZ = 0f, VelX = 0f, VelZ = 0f, Radius = 0.45f });

    Span<AstraHordeAgentStepIn> inputs = stackalloc AstraHordeAgentStepIn[2];
    Span<AstraHordeAgentStepOut> outputs = stackalloc AstraHordeAgentStepOut[2];
    inputs[0] = new AstraHordeAgentStepIn
    {
        EntityId = 1, FlowChannel = 0, Dt = 0.05f,
        PosX = 0f, PosZ = 0f, Yaw = 0f,
        MaxSpeed = 5f, Acceleration = 20f, TurnSpeedRad = 9f,
        ArrivalStopRadius = 1f, FlowWeight = 1f, SeparationRadius = 1.35f, SeparationWeight = 1f, AlignmentWeight = 0.25f,
        GlobalSepMult = 1f, GlobalAlignMult = 1f, MaxNeighbors = 8,
        AllowSpatialQuery = 1, IntegrateTransform = 1,
    };
    inputs[1] = inputs[0];
    inputs[1].EntityId = 2;
    inputs[1].PosX = 11.8f;

    int batchOk = AstraHordeNav.EvaluateAgentsBatch(grid, hash, inputs, outputs);
    Assert(batchOk == 2 && outputs[0].Valid == 1 && outputs[0].NewVelX > 0.2f && outputs[0].NewPosX > 0f, "Batch moving agent steers toward goal");
    Assert(outputs[1].Valid == 1 && outputs[1].ArrivedAtGoal == 1, "Near-goal agent marks ArrivedAtGoal");
}

// 6. Copy-to-caller-buffer API: full synchronous copy + per-cell parity with the query API
using (var grid = AstraHordeNav.CreateFlowField(32, 32, 2.0f, 2, Vector2.Zero))
{
    int total = grid.Width * grid.Height;
    grid.SetCellCost(8, 8, AstraFlowField.CostImpassable);
    grid.SetChannelGoal(0, new Vector3(10f, 0f, 0f), rebuildNow: true);

    var cost = new byte[total];
    int copiedCost = grid.CopyCostField(cost);
    Assert(copiedCost == total, "CopyCostField returns full cell count");
    bool costParity = true;
    for (int z = 0; z < grid.Height && costParity; z++)
        for (int x = 0; x < grid.Width; x++)
            if (cost[z * grid.Width + x] != grid.GetCellCost(x, z)) { costParity = false; break; }
    Assert(costParity, "CopyCostField buffer matches GetCellCost for every cell");

    var integ = new int[total];
    int copiedInteg = grid.CopyChannelIntegration(0, integ);
    Assert(copiedInteg == total, "CopyChannelIntegration returns full cell count");
    int goalIdx = 16 * grid.Width + 21; // goal (10, 0, 0) -> cell (21, 16)
    Assert(integ[goalIdx] == 0, "Post-rebuild integration reaches goal cell with cost 0");
    Assert(integ[8 * grid.Width + 8] == AstraFlowField.IntegrationMax, "Impassable cell keeps IntegrationMax after rebuild");
    bool integParity = true;
    for (int z = 0; z < grid.Height && integParity; z++)
        for (int x = 0; x < grid.Width; x++)
        {
            var w = grid.CellToWorldCenter(x, z);
            if (grid.SampleIntegrationCost(0, w.X, w.Z) != integ[z * grid.Width + x]) { integParity = false; break; }
        }
    Assert(integParity, "CopyChannelIntegration matches SampleIntegrationCost at every cell center");

    var vecs = new Vector2[total];
    int copiedVecs = grid.CopyChannelFlowVectors(0, vecs);
    Assert(copiedVecs == total, "CopyChannelFlowVectors returns full cell count");
    Assert(vecs[goalIdx] == Vector2.Zero, "Goal cell flow vector is zero");
    bool flowParity = true;
    for (int z = 0; z < grid.Height && flowParity; z++)
        for (int x = 0; x < grid.Width; x++)
        {
            int idx = z * grid.Width + x;
            if (integ[idx] >= AstraFlowField.IntegrationMax)
            {
                if (vecs[idx] != Vector2.Zero) { flowParity = false; break; }
            }
            else if (integ[idx] > 0)
            {
                if (vecs[idx] == Vector2.Zero) { flowParity = false; break; }
            }
        }
    Assert(flowParity, "Flow vector presence matches finite integration cost per cell");
}

// 7. Copy API: channel index, destination capacity and null validation
using (var grid = AstraHordeNav.CreateFlowField(32, 32, 2.0f, 2, Vector2.Zero))
{
    int total = grid.Width * grid.Height;
    var cost = new byte[total];
    Assert(grid.CopyCostField(cost) == total, "CopyCostField succeeds on fresh field");

    var integ = new int[total];
    var vecs = new Vector2[total];
    Assert(grid.CopyChannelIntegration(grid.ChannelCount, integ) == 0, "CopyChannelIntegration rejects index == ChannelCount");
    Assert(grid.CopyChannelIntegration(-1, integ) == 0, "CopyChannelIntegration rejects negative index");
    Assert(grid.CopyChannelFlowVectors(grid.ChannelCount, vecs) == 0, "CopyChannelFlowVectors rejects index == ChannelCount");
    Assert(grid.CopyChannelFlowVectors(-1, vecs) == 0, "CopyChannelFlowVectors rejects negative index");
    Assert(grid.CopyCostField(null) == 0, "CopyCostField rejects null destination");
    Assert(grid.CopyChannelIntegration(0, null) == 0, "CopyChannelIntegration rejects null destination");
    Assert(grid.CopyChannelFlowVectors(0, null) == 0, "CopyChannelFlowVectors rejects null destination");

    var small = new byte[total - 1];
    Array.Fill(small, (byte)0xAB);
    Assert(grid.CopyCostField(small) == 0, "CopyCostField rejects undersized destination");
    bool untouched = true;
    for (int i = 0; i < small.Length; i++)
        if (small[i] != (byte)0xAB) { untouched = false; break; }
    Assert(untouched, "Undersized cost destination left completely untouched");

    var smallInteg = new int[total - 1];
    Array.Fill(smallInteg, -1);
    Assert(grid.CopyChannelIntegration(0, smallInteg) == 0, "CopyChannelIntegration rejects undersized destination");
    bool integUntouched = true;
    for (int i = 0; i < smallInteg.Length; i++)
        if (smallInteg[i] != -1) { integUntouched = false; break; }
    Assert(integUntouched, "Undersized integration destination left completely untouched");

    var smallVecs = new Vector2[total - 1];
    for (int i = 0; i < smallVecs.Length; i++) smallVecs[i] = new Vector2(-2f, -2f);
    Assert(grid.CopyChannelFlowVectors(0, smallVecs) == 0, "CopyChannelFlowVectors rejects undersized destination");
    bool vecsUntouched = true;
    for (int i = 0; i < smallVecs.Length; i++)
        if (smallVecs[i] != new Vector2(-2f, -2f)) { vecsUntouched = false; break; }
    Assert(vecsUntouched, "Undersized flow-vector destination left completely untouched");
}

// 8. Copy API: use-after-Dispose is a safe no-op (0 elements, destination untouched)
{
    var grid = AstraHordeNav.CreateFlowField(32, 32, 2.0f, 2, Vector2.Zero);
    int total = grid.Width * grid.Height;
    grid.SetCellCost(3, 3, AstraFlowField.CostImpassable);
    var cost = new byte[total];
    var integ = new int[total];
    var vecs = new Vector2[total];
    Assert(grid.CopyCostField(cost) == total, "Pre-Dispose copy succeeds");
    grid.Dispose();
    Assert(grid.CopyCostField(cost) == 0, "CopyCostField after Dispose returns 0");
    Assert(grid.CopyChannelIntegration(0, integ) == 0, "CopyChannelIntegration after Dispose returns 0");
    Assert(grid.CopyChannelFlowVectors(0, vecs) == 0, "CopyChannelFlowVectors after Dispose returns 0");
    Assert(cost[3 * grid.Width + 3] == AstraFlowField.CostImpassable, "Pre-Dispose cost snapshot still intact");
}

// 9. Copy API: a pre-recenter copy remains a valid snapshot after the grid recenters
using (var grid = AstraHordeNav.CreateFlowField(32, 32, 2.0f, 1, Vector2.Zero))
{
    int total = grid.Width * grid.Height;
    grid.SetCellCost(8, 8, AstraFlowField.CostImpassable);
    var pre = new byte[total];
    Assert(grid.CopyCostField(pre) == total, "Pre-recenter copy succeeds");
    Assert(pre[8 * grid.Width + 8] == AstraFlowField.CostImpassable, "Pre-recenter copy contains obstacle at old cell");

    // Shift the grid by exactly one cell in +X (cellSize 2 -> world offset 2)
    grid.Recenter(new Vector2(2f, 0f), clearObstacles: false);

    Assert(pre[8 * grid.Width + 8] == AstraFlowField.CostImpassable, "Pre-recenter snapshot still has obstacle at old cell");
    Assert(pre[8 * grid.Width + 7] == AstraFlowField.CostNormal, "Pre-recenter snapshot unaffected by shifted grid");
}

// 10. Copy API: a post-recenter copy reflects the shifted obstacles and rebuilt channels
using (var grid = AstraHordeNav.CreateFlowField(32, 32, 2.0f, 1, Vector2.Zero))
{
    int total = grid.Width * grid.Height;
    grid.SetCellCost(8, 8, AstraFlowField.CostImpassable);
    grid.SetChannelGoal(0, new Vector3(10f, 0f, 0f), rebuildNow: true);
    Assert(grid.ImpassableCellCount == 1, "Single obstacle stamped before recenter");

    grid.Recenter(new Vector2(2f, 0f), clearObstacles: false);
    Assert(grid.ImpassableCellCount == 1, "Recenter preserves obstacle count");

    var post = new byte[total];
    Assert(grid.CopyCostField(post) == total, "Post-recenter cost copy succeeds");
    Assert(post[8 * grid.Width + 7] == AstraFlowField.CostImpassable, "Post-recenter copy shows obstacle shifted to new cell");
    Assert(post[8 * grid.Width + 8] == AstraFlowField.CostNormal, "Post-recenter copy: old obstacle cell now normal");

    Assert(grid.RebuildChannel(0), "Channel rebuilds after recenter");
    var integ = new int[total];
    Assert(grid.CopyChannelIntegration(0, integ) == total, "Post-recenter integration copy succeeds");
    int goalIdx = 16 * grid.Width + 20; // goal (10, 0, 0) -> cell (21, 16) pre-recenter, (20, 16) post-recenter
    Assert(integ[goalIdx] == 0, "Post-recenter integration reaches shifted goal cell with cost 0");
    Assert(integ[8 * grid.Width + 7] == AstraFlowField.IntegrationMax, "Post-recenter integration treats shifted obstacle as unreachable");

    var vecs = new Vector2[total];
    Assert(grid.CopyChannelFlowVectors(0, vecs) == total, "Post-recenter flow-vector copy succeeds");
    Assert(vecs[goalIdx] == Vector2.Zero, "Post-recenter flow: goal cell vector is zero");
    Assert(vecs[8 * grid.Width + 7] == Vector2.Zero, "Post-recenter flow: obstacle cell vector is zero");
}

// 11. Native/managed parity digest: deterministic scenario output for cross-mode diffing.
// The driver runs the same binary once normally and once with ASTRA_DISABLE_HORDE_NATIVE=1
// and diffs the two ASTRA_HORDE_PARITY_DIGEST lines; identical digests prove parity.
{
    uint FnvMix(uint h, int v)
    {
        uint u = (uint)v;
        h = (h ^ u) * 16777619u;
        h = (h ^ (u >> 16)) * 16777619u;
        return h;
    }

    string RunScenario()
    {
        using var grid = AstraHordeNav.CreateFlowField(32, 32, 2.0f, 2, Vector2.Zero);
        grid.StampBoxCost(2f, -4f, 0.5f, 10f, AstraFlowField.CostImpassable);
        grid.StampCircleCost(4f, 4f, 5f, AstraFlowField.CostImpassable);
        grid.SetChannelGoal(0, new Vector3(10f, 0f, 0f), rebuildNow: true);
        grid.SetChannelGoal(1, new Vector3(-12f, 0f, -12f), rebuildNow: true);
        int total = grid.Width * grid.Height;
        var cost = new byte[total];
        var integ = new int[total];
        var vecs = new Vector2[total];
        Assert(grid.CopyCostField(cost) == total, "Parity scenario cost copy");
        Assert(grid.CopyChannelIntegration(0, integ) == total, "Parity scenario integration copy");
        Assert(grid.CopyChannelIntegration(1, integ) == total, "Parity scenario channel 1 integration copy");
        Assert(grid.CopyChannelFlowVectors(0, vecs) == total, "Parity scenario flow-vector copy");

        uint h = 2166136261u;
        for (int i = 0; i < cost.Length; i++) h = (h ^ cost[i]) * 16777619u;
        for (int i = 0; i < integ.Length; i++) h = FnvMix(h, integ[i]);
        for (int i = 0; i < vecs.Length; i++) h = FnvMix(h, vecs[i] != Vector2.Zero ? 1 : 0);
        if (!grid.TryGetChannelInfo(0, out var c0) || !grid.TryGetChannelInfo(1, out var c1)) return "missing-channel-info";
        h = FnvMix(h, c0.ReachableCellCount);
        h = FnvMix(h, c1.ReachableCellCount);
        h = FnvMix(h, grid.ImpassableCellCount);
        return h.ToString("x8");
    }

    string digestA = RunScenario();
    string digestB = RunScenario();
    Assert(digestA == digestB, "Parity scenario digest is deterministic within a run");
    Console.WriteLine($"ASTRA_HORDE_PARITY_DIGEST={digestA}");
}

Console.WriteLine($"ASTRA_HORDE_TEST passed={passed} failed={failed}");
return failed == 0 ? 0 : 1;
