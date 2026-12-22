---
type: Success
title: Profiled which code path runs before porting it to native code
description: An allocation trace with stacks plus a perf run with the runtime's perf map showed in one bench slot that the code to be ported never ran in play; the port was stopped before any code was written.
tags: [success, profiling, gc, dotnet, perf]
status: stable
generated: { by: claude_code/claude-opus-5-5, at: 2026-12-23T01:00:00+01:00 }
---

# What

Before porting a game's C# terrain meshers to `astra_voxel`, one scripted
play session was traced twice:

* `dotnet-trace collect --profile gc-verbose` attached after load: the
  allocation ticks carry stacks. A small TraceEvent program
  (`TraceLog.CreateFromEventPipeDataFile`, then `GCAllocationTickTraceData`
  with `CallStack()`) sums the bytes by type, by the first frame outside
  `System.`/`Godot.`, and inclusively by any frame name.
* `perf record -g -p <pid>` with `DOTNET_PerfMapEnabled=1`: the JIT frames
  resolve from `/tmp/perf-<pid>.map`. `perf report` with the 2 GB separate
  debug symbols is fast only with `--no-inline`; without it, one report
  ran for over 15 minutes.

Together they showed that the native mesher already ran every chunk and
that the C# meshers had no samples. See
[the finding](/project/terrain-meshing-in-play.md).

# Reuse

For any "move X to native to cut garbage or CPU" task: first confirm that X
runs in the target scenario, and what share of the garbage and CPU it has.
