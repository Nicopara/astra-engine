---
type: Finding
title: Terrain chunk meshing in play is already native and nearly garbage-free
description: A planned port of a game's C# terrain meshers into astra_voxel was stopped after profiling; every LOD chunk in play already meshes through astra_voxel_mesh_heightfield_chunk, the C# meshers never run, and chunk meshing makes about 0.1 of 4.4 MB/s of managed garbage.
tags: [astra_voxel, meshing, gc, profiling, game]
status: stable
sources:
  - id: trace
    title: dotnet-trace gc-verbose (allocation ticks with stacks), 130 s of a scripted play session, installed game binary built from 5d199774ee, game main 8bb1a59, RX 6800 / RADV, 2026-12-23. Aggregated by type and by first game frame with a small TraceEvent tool.
  - id: perf
    title: perf record -F 499 -g on the whole process, 120 s of the same scripted session, JIT frames resolved from the runtime's perf map (DOTNET_PerfMapEnabled=1), 169,078 samples, 2026-12-23.
generated: { by: claude_code/claude-opus-5-5, at: 2026-12-23T01:00:00+01:00 }
---

# What was planned

Move the game's chunk meshers (a C# Surface Nets mesher for LOD chunks, plus
the Surface Nets and dual contouring meshers of its edit-driven voxel
terrain) into `astra_voxel` as `astra_voxel_mesh_*` exports, so chunk
meshing makes no managed garbage.

# What the game actually runs

* The LOD chunk path calls the existing native
  `astra_voxel_mesh_heightfield_chunk` first. It is a C++ port of the same
  Surface Nets (overhang noise, bilinear height anchoring, skirts) and
  refuses only malformed input. The C# Surface Nets body is a fallback for
  a missing native library (tests outside the engine) or a clipped buffer.
* perf, 120 s of scripted play: `astra_voxel_mesh_heightfield_chunk` is
  6.5% of all process samples. The C# mesher's inner functions
  (`SampleSdfGradient`, `EmitOrientedQuad`, `ValueNoise3D`, `Hash3`, the
  skirt and water builders) and the edit-driven meshers have **0**
  samples.[^perf] Column generation (managed `GenerateChunk` and its
  samplers, about 12%) costs more than meshing. About 18% is the job
  scheduler's lock waits and `sched_yield`.
* Allocation ticks, 130 s: 4.48 MB/s in total. The whole meshing job
  (mesher, copies, collider cooking) is 0.11 MB/s, and 0.10 MB/s of that is
  the `BuiltChunkMesh` result object itself, which a native mesher would
  not remove.[^trace] The vertex, index and collider arrays are pooled
  (a warm mesh allocates under 1 KB, pinned by the game's own test).

# Where the remaining garbage is

Each under 0.5 MB/s: Godot wrapper tracking (`WeakReference` and
`Disposer` nodes for every new Godot object or collection wrapper, about
0.9 MB/s together, partly from the mesh upload and collision creation),
tree impostor sample arrays (0.26), SQLite column cache reads (0.3), GZip
column compression (0.19), new `ChunkColumnData` while its pool grows
(0.15), and the measuring probe itself (0.37, absent in real play).

# Rule

Profile which code path runs before porting it: here the work had already
been done in an earlier round, and the brief's premise came from an older
trace. See [Mistake: fix before locating the cost](/mistakes/fix-before-locating-the-cost.md).

[^perf]: perf
[^trace]: trace
