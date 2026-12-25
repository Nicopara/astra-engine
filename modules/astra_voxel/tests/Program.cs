using System;
using System.IO;
using Astra.Voxel;

static void Assert(bool cond, string msg)
{
    if (!cond) throw new InvalidOperationException("ASSERT FAILED: " + msg);
}

AstraVoxelSystem.ClearPlanets();
string tempDir = Path.Combine(Path.GetTempPath(), "astra_voxel_test_" + Guid.NewGuid().ToString("N"));

try
{
    var desc = new AstraVoxelPlanetDesc
    {
        CenterX = 0,
        CenterY = -6371000,
        CenterZ = 0,
        RadiusM = 6371000,
        TerrainAmplitudeM = 0f,
        MacroFrequency = 0.001f,
        CaveStrength = 0f,
        BaseVoxelSizeM = 1.0f,
        ChunkSpan = 16,
        Seed = 42,
    };

    // 1. 3D spherical SDF at sea level (0, 0, 0) & underground (0, -20, 0)
    using (var planet = new AstraVoxelPlanet(desc))
    {
        float sSurf = planet.EvaluateSdf(0, 0, 0, out _);
        Assert(MathF.Abs(sSurf) < 0.1f, $"Expected surface SDF ~0, got {sSurf}");

        float sDeep = planet.EvaluateSdf(0, -20, 0, out int mat);
        Assert(sDeep < -15f && mat == 2, $"Expected solid bedrock SDF < -15, got {sDeep}, mat={mat}");

        // 2. Carve sphere at (0, 0, 0) radius 10m -> (0, 0, 0) becomes air (+10m)
        var op = new AstraVoxelEditOp
        {
            CenterX = 0,
            CenterY = 0,
            CenterZ = 0,
            RadiusM = 10f,
            SmoothnessM = 1f,
            Kind = (int)AstraVoxelEditKind.CarveSphere,
            BrushProfile = (int)AstraVoxelBrushProfile.GeologicalFull,
            MaterialId = 3,
            Seed = 7,
        };
        Span<AstraVoxelChunkKey> touched = stackalloc AstraVoxelChunkKey[64];
        int nTouched = planet.ApplyEdit(in op, touched);
        Assert(nTouched > 0, "Expected touched chunks > 0");

        float sCarved = planet.EvaluateSdf(0, 0, 0, out _);
        Assert(sCarved > 5f, $"Expected carved center SDF > 5 (air), got {sCarved}");

        int saved = planet.SaveRegion(tempDir);
        Assert(saved == 1, $"Expected 1 saved edit, got {saved}");
    }

    // 3. Reload into a fresh planet instance -> permanence check!
    AstraVoxelSystem.ClearPlanets();
    using (var planet2 = new AstraVoxelPlanet(desc))
    {
        int loaded = planet2.LoadRegion(tempDir);
        Assert(loaded == 1, $"Expected 1 loaded edit, got {loaded}");
        float sReloaded = planet2.EvaluateSdf(0, 0, 0, out _);
        Assert(sReloaded > 5f, $"Expected persisted crater SDF > 5 after reload, got {sReloaded}");
    }

    // 4. Ex PlanetDesc (3D density + spherical biome climate + PlanetAddress-keyed delta save)
    AstraVoxelSystem.ClearPlanets();
    var exDesc = new AstraVoxelPlanetExDesc
    {
        Base = new AstraVoxelPlanetDesc
        {
            CenterX = 0,
            CenterY = -3000,
            CenterZ = 0,
            RadiusM = 3000,
            TerrainAmplitudeM = 120f,
            MacroFrequency = 0.0008f,
            CaveStrength = 0.55f,
            BaseVoxelSizeM = 1.0f,
            ChunkSpan = 16,
            Seed = 9001,
        },
        UniverseSeed = 7777777UL,
        GalaxyId = 1,
        SysX = 5,
        SysY = -2,
        SysZ = 14,
        PlanetIndex = 3,
        BiomeSeed = 12345,
        CaveSeed = 67890,
        OverhangStrength = 0.45f,
        SeaLevelOffsetM = 0f,
        Archetype = 0,
    };
    using (var exPlanet = new AstraVoxelPlanet(exDesc))
    {
        float s0 = exPlanet.EvaluateSdf(0, 0, 0, out _);
        Assert(!float.IsNaN(s0), "Ex planet SDF must be valid");
        int b = exPlanet.SampleBiome(0, 0, 0, out float temp, out float hum, out float cont);
        Assert(temp >= 0f && temp <= 1f && hum >= 0f && hum <= 1f && cont >= 0f && cont <= 1f && b >= 0 && b <= 4,
            $"Invalid biome sample: b={b}, t={temp}, h={hum}, c={cont}");
        Assert(exPlanet.SaveRegion(tempDir) == 0, "Untouched Ex planet must write 0 bytes");

        Span<AstraVoxelGrassInstance> grass = stackalloc AstraVoxelGrassInstance[512];
        int gCount = 0;
        for (int cy = -10; cy <= 10 && gCount == 0; cy++)
            gCount += exPlanet.ScatterChunkGrass(0, 0, cy, 0, 1.0f, grass);
        Assert(gCount > 0, $"Expected surface grass instances > 0 on Temperate planet surface column, got {gCount}");

        // 5. Voxel Water Chunk storage + persistence check
        var waterCells = new AstraVoxelWaterCell[16 * 16];
        for (int i = 0; i < waterCells.Length; i++)
        {
            waterCells[i] = new AstraVoxelWaterCell
            {
                SurfaceOffsetM = 12.5f,
                DepthM = 3.25f,
                FlowSpeed = 0.75f,
                Flags = 2u
            };
        }
        int setRes = exPlanet.SetWaterChunk(1, 0, -1, waterCells);
        Assert(setRes > 0, $"SetWaterChunk failed: {setRes}");
        Assert(exPlanet.WaterChunkCount == 1, $"Expected WaterChunkCount == 1, got {exPlanet.WaterChunkCount}");

        Span<AstraVoxelWaterCell> readBack = stackalloc AstraVoxelWaterCell[16 * 16];
        int got = exPlanet.GetWaterChunk(1, 0, -1, readBack);
        Assert(got == 16 * 16, $"GetWaterChunk count mismatch: {got}");
        Assert(MathF.Abs(readBack[0].DepthM - 3.25f) < 0.01f, $"Water depth mismatch: {readBack[0].DepthM}");
    }

    // 6. Heightfield chunk meshing: LOD0 collider faces + LOD1 heightmap
    AstraVoxelSystem.ClearPlanets();
    var hfDesc = new AstraVoxelPlanetDesc
    {
        CenterX = 0,
        CenterY = -6371000,
        CenterZ = 0,
        RadiusM = 6371000,
        TerrainAmplitudeM = 0f,
        MacroFrequency = 0.001f,
        CaveStrength = 0f,
        BaseVoxelSizeM = 1.0f,
        ChunkSpan = 16,
        Seed = 98765u,
    };

    const int hfSide = 18;
    var hfHeights = new float[hfSide * hfSide];
    var hfMaterialIds = new byte[hfSide * hfSide];
    var hfPackedRgb8 = new uint[hfSide * hfSide];
    Array.Fill(hfHeights, 10f);
    Array.Fill(hfMaterialIds, (byte)1);
    Array.Fill(hfPackedRgb8, 0x80C040u);

    var hfVerts = new AstraVoxelVertex[4096];
    var hfIndices = new int[16384];
    var hfCollider = new float[16384];
    var hfHeightmap = new float[32 * 32];

    using (var hfPlanet = new AstraVoxelPlanet(hfDesc))
    {
        bool hfLod0 = hfPlanet.MeshHeightfieldChunk(
            0, 0, 0, voxelSizeM: 1f, seed: hfDesc.Seed,
            hfHeights, hfMaterialIds, hfPackedRgb8,
            extractColliderFaces: true, extractHeightmap: false,
            hfVerts, hfIndices, hfCollider, hfHeightmap,
            out int hfV0, out int hfI0, out int hfC0);
        Assert(hfLod0, "MeshHeightfieldChunk LOD0 must succeed");
        Assert(hfV0 > 0, $"LOD0 vertCount must be > 0, got {hfV0}");
        Assert(hfI0 > 0 && hfI0 % 3 == 0, $"LOD0 indexCount must be > 0 and divisible by 3, got {hfI0}");
        Assert(hfC0 > 0 && hfC0 % 9 == 0, $"LOD0 colliderFloatCount must be > 0 and divisible by 9, got {hfC0}");

        bool hfLod1 = hfPlanet.MeshHeightfieldChunk(
            1, 0, 0, voxelSizeM: 2f, seed: hfDesc.Seed,
            hfHeights, hfMaterialIds, hfPackedRgb8,
            extractColliderFaces: false, extractHeightmap: true,
            hfVerts, hfIndices, hfCollider, hfHeightmap,
            out int hfV1, out int hfI1, out int hfC1);
        Assert(hfLod1, "MeshHeightfieldChunk LOD1 must succeed");
        Assert(hfV1 > 0, $"LOD1 vertCount must be > 0, got {hfV1}");
        Assert(hfC1 == 0, $"LOD1 without collider faces must emit 0 collider floats, got {hfC1}");
        Assert(float.IsFinite(hfHeightmap[0]) && MathF.Abs(hfHeightmap[0] - 10f) <= 0.1f,
            $"LOD1 heightmap[0] expected ~10, got {hfHeightmap[0]}");
        Assert(float.IsFinite(hfHeightmap[17 * 8 + 8]) && MathF.Abs(hfHeightmap[17 * 8 + 8] - 10f) <= 0.1f,
            $"LOD1 heightmap[17*8+8] expected ~10, got {hfHeightmap[17 * 8 + 8]}");

        // 7. Capsule edit depresses the heightfield and is reflected in both LODs
        var hfCapsule = new AstraVoxelCapsuleEditOp
        {
            X1 = 4, Y1 = 10, Z1 = 8,
            X2 = 12, Y2 = 10, Z2 = 8,
            RadiusM = 2.5f,
            SmoothnessM = 0.25f,
            BrushProfile = (int)AstraVoxelBrushProfile.GeologicalFull,
            MaterialId = 3,
            Seed = 11,
        };
        Span<AstraVoxelChunkKey> hfTouched = stackalloc AstraVoxelChunkKey[64];
        int hfTouchedCount = hfPlanet.ApplyCapsuleEdit(in hfCapsule, hfTouched);
        Assert(hfTouchedCount > 0, $"ApplyCapsuleEdit must touch chunks, got {hfTouchedCount}");
        Assert(hfPlanet.EditCount >= 1, $"EditCount must be >= 1 after capsule edit, got {hfPlanet.EditCount}");

        bool hfRefill = hfPlanet.MeshHeightfieldChunk(
            1, 0, 0, voxelSizeM: 2f, seed: hfDesc.Seed,
            hfHeights, hfMaterialIds, hfPackedRgb8,
            extractColliderFaces: false, extractHeightmap: true,
            hfVerts, hfIndices, hfCollider, hfHeightmap,
            out _, out _, out _);
        Assert(hfRefill, "MeshHeightfieldChunk LOD1 must succeed after capsule edit");
        Assert(float.IsFinite(hfHeightmap[4 * 17 + 4]) && hfHeightmap[4 * 17 + 4] < 9.5f,
            $"Carved heightmap sample near (8,8) must be < 9.5, got {hfHeightmap[4 * 17 + 4]}");

        bool hfLod0After = hfPlanet.MeshHeightfieldChunk(
            0, 0, 0, voxelSizeM: 1f, seed: hfDesc.Seed,
            hfHeights, hfMaterialIds, hfPackedRgb8,
            extractColliderFaces: true, extractHeightmap: false,
            hfVerts, hfIndices, hfCollider, hfHeightmap,
            out int hfVAfter, out _, out _);
        Assert(hfLod0After, "MeshHeightfieldChunk LOD0 must still succeed after capsule edit");
        Assert(hfVAfter > 0, $"LOD0 vertCount after edit must be > 0, got {hfVAfter}");

        // 8. .acaps region save
        int hfSaved = hfPlanet.SaveRegion(tempDir);
        Assert(hfSaved >= 1, $"Heightfield SaveRegion must save >= 1, got {hfSaved}");
        string acapsPath = Path.Combine(tempDir, $"planet_{hfPlanet.Desc.Seed}.acaps");
        Assert(File.Exists(acapsPath), $"Expected .acaps file at {acapsPath}");
    }

    // 9. .acaps reload into a fresh planet restores the capsule edit
    AstraVoxelSystem.ClearPlanets();
    using (var fresh = new AstraVoxelPlanet(hfDesc))
    {
        int hfLoaded = fresh.LoadRegion(tempDir);
        Assert(hfLoaded >= 1, $"Heightfield LoadRegion must load >= 1, got {hfLoaded}");
        Assert(fresh.EditCount >= 1, $"Loaded planet EditCount must be >= 1, got {fresh.EditCount}");

        // 10. SampleSdfGrid: heightfield terrain mode (with carved capsule) and planet mode
        var terrainHeights = new float[32 * 32];
        Array.Fill(terrainHeights, 10f);
        var sdfGrid = new float[4 * 4 * 4];

        int sampledTerrain = fresh.SampleSdfGrid(
            2.0, 6.0, 2.0,
            2f, 2f, 2f,
            4, 4, 4,
            terrainHeights, 32, sdfGrid);
        Assert(sampledTerrain == 64, $"SampleSdfGrid terrain mode must return 64, got {sampledTerrain}");
        Assert(sdfGrid[0] < 0f, $"Underground sample at (2,6,2) must be < 0, got {sdfGrid[0]}");
        Assert(sdfGrid[12] > 0f, $"Above-surface sample at (2,12,2) must be > 0, got {sdfGrid[12]}");
        Assert(sdfGrid[59] > 0f, $"Carved sample at (8,10,8) must be > 0, got {sdfGrid[59]}");

        int sampledPlanet = fresh.SampleSdfGrid(
            2.0, 6.0, 2.0,
            2f, 2f, 2f,
            4, 4, 4,
            ReadOnlySpan<float>.Empty, 1, sdfGrid);
        Assert(sampledPlanet == 64, $"SampleSdfGrid planet mode must return 64, got {sampledPlanet}");
    }

    // 11. RestoreSphere reverts a CarveSphere on planet SDF and heightfield meshing, then re-carves cleanly
    AstraVoxelSystem.ClearPlanets();
    using (var restorePlanet = new AstraVoxelPlanet(desc))
    {
        var carveOp = new AstraVoxelEditOp
        {
            CenterX = 0,
            CenterY = 0,
            CenterZ = 0,
            RadiusM = 10f,
            SmoothnessM = 1f,
            Kind = (int)AstraVoxelEditKind.CarveSphere,
            BrushProfile = (int)AstraVoxelBrushProfile.GeologicalFull,
            MaterialId = 3,
            Seed = 7,
        };
        Span<AstraVoxelChunkKey> touched = stackalloc AstraVoxelChunkKey[64];
        Assert(restorePlanet.ApplyEdit(in carveOp, touched) > 0, "RestoreSphere: carve must touch chunks");
        Assert(restorePlanet.EvaluateSdf(0, -5, 0, out _) > 0f, "RestoreSphere: carved underground point must be air");

        var restoreOp = carveOp;
        restoreOp.Kind = (int)AstraVoxelEditKind.RestoreSphere;
        Assert(restorePlanet.ApplyEdit(in restoreOp, touched) > 0, "RestoreSphere: restore must touch chunks");
        float sRestored = restorePlanet.EvaluateSdf(0, 0, 0, out int restoredMat);
        Assert(MathF.Abs(sRestored) <= 0.5f, $"RestoreSphere: center SDF must return to ~0, got {sRestored}");
        Assert(restoredMat > 0, $"RestoreSphere: restored center must use natural material, got {restoredMat}");
        float sUndergroundRestored = restorePlanet.EvaluateSdf(0, -5, 0, out _);
        Assert(sUndergroundRestored < -4f, $"RestoreSphere: carved underground point must be solid again, got {sUndergroundRestored}");

        Assert(restorePlanet.ApplyEdit(in carveOp, touched) > 0, "RestoreSphere: re-carve must touch chunks");
        Assert(restorePlanet.EvaluateSdf(0, -5, 0, out _) > 0f, "RestoreSphere: re-carved underground point must be air again");
        Assert(restorePlanet.EvaluateSdf(0, 0, 0, out _) > 5f, "RestoreSphere: re-carved center must be air again");
    }

    AstraVoxelSystem.ClearPlanets();
    using (var hfRestorePlanet = new AstraVoxelPlanet(hfDesc))
    {
        var hfCarveOp = new AstraVoxelEditOp
        {
            CenterX = 8,
            CenterY = 10,
            CenterZ = 8,
            RadiusM = 4f,
            SmoothnessM = 0.25f,
            Kind = (int)AstraVoxelEditKind.CarveSphere,
            BrushProfile = (int)AstraVoxelBrushProfile.Smooth,
            MaterialId = 3,
            Seed = 11,
        };
        Span<AstraVoxelChunkKey> hfTouched = stackalloc AstraVoxelChunkKey[64];
        Assert(hfRestorePlanet.ApplyEdit(in hfCarveOp, hfTouched) > 0, "RestoreSphere heightfield: carve must touch chunks");

        bool okCarve = hfRestorePlanet.MeshHeightfieldChunk(
            1, 0, 0, voxelSizeM: 2f, seed: hfDesc.Seed,
            hfHeights, hfMaterialIds, hfPackedRgb8,
            extractColliderFaces: false, extractHeightmap: true,
            hfVerts, hfIndices, hfCollider, hfHeightmap,
            out int hfRvCarve, out _, out _);
        Assert(okCarve, "RestoreSphere heightfield: carve mesh must succeed");
        Assert(hfHeightmap[4 * 17 + 4] < 9.5f,
            $"RestoreSphere heightfield: carved heightmap must dip, got {hfHeightmap[4 * 17 + 4]}");
        float carvedMinY = float.MaxValue;
        for (int i = 0; i < hfRvCarve; i++)
        {
            float ddx = hfVerts[i].Px - 8f, ddz = hfVerts[i].Pz - 8f;
            if (ddx * ddx + ddz * ddz <= 9f) carvedMinY = MathF.Min(carvedMinY, hfVerts[i].Py);
        }
        Assert(carvedMinY < 8f, $"RestoreSphere heightfield: carved mesh must dip below 8, got {carvedMinY}");

        var hfRestoreOp = hfCarveOp;
        hfRestoreOp.Kind = (int)AstraVoxelEditKind.RestoreSphere;
        Assert(hfRestorePlanet.ApplyEdit(in hfRestoreOp, hfTouched) > 0, "RestoreSphere heightfield: restore must touch chunks");

        bool okRestore = hfRestorePlanet.MeshHeightfieldChunk(
            1, 0, 0, voxelSizeM: 2f, seed: hfDesc.Seed,
            hfHeights, hfMaterialIds, hfPackedRgb8,
            extractColliderFaces: false, extractHeightmap: true,
            hfVerts, hfIndices, hfCollider, hfHeightmap,
            out int hfRvRestore, out _, out _);
        Assert(okRestore, "RestoreSphere heightfield: restore mesh must succeed");
        Assert(MathF.Abs(hfHeightmap[4 * 17 + 4] - 10f) <= 0.25f,
            $"RestoreSphere heightfield: heightmap must return to 10, got {hfHeightmap[4 * 17 + 4]}");
        float restoredMinY = float.MaxValue;
        for (int i = 0; i < hfRvRestore; i++)
        {
            float ddx = hfVerts[i].Px - 8f, ddz = hfVerts[i].Pz - 8f;
            if (ddx * ddx + ddz * ddz <= 9f) restoredMinY = MathF.Min(restoredMinY, hfVerts[i].Py);
        }
        Assert(restoredMinY > 9f, $"RestoreSphere heightfield: restored mesh must be ground again, got {restoredMinY}");

        Assert(hfRestorePlanet.ApplyEdit(in hfCarveOp, hfTouched) > 0, "RestoreSphere heightfield: re-carve must touch chunks");
        bool okRecarve = hfRestorePlanet.MeshHeightfieldChunk(
            1, 0, 0, voxelSizeM: 2f, seed: hfDesc.Seed,
            hfHeights, hfMaterialIds, hfPackedRgb8,
            extractColliderFaces: false, extractHeightmap: true,
            hfVerts, hfIndices, hfCollider, hfHeightmap,
            out _, out _, out _);
        Assert(okRecarve, "RestoreSphere heightfield: re-carve mesh must succeed");
        Assert(hfHeightmap[4 * 17 + 4] < 9.5f,
            $"RestoreSphere heightfield: re-carved heightmap must dip again, got {hfHeightmap[4 * 17 + 4]}");
    }

    // 12. Heightfield meshing at 32 and 64 cells per side (padded sides 34 and 66) through the
    // managed fallback. The size comes from the sample arrays, so the heightmap must hold
    // (padded side - 1) squared samples and every one of them must be written.
    Assert(!AstraVoxelAbi.HasHeightfieldMesher,
        "Padded sides 34 and 66 are checked through the managed fallback, so no native voxel library must be loaded");
    Span<AstraVoxelChunkKey> sizeTouched = stackalloc AstraVoxelChunkKey[64];
    foreach (int paddedSide in new[] { 34, 66 })
    {
        int cells = paddedSide - 2;
        int heightmapSide = paddedSide - 1;
        int sampleCount = paddedSide * paddedSide;
        var sizeHeights = new float[sampleCount];
        var sizeMaterialIds = new byte[sampleCount];
        var sizePackedRgb8 = new uint[sampleCount];
        for (int z = 0; z < paddedSide; z++)
        {
            for (int x = 0; x < paddedSide; x++)
            {
                int i = z * paddedSide + x;
                float hills = 6f * MathF.Sin(x * 0.31f) * MathF.Cos(z * 0.27f) + 2.5f * MathF.Sin((x + z) * 0.53f);
                float stepUp = x >= paddedSide / 2 ? 9f : 0f;
                sizeHeights[i] = 20f + hills + stepUp;
                sizeMaterialIds[i] = (byte)(1 + (x / 5 + z / 7) % 3);
                sizePackedRgb8[i] = 0xFF000000u | ((uint)(x * 3 + 16) << 16) | ((uint)(z * 3 + 32) << 8) | (uint)((x + z) * 2 + 48);
            }
        }

        var sizeVerts = new AstraVoxelVertex[262_144];
        var sizeIndices = new int[786_432];
        var sizeCollider = new float[786_432];
        var sizeHeightmap = new float[heightmapSide * heightmapSide];
        var sizeBaseHeightmap = new float[sizeHeightmap.Length];

        // LOD 1: skirt and heightmap, no collider faces.
        Array.Fill(sizeHeightmap, float.NaN);
        bool sizeOkLod1 = AstraVoxelSystem.MeshHeightfieldChunk(
            0, 1, 0, 0, voxelSizeM: 2f, seed: hfDesc.Seed,
            sizeHeights, sizeMaterialIds, sizePackedRgb8,
            extractColliderFaces: false, extractHeightmap: true,
            sizeVerts, sizeIndices, sizeCollider, sizeHeightmap,
            out int sizeV1, out int sizeI1, out int sizeC1);
        Assert(sizeOkLod1, $"Padded side {paddedSide}: managed LOD1 mesh must succeed");
        Assert(sizeV1 > 0 && sizeV1 <= sizeVerts.Length,
            $"Padded side {paddedSide}: LOD1 vertCount must be > 0 and within the buffer, got {sizeV1}");
        Assert(sizeI1 > 0 && sizeI1 % 3 == 0 && sizeI1 <= sizeIndices.Length,
            $"Padded side {paddedSide}: LOD1 indexCount must be > 0, divisible by 3 and within the buffer, got {sizeI1}");
        Assert(sizeC1 == 0, $"Padded side {paddedSide}: LOD1 without collider faces must emit 0 collider floats, got {sizeC1}");
        int sizeWritten = 0;
        foreach (float sample in sizeHeightmap)
        {
            if (float.IsFinite(sample)) sizeWritten++;
        }
        Assert(sizeWritten == heightmapSide * heightmapSide,
            $"Padded side {paddedSide}: all {heightmapSide * heightmapSide} heightmap samples must be written, got {sizeWritten}");
        sizeHeightmap.CopyTo(sizeBaseHeightmap, 0);

        // The mesh must cover the whole chunk, not only the first 16 cells.
        float sizeMaxX = float.MinValue, sizeMaxZ = float.MinValue;
        for (int i = 0; i < sizeV1; i++)
        {
            sizeMaxX = MathF.Max(sizeMaxX, sizeVerts[i].Px);
            sizeMaxZ = MathF.Max(sizeMaxZ, sizeVerts[i].Pz);
        }
        Assert(sizeMaxX >= (cells - 1) * 2f && sizeMaxZ >= (cells - 1) * 2f,
            $"Padded side {paddedSide}: mesh must reach the far edge of the chunk, got maxX={sizeMaxX} maxZ={sizeMaxZ}");

        // LOD 0: collider faces, no skirt.
        bool sizeOkLod0 = AstraVoxelSystem.MeshHeightfieldChunk(
            0, 0, -3, 7, voxelSizeM: 1.5f, seed: hfDesc.Seed,
            sizeHeights, sizeMaterialIds, sizePackedRgb8,
            extractColliderFaces: true, extractHeightmap: false,
            sizeVerts, sizeIndices, sizeCollider, sizeHeightmap,
            out int sizeV0, out int sizeI0, out int sizeC0);
        Assert(sizeOkLod0, $"Padded side {paddedSide}: managed LOD0 mesh must succeed");
        Assert(sizeV0 > 0 && sizeV0 <= sizeVerts.Length,
            $"Padded side {paddedSide}: LOD0 vertCount must be > 0 and within the buffer, got {sizeV0}");
        Assert(sizeI0 > 0 && sizeI0 % 3 == 0 && sizeI0 <= sizeIndices.Length,
            $"Padded side {paddedSide}: LOD0 indexCount must be > 0, divisible by 3 and within the buffer, got {sizeI0}");
        Assert(sizeC0 > 0 && sizeC0 % 9 == 0 && sizeC0 <= sizeCollider.Length,
            $"Padded side {paddedSide}: LOD0 colliderFloatCount must be > 0, divisible by 9 and within the buffer, got {sizeC0}");

        Console.WriteLine(
            $"Heightfield managed fallback, padded side {paddedSide} ({cells} cells per side): " +
            $"LOD1 verts={sizeV1} indices={sizeI1}; LOD0 verts={sizeV0} indices={sizeI0} colliderFloats={sizeC0}; " +
            $"heightmap samples written={sizeWritten}/{heightmapSide * heightmapSide}");

        // A capsule at the centre of the chunk must reach the heightmap: the edit bounds follow the chunk size.
        int centreIndex = (cells / 2) * heightmapSide + cells / 2;
        using (var sizePlanet = new AstraVoxelPlanet(hfDesc))
        {
            float centreWorld = cells * 0.5f * 2f;
            float centreHeight = sizeBaseHeightmap[centreIndex];
            var sizeCapsule = new AstraVoxelCapsuleEditOp
            {
                X1 = centreWorld,
                Y1 = centreHeight + 4f,
                Z1 = centreWorld,
                X2 = centreWorld,
                Y2 = centreHeight + 4f,
                Z2 = centreWorld,
                RadiusM = 8f,
                SmoothnessM = 0.25f,
                BrushProfile = (int)AstraVoxelBrushProfile.Smooth,
                MaterialId = 3,
                Seed = 11,
            };
            int sizeTouchedCount = sizePlanet.ApplyCapsuleEdit(in sizeCapsule, sizeTouched);
            Assert(sizeTouchedCount > 0, $"Padded side {paddedSide}: capsule edit must touch chunks, got {sizeTouchedCount}");

            Array.Fill(sizeHeightmap, float.NaN);
            bool sizeOkEdited = sizePlanet.MeshHeightfieldChunk(
                1, 0, 0, voxelSizeM: 2f, seed: hfDesc.Seed,
                sizeHeights, sizeMaterialIds, sizePackedRgb8,
                extractColliderFaces: false, extractHeightmap: true,
                sizeVerts, sizeIndices, sizeCollider, sizeHeightmap,
                out _, out _, out _);
            Assert(sizeOkEdited, $"Padded side {paddedSide}: managed LOD1 mesh must succeed after capsule edit");
            Assert(sizeBaseHeightmap[centreIndex] - sizeHeightmap[centreIndex] > 2f,
                $"Padded side {paddedSide}: capsule at the chunk centre must lower the heightmap sample there, got {sizeHeightmap[centreIndex]} from {sizeBaseHeightmap[centreIndex]}");
            Assert(sizeHeightmap[0] == sizeBaseHeightmap[0],
                $"Padded side {paddedSide}: heightmap corner far from the capsule must not change, got {sizeHeightmap[0]} from {sizeBaseHeightmap[0]}");
        }

        // Sample arrays must describe one square chunk: same length, a perfect square, 18 to 66 per side.
        bool sizeShortMaterials = AstraVoxelSystem.MeshHeightfieldChunk(
            0, 1, 0, 0, voxelSizeM: 2f, seed: hfDesc.Seed,
            sizeHeights, new byte[sampleCount - 1], sizePackedRgb8,
            false, false, sizeVerts, sizeIndices, sizeCollider, sizeHeightmap,
            out int sizeVShort, out int sizeIShort, out int sizeCShort);
        Assert(!sizeShortMaterials && sizeVShort == 0 && sizeIShort == 0 && sizeCShort == 0,
            $"Padded side {paddedSide}: material ids shorter than heights must be rejected, got {sizeShortMaterials}");
        bool sizeLongColors = AstraVoxelSystem.MeshHeightfieldChunk(
            0, 1, 0, 0, voxelSizeM: 2f, seed: hfDesc.Seed,
            sizeHeights, sizeMaterialIds, new uint[sampleCount + 1],
            false, false, sizeVerts, sizeIndices, sizeCollider, sizeHeightmap,
            out _, out _, out _);
        Assert(!sizeLongColors, $"Padded side {paddedSide}: colours longer than heights must be rejected, got {sizeLongColors}");
        bool sizeNotSquare = AstraVoxelSystem.MeshHeightfieldChunk(
            0, 1, 0, 0, voxelSizeM: 2f, seed: hfDesc.Seed,
            sizeHeights.AsSpan(0, sampleCount - 1), sizeMaterialIds.AsSpan(0, sampleCount - 1), sizePackedRgb8.AsSpan(0, sampleCount - 1),
            false, false, sizeVerts, sizeIndices, sizeCollider, sizeHeightmap,
            out _, out _, out _);
        Assert(!sizeNotSquare, $"Padded side {paddedSide}: a sample count that is not a perfect square must be rejected, got {sizeNotSquare}");
    }

    var sizeSmallHeights = new float[17 * 17];
    var sizeSmallBytes = new byte[17 * 17];
    var sizeSmallColors = new uint[17 * 17];
    Array.Fill(sizeSmallHeights, 10f);
    Assert(!AstraVoxelSystem.MeshHeightfieldChunk(
            0, 1, 0, 0, voxelSizeM: 2f, seed: hfDesc.Seed,
            sizeSmallHeights, sizeSmallBytes, sizeSmallColors,
            false, false, hfVerts, hfIndices, hfCollider, hfHeightmap,
            out _, out _, out _),
        "A padded side of 17 (15 cells) is below the supported range and must be rejected");
    Assert(!AstraVoxelSystem.MeshHeightfieldChunk(
            0, 1, 0, 0, voxelSizeM: 2f, seed: hfDesc.Seed,
            new float[67 * 67], new byte[67 * 67], new uint[67 * 67],
            false, false, hfVerts, hfIndices, hfCollider, hfHeightmap,
            out _, out _, out _),
        "A padded side of 67 (65 cells) is above the supported range and must be rejected");

    // 5. Dynamic Planet Scale SDF & Meshing (15m, 100m, 6371km)
    AstraVoxelSystem.ClearPlanets();
    foreach (double testRadius in new[] { 15.0, 100.0, 6_371_000.0 })
    {
        float amp = testRadius < 500.0 ? (float)(testRadius * 0.1) : 120f;
        float freq = testRadius < 2000.0 ? (3.5f / (float)testRadius) : 0.0007f;
        float voxSize = testRadius <= 25.0 ? 0.5f : 1.0f;
        var scaleDesc = new AstraVoxelPlanetExDesc
        {
            Base = new AstraVoxelPlanetDesc
            {
                CenterX = 0,
                CenterY = 0,
                CenterZ = 0,
                RadiusM = testRadius,
                TerrainAmplitudeM = amp,
                MacroFrequency = freq,
                CaveStrength = 0.75f,
                BaseVoxelSizeM = voxSize,
                ChunkSpan = 16,
                Seed = 4242,
            },
            UniverseSeed = 1UL,
            GalaxyId = 1,
            SysX = 0,
            SysY = 0,
            SysZ = 0,
            PlanetIndex = 0,
            BiomeSeed = 111,
            CaveSeed = 222,
            OverhangStrength = 0.5f,
            SeaLevelOffsetM = 0f,
            Archetype = 0,
        };
        using var sp = new AstraVoxelPlanet(scaleDesc);
        float sCore = sp.EvaluateSdf(0, 0, 0, out _);
        Assert(float.IsFinite(sCore) && sCore < -5f, $"Scale {testRadius}m: core SDF must be solid negative, got {sCore}");

        double farDist = testRadius + Math.Max(20.0, amp * 3.0);
        float sOut = sp.EvaluateSdf(farDist, 0, 0, out _);
        Assert(float.IsFinite(sOut) && sOut > 5f, $"Scale {testRadius}m: outside SDF must be positive air, got {sOut}");

        double chunkM = scaleDesc.Base.ChunkSpan * scaleDesc.Base.BaseVoxelSizeM;
        long cxSurf = (long)Math.Floor(testRadius / chunkM);
        var sVerts = new AstraVoxelVertex[16384];
        var sIndices = new int[65536];
        bool meshed = sp.MeshChunk(0, cxSurf, 0, 0, 0, sVerts, sIndices, out int svc, out int sic);
        Assert(meshed, $"Scale {testRadius}m: MeshChunk failed");
        if (AstraVoxelAbi.IsAvailable)
        {
            Assert(svc > 0 && sic > 0, $"Scale {testRadius}m: expected non-empty native surface mesh at chunk ({cxSurf},0,0), got v={svc}, i={sic}");
        }
    }

    Console.WriteLine("PASS: AstraVoxelTests (3D spherical planet SDF, CarveSphere, RestoreSphere, .avox region save & reload, Ex Biome/Delta, WaterChunks, Heightfield Mesh/Capsule/.acaps/SampleSdfGrid, DynamicPlanetScale)");
}
finally
{
    if (Directory.Exists(tempDir)) Directory.Delete(tempDir, recursive: true);
}
