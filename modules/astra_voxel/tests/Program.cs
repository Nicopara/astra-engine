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

    Console.WriteLine("PASS: AstraVoxelTests (3D spherical planet SDF, CarveSphere, .avox region save & reload, Ex Biome/Delta, WaterChunks)");
}
finally
{
    if (Directory.Exists(tempDir)) Directory.Delete(tempDir, recursive: true);
}
