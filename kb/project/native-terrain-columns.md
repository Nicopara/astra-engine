---
type: Finding
title: Native terrain column generation matches the managed sampler bit for bit at about 1.8x less CPU
description: astra_voxel_generate_terrain_columns ports a game's procedural terrain column sampler to C++. All golden digests and 42,568 chunks compared in play are bit-identical; generation CPU per chunk fell from 363-389 us to 206-209 us, while streaming throughput, garbage and frame times did not change measurably.
tags: [astra_voxel, terrain, abi, determinism, game, perf]
status: stable
sources:
  - id: golden
    title: Golden digests computed by running the game's compiled C# sampler (its terrain assembly loaded in a small console tool), 11 bodies x 8 grids, FNV-1a 64 over heights, material ids and colors, 2026-12-23.
  - id: play
    title: Scripted play session, 260 s per run, game binary built from engine 46d64b74bf, same game assemblies, isolated HOME per run, runs C#/native/native/C#, load average 3.8-8.2, RX 6800 / RADV, 2026-12-23.
generated: { by: claude_code/claude-opus-5-5, at: 2026-12-23T02:15:00+01:00 }
---

# What moved

The game's chunk worker filled every 34 x 34 padded column grid by calling a
managed sampler delegate per column: value-noise fBm, ridged fBm, pond bowls
with rim heights, a sea clamp, then per-archetype surface shading.
`astra_voxel_generate_terrain_columns` (in `modules/astra_voxel/astra_voxel_terrain.cpp`)
does the whole grid in one call into caller-owned buffers. It keeps no state
between calls (pond cells and rim heights are memoized per call), so it is
reentrant and allocates nothing managed. Authored terrain stamps are managed
callbacks and are not ported; the game falls back to the managed sampler when any
are registered.

# Bit-identical, and why it can be

* Golden tests: 88 grids (archetypes 0-8, extreme amplitude and frequency,
  ponds, mountains, ocean, a grid 10,000 km out, fractional steps) match the
  digests from the compiled C# code; 4 threads at once also match.
* In play, a verify mode ran both paths on every chunk: 42,568 chunks, 0 differing.
* Rules that made it exact on Linux x86-64 (GCC, glibc):
  * Keep every C# type promotion: `long + float` is float, `float * float * double`
    multiplies the floats first.
  * No FMA contraction (`-ffp-contract=off`, plus a pragma in the file).
  * `MathF.Pow/Sin/Cos` are the C library's `powf/sinf/cosf` on Linux .NET,
    so calling them gives the same bits. `MathF.Round` is half to even: `nearbyint`.
  * C# unchecked integer wraparound becomes unsigned arithmetic in C++.
* Not checked: Windows. MSVC's CRT `powf`/`sinf` may round differently from the
  .NET runtime there; run the golden test on a Windows build before relying on it.

# Measured

| | C# sampler | native |
| --- | --- | --- |
| Engine microbenchmark, per padded LOD 0 chunk | 192-224 us | 115-148 us |
| In play, CPU per chunk (Stopwatch around the call) | 363, 389 us | 209, 206 us |
| In play, generation CPU per second (worker threads) | 107, 115 ms | 61, 61 ms |
| Chunks generated per second | 295, 296 | 294, 295 |
| Flying: wanted chunks uploaded (mean) | 0.998, 0.997 | 0.997, 0.996 |
| Managed allocation | 4.4, 4.2 MB/s | 4.3, 4.4 MB/s |
| Frame p99 | 15.1, 29.4 ms | 15.9, 16.2 ms |

* Generation runs on the terrain job workers, never on the main thread, so
  the saving is about 50 ms of worker CPU per second (5% of one core), not frame time.
* Streaming is not generation-bound: chunks per second and fill are the same.
  Worst frames (62-148 ms) and frames over 33 ms vary from run to run with either path.
* An earlier estimate put column sampling at 12% of process CPU. That figure also
  counted grass sampling (`SampleRange`, 6.2%), which calls the same sampler but
  does not go through chunk generation. Chunk generation alone was 3.4%.
