using System;
using System.Collections.Generic;
using System.Diagnostics;
using Astra.Audio;
using Godot;

namespace Astra.Audio.Tests;

internal static class Program
{
    private static int Main()
    {
        try
        {
            TestInitAndStep();
            TestRuntimeVoxelAndBoxOcclusion();
            TestRuntimeDoorwayVsSealedWall();
            TestVoxelGridDirectEdit();
            TestPlaybackIfHardwareAvailable();
            TestPersistentLoopingVoiceLifecycle();
            TestSoundCueAndDspMcp();
            RunMicrobenchmark();
            Console.WriteLine("ALL ASTRA.AUDIO TESTS PASSED");
            return 0;
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine($"TEST FAILURE: {ex}");
            return 1;
        }
    }

    private static void TestInitAndStep()
    {
        using var engine = new AstraAudioEngine();
        engine.Initialize(new AstraAudioWorldConfig
        {
            WorldName = "TestInit",
            EnablePlayback = false,
            EnableHrtf = false,
        });

        Assert(engine.IsInitialized, "Engine should be initialized");
        engine.UpdateListener(new Vector3(0f, 1.6f, 0f), Vector3.Forward, Vector3.Up);
        engine.Step();
        engine.WaitForRaytracing();

        var stats = engine.GetStats();
        Assert(stats.IsInitialized, "Stats should report initialized");
        Console.WriteLine($"[PASS] TestInitAndStep (ActiveGeo={stats.ActiveGeometryCount})");
    }

    private static void TestRuntimeVoxelAndBoxOcclusion()
    {
        using var engine = new AstraAudioEngine();
        engine.Initialize(new AstraAudioWorldConfig
        {
            WorldName = "TestOcclusion",
            EnablePlayback = false,
        });

        Vector3 listenerPos = new(0f, 1.6f, 0f);
        Vector3 sourcePos = new(10f, 1.6f, 0f);
        engine.UpdateListener(listenerPos, Vector3.Right, Vector3.Up);

        // 1. Open space: unmuffled
        var open = engine.QueryMuffling(sourcePos, waitForRaytrace: true);
        Assert(open.Raytraced, "Open-space probe should be raytraced");
        Assert(open.GainLF > 0.9f && open.GainHF > 0.9f,
            $"Expected unmuffled open space (>0.9), got LF={open.GainLF:F3}, HF={open.GainHF:F3}");

        // 2. Build a sealed 6-sided stone room around sourcePos=(10, 1.6, 0) at runtime (no baking)
        var frontWall = engine.AddBox(new Vector3(6f, 2f, 0f), new Vector3(1.5f, 6f, 8f), Basis.Identity, AstraAudioMaterial.Stone);
        var backWall = engine.AddBox(new Vector3(14f, 2f, 0f), new Vector3(1.5f, 6f, 8f), Basis.Identity, AstraAudioMaterial.Stone);
        var leftWall = engine.AddBox(new Vector3(10f, 2f, -4f), new Vector3(8f, 6f, 1.5f), Basis.Identity, AstraAudioMaterial.Stone);
        var rightWall = engine.AddBox(new Vector3(10f, 2f, 4f), new Vector3(8f, 6f, 1.5f), Basis.Identity, AstraAudioMaterial.Stone);
        var floor = engine.AddBox(new Vector3(10f, -1f, 0f), new Vector3(8f, 1.5f, 8f), Basis.Identity, AstraAudioMaterial.Stone);
        var ceiling = engine.AddBox(new Vector3(10f, 5f, 0f), new Vector3(8f, 1.5f, 8f), Basis.Identity, AstraAudioMaterial.Stone);

        var occluded = engine.QueryMuffling(sourcePos, waitForRaytrace: true);
        Assert(occluded.Raytraced, "Occluded probe should be raytraced");
        Assert(occluded.GainHF < open.GainHF - 0.25f,
            $"Expected significant HF muffling inside sealed stone room, open={open.GainHF:F3}, occluded={occluded.GainHF:F3}");

        // 3. Break/remove front wall dynamically at runtime -> transmission recovers
        Assert(engine.RemoveGeometry(frontWall), "RemoveGeometry should return true");
        var recovered = engine.QueryMuffling(sourcePos, waitForRaytrace: true);
        Assert(recovered.Raytraced, "Recovered probe should be raytraced");
        Assert(recovered.GainHF > occluded.GainHF + 0.25f,
            $"Expected recovered HF after breaking front wall, occluded={occluded.GainHF:F3}, recovered={recovered.GainHF:F3}");

        engine.RemoveGeometry(backWall);
        engine.RemoveGeometry(leftWall);
        engine.RemoveGeometry(rightWall);
        engine.RemoveGeometry(floor);
        engine.RemoveGeometry(ceiling);

        Console.WriteLine(
            $"[PASS] TestRuntimeVoxelAndBoxOcclusion (openHF={open.GainHF:F3}, roomHF={occluded.GainHF:F3}, brokenWallHF={recovered.GainHF:F3})");
    }

    private static void TestRuntimeDoorwayVsSealedWall()
    {
        using var engine = new AstraAudioEngine();
        engine.Initialize(new AstraAudioWorldConfig
        {
            WorldName = "TestDoorway",
            EnablePlayback = false,
        });

        Vector3 listenerPos = new(0f, 1.6f, 0f);
        Vector3 sourcePos = new(8f, 1.6f, 1.5f);
        engine.UpdateListener(listenerPos, Vector3.Right, Vector3.Up);

        // Sealed concrete room around sourcePos
        var backWall = engine.AddBox(new Vector3(12f, 2f, 0f), new Vector3(1f, 6f, 10f), Basis.Identity, AstraAudioMaterial.Concrete);
        var sideL = engine.AddBox(new Vector3(8f, 2f, -5f), new Vector3(8f, 6f, 1f), Basis.Identity, AstraAudioMaterial.Concrete);
        var sideR = engine.AddBox(new Vector3(8f, 2f, 5f), new Vector3(8f, 6f, 1f), Basis.Identity, AstraAudioMaterial.Concrete);
        var floor = engine.AddBox(new Vector3(8f, -1f, 0f), new Vector3(8f, 1f, 10f), Basis.Identity, AstraAudioMaterial.Concrete);
        var ceiling = engine.AddBox(new Vector3(8f, 5f, 0f), new Vector3(8f, 1f, 10f), Basis.Identity, AstraAudioMaterial.Concrete);

        var sealedWall = engine.AddBox(new Vector3(4f, 2f, 0f), new Vector3(1f, 6f, 10f), Basis.Identity, AstraAudioMaterial.Concrete);
        var sealedMuffle = engine.QueryMuffling(sourcePos, waitForRaytrace: true);
        engine.RemoveGeometry(sealedWall);

        // Same front wall split into left & right pillars leaving a 3m doorway around z = 0
        var leftPillar = engine.AddBox(new Vector3(4f, 2f, -3.5f), new Vector3(1f, 6f, 3.5f), Basis.Identity, AstraAudioMaterial.Concrete);
        var rightPillar = engine.AddBox(new Vector3(4f, 2f, 3.5f), new Vector3(1f, 6f, 3.5f), Basis.Identity, AstraAudioMaterial.Concrete);
        var doorwayMuffle = engine.QueryMuffling(sourcePos, waitForRaytrace: true);

        Assert(doorwayMuffle.Raytraced && sealedMuffle.Raytraced, "Both doorway and sealed probes should be raytraced");
        Assert(doorwayMuffle.GainHF > sealedMuffle.GainHF || doorwayMuffle.GainLF > sealedMuffle.GainLF,
            $"Expected doorway to transmit more sound than sealed wall: doorway=({doorwayMuffle.GainLF:F3},{doorwayMuffle.GainHF:F3}) vs sealed=({sealedMuffle.GainLF:F3},{sealedMuffle.GainHF:F3})");

        engine.RemoveGeometry(leftPillar);
        engine.RemoveGeometry(rightPillar);
        engine.RemoveGeometry(backWall);
        engine.RemoveGeometry(sideL);
        engine.RemoveGeometry(sideR);
        engine.RemoveGeometry(floor);
        engine.RemoveGeometry(ceiling);
        Console.WriteLine(
            $"[PASS] TestRuntimeDoorwayVsSealedWall (sealed={sealedMuffle.GainLF:F3}/{sealedMuffle.GainHF:F3}, doorway={doorwayMuffle.GainLF:F3}/{doorwayMuffle.GainHF:F3})");
    }

    private static void TestVoxelGridDirectEdit()
    {
        using var engine = new AstraAudioEngine();
        engine.Initialize(new AstraAudioWorldConfig
        {
            WorldName = "TestVoxelGrid",
            EnablePlayback = false,
        });

        engine.UpdateListener(new Vector3(3.0f, 6.5f, 6.5f), Vector3.Right, Vector3.Up);

        // 12x12x12 1m voxel chunk with corner at origin (0,0,0) -> covers [0..12]^3
        // Build a sealed concrete room in x in [5..11], y in [3..9], z in [3..9] with a 2-voxel front wall (x=5..6)
        var chunk = engine.AddVoxelGrid(12, 12, 12, 1.0f, Transform3D.Identity, (x, y, z) =>
        {
            if (x >= 5 && x <= 11 && y >= 3 && y <= 9 && z >= 3 && z <= 9)
            {
                if (x == 5 || x == 6 || x == 11 || y == 3 || y == 9 || z == 3 || z == 9)
                    return AstraAudioMaterial.Concrete;
            }
            return AstraAudioMaterial.Air;
        });
        Assert(chunk.IsValid, "Voxel grid handle should be valid");

        Vector3 roomSource = new(8.5f, 6.5f, 6.5f);
        var walled = engine.QueryMuffling(roomSource, waitForRaytrace: true);

        // Carve a 3x3 window through the x=5..6 concrete wall right between listener and source
        for (int x = 5; x <= 6; x++)
        {
            for (int y = 5; y <= 7; y++)
            {
                for (int z = 5; z <= 7; z++)
                {
                    bool commit = (x == 6 && y == 7 && z == 7);
                    Assert(engine.SetVoxel(chunk, x, y, z, AstraAudioMaterial.Air, commitImmediately: commit), "SetVoxel failed");
                }
            }
        }

        var carved = engine.QueryMuffling(roomSource, waitForRaytrace: true);
        Assert(carved.GainHF > walled.GainHF + 0.25f,
            $"Expected carving voxel window to restore HF: walled={walled.GainHF:F3}, carved={carved.GainHF:F3}");

        engine.RemoveGeometry(chunk);
        Console.WriteLine($"[PASS] TestVoxelGridDirectEdit (walledHF={walled.GainHF:F3}, carvedHF={carved.GainHF:F3})");
    }

    private static void TestPlaybackIfHardwareAvailable()
    {
        using var engine = new AstraAudioEngine();
        engine.Initialize(new AstraAudioWorldConfig
        {
            WorldName = "TestPlayback",
            EnablePlayback = true,
            EnableHrtf = true,
        });

        engine.UpdateListener(Vector3.Zero, Vector3.Forward, Vector3.Up);

        if (engine.IsPlaybackActive)
        {
            short[] tone = new short[4800]; // 0.1s @ 48 kHz
            for (int i = 0; i < tone.Length; i++)
                tone[i] = (short)(MathF.Sin(i * 0.05f) * 4000f);

            bool played = engine.PlayOneShotPcm(tone, 48000, new Vector3(3f, 0f, -2f), volumeDb: -24f);
            Assert(played, "PlayOneShotPcm should succeed when playback backend is active");
            engine.Step();
            engine.WaitForRaytracing();
            Console.WriteLine($"[PASS] TestPlaybackIfHardwareAvailable (HRTF={engine.HrtfEnabled}, Plays={engine.GetStats().TotalPlays})");
        }
        else
        {
            Console.WriteLine("[PASS] TestPlaybackIfHardwareAvailable (no audio device available; graceful fallback verified)");
        }
    }

    private static void TestPersistentLoopingVoiceLifecycle()
    {
        using var engine = new AstraAudioEngine();
        engine.Initialize(new AstraAudioWorldConfig
        {
            WorldName = "TestPersistentVoice",
            EnablePlayback = true,
            EnableHrtf = true,
        });

        engine.UpdateListener(Vector3.Zero, Vector3.Forward, Vector3.Up);
        if (!engine.IsPlaybackActive)
        {
            Console.WriteLine("[PASS] TestPersistentLoopingVoiceLifecycle (no audio device available; skipped playback)");
            return;
        }

        short[] tone = new short[9600]; // 0.2s @ 48 kHz
        for (int i = 0; i < tone.Length; i++)
            tone[i] = (short)(MathF.Sin(i * 0.04f) * 3000f);

        var voice = engine.CreateVoicePcm(tone, 48000, new Vector3(4f, 0f, 0f), looping: true, volumeDb: -24f);
        Assert(voice.IsValid, "CreateVoicePcm should return valid handle");
        Assert(!engine.IsVoicePlaying(voice), "New voice should not auto-play");
        Assert(engine.PlayVoice(voice), "PlayVoice should succeed");
        Assert(engine.IsVoicePlaying(voice), "Voice should report playing");

        Assert(engine.UpdateVoice(voice, new Vector3(6f, 1f, -2f), -20f, 1.05f, 40f), "UpdateVoice should succeed");
        engine.Step();
        engine.WaitForRaytracing();
        Assert(engine.IsVoicePlaying(voice), "Looping voice should still be playing after Step");

        Assert(engine.StopVoice(voice), "StopVoice should succeed");
        Assert(!engine.IsVoicePlaying(voice), "Stopped voice should not report playing");
        Assert(engine.DestroyVoice(voice), "DestroyVoice should succeed");
        Assert(engine.GetStats().ActiveSourceCount == 0, "ActiveSourceCount should be 0 after DestroyVoice");
        Console.WriteLine("[PASS] TestPersistentLoopingVoiceLifecycle");
    }

    private static void TestSoundCueAndDspMcp()
    {
        string json = "{\"nodes\":[{\"id\":\"n_out\",\"type\":\"Output\",\"x\":400,\"y\":200,\"data\":{}},{\"id\":\"n_dsp\",\"type\":\"DspSynth\",\"x\":100,\"y\":200,\"data\":{\"weaponClass\":2}}],\"connections\":[{\"fromNode\":\"n_dsp\",\"fromPin\":\"out\",\"toNode\":\"n_out\",\"toPin\":\"in0\"}]}";
        var inspected = AstraSoundCueCompiler.InspectGraph(json);
        Assert(inspected["nodeCount"]?.GetValue<int>() == 2, "InspectGraph should count 2 nodes");
        Assert(inspected["connectionCount"]?.GetValue<int>() == 1, "InspectGraph should count 1 connection");

        var reg = new Astra.Mcp.AstraMcpToolRegistry();
        var tasks = new Astra.Mcp.AstraMcpTaskManager();
        AstraSoundCueMcp.Register(reg);
        AstraDspMcp.Register(reg, tasks);
        Assert(reg.TryGetOperation("soundcue_edit_graph", out _), "soundcue_edit_graph registered");
        Assert(reg.TryGetOperation("soundcue_save", out var saveOp) && saveOp.RequiresApproval, "soundcue_save requires MRTR approval");
        Assert(reg.TryGetOperation("dsp_get_telemetry", out _), "dsp_get_telemetry registered");
        Assert(reg.TryGetOperation("dsp_export_wav_task", out var wavOp) && wavOp.RequiresApproval, "dsp_export_wav_task requires MRTR approval");
        Console.WriteLine("[PASS] TestSoundCueAndDspMcp");
    }

    private static void RunMicrobenchmark()
    {
        using var engine = new AstraAudioEngine();
        engine.Initialize(new AstraAudioWorldConfig
        {
            WorldName = "Benchmark",
            EnablePlayback = false,
        });

        // Build a synthetic 16x16 surface mesh (512 triangles) simulating a greedy-meshed voxel chunk
        var verts = new List<Vector3>(16 * 16 * 6);
        for (int x = 0; x < 16; x++)
        {
            for (int z = 0; z < 16; z++)
            {
                Vector3 v00 = new(x, 0f, z);
                Vector3 v10 = new(x + 1, 0f, z);
                Vector3 v01 = new(x, 0f, z + 1);
                Vector3 v11 = new(x + 1, 0f, z + 1);
                verts.Add(v00); verts.Add(v01); verts.Add(v10);
                verts.Add(v10); verts.Add(v01); verts.Add(v11);
            }
        }
        ReadOnlySpan<Vector3> span = verts.ToArray();

        long tAdd0 = Stopwatch.GetTimestamp();
        const int chunkIterations = 50;
        var handles = new AstraAudioGeometryHandle[chunkIterations];
        for (int i = 0; i < chunkIterations; i++)
        {
            handles[i] = engine.AddVoxelChunkMesh(span, new Transform3D(Basis.Identity, new Vector3(i * 16f, 0f, 0f)), AstraAudioMaterial.Stone);
        }
        double addChunkUs = (Stopwatch.GetTimestamp() - tAdd0) * 1_000_000.0 / Stopwatch.Frequency / chunkIterations;

        long tRem0 = Stopwatch.GetTimestamp();
        for (int i = 0; i < chunkIterations; i++)
            engine.RemoveGeometry(handles[i]);
        double removeChunkUs = (Stopwatch.GetTimestamp() - tRem0) * 1_000_000.0 / Stopwatch.Frequency / chunkIterations;

        // Add one persistent chunk and benchmark 100 Step() frames
        engine.AddVoxelChunkMesh(span, Transform3D.Identity, AstraAudioMaterial.Stone);
        engine.UpdateListener(new Vector3(8f, 2f, 8f), Vector3.Forward, Vector3.Up);
        engine.Step();
        engine.WaitForRaytracing();

        long tStep0 = Stopwatch.GetTimestamp();
        const int stepIterations = 100;
        for (int i = 0; i < stepIterations; i++)
        {
            engine.UpdateListener(new Vector3(8f + (i % 10) * 0.1f, 2f, 8f), Vector3.Forward, Vector3.Up);
            engine.Step();
            engine.WaitForRaytracing();
        }
        double stepAndWaitUs = (Stopwatch.GetTimestamp() - tStep0) * 1_000_000.0 / Stopwatch.Frequency / stepIterations;

        Console.WriteLine($"[BENCH] AddVoxelChunkMesh (512 tris): {addChunkUs:F1} us/chunk");
        Console.WriteLine($"[BENCH] RemoveGeometry (512 tris):    {removeChunkUs:F1} us/chunk");
        Console.WriteLine($"[BENCH] Step+Wait (listener raytrace): {stepAndWaitUs:F1} us/tick");
    }

    private static void Assert(bool condition, string message)
    {
        if (!condition)
            throw new InvalidOperationException(message);
    }
}
