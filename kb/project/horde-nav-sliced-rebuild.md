---
type: Finding
title: Horde nav keeps steering through rebuilds; rebuilds can be sliced over frames
description: A recenter or obstacle change made every flow channel return no direction until a full Dijkstra rebuild (20 ms at 512 x 512). Now the last field is served while dirty, a recenter shifts it with the grid, and astra_horde_flow_rebuild_channel_sliced spreads the rebuild over calls with an identical result.
tags: [horde_nav, performance, ai]
status: stable
sources:
  - id: review
    title: Engine review, 2026-12-22, finding HN-1.
  - id: test
    title: "[AstraHordeNav] rebuild cases, Linux editor build with tests=yes, 2026-12-22."
generated: { by: claude_code/claude-opus-5-5, at: 2026-12-22T00:00:00Z }
---

# Horde nav keeps steering through rebuilds; rebuilds can be sliced over frames

## Before

`set_cell_cost`, stamps and `recenter` mark every channel dirty;
`sample_direction` returned zero for a dirty channel, so hordes stood still
until the game's next `astra_horde_flow_rebuild_channel`, a full Dijkstra plus
flow pass in one call. All channels shared one heap.[^review] The game rebuilds
one dirty channel per tick (`HordeNavSubsystemBridge.TickPreAnim`), so with
several channels some stood still for several frames.

## Now

- Sampling (direction and integration) serves the last finished field while the
  channel is dirty.
- `recenter` shifts each channel's integration and flow fields by the same cell
  offset as the cost field; new border cells have no direction until rebuilt.
- `astra_horde_flow_rebuild_channel_sliced(handle, channel, goals, count,
  max_cells)` advances a build by about `max_cells` cells (heap pops, then flow
  rows) and returns 1 when the result is served, 0 while running. It writes back
  buffers and copies them in when done, so the pointers from
  `astra_horde_flow_integration_ptr` / `_vectors_ptr` stay valid. The full
  rebuild is the same code with no budget.
- Each channel has its own heap and build buffers.
- Obstacle changes during a sliced build leave the channel dirty after it lands;
  a recenter drops a build in progress.
- `astra_horde_abi_version` stays 1: the managed binding accepts only 1, and the
  new entry point is looked up optionally (`AstraFlowField.RebuildChannelSliced`
  falls back to a full rebuild).

## Evidence

512 x 512 channel through a maze: full rebuild 20.5 ms in one call; sliced at
16384 cells per call, 32 calls, worst 2.0 ms; integration, vectors and reachable
count identical.[^test] After a 6 x 4 cell recenter, three sample points give the
same direction and integration as before the move; on the old code the same
test gets direction 0 and integration `INTEGRATION_MAX`.

## For the game

The game still calls the full `RebuildChannel` once per tick. Switching
`HordeNavSubsystemBridge` to `RebuildChannelSliced` with a budget (for example
16384 cells) would cap the per-frame cost at about 2 ms for a 512 x 512 grid.
That change is in the game repository, not here.
