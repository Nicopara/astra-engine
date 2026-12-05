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

Console.WriteLine($"ASTRA_HORDE_TEST passed={passed} failed={failed}");
return failed == 0 ? 0 : 1;
