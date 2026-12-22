---
type: Finding
title: astra_voxel meshes without the global lock; capsule and box edits are chunk-indexed
description: Chunk meshing, grass scatter and SDF grid sampling copy what they read under g_voxel_mutex and run without it; saves write files outside it. Capsule and box edits are indexed by level-0 chunk like sphere edits, so mesh cost no longer grows with every tunnel ever dug.
tags: [voxel, threading, performance]
status: stable
sources:
  - id: review
    title: Engine review, 2026-12-22, findings V-1 and V-2.
  - id: test
    title: "[AstraVoxel] locking cases, Linux editor build with tests=yes, 2026-12-22, run on the old and the new astra_voxel_abi.cpp."
generated: { by: claude_code/claude-opus-5-5, at: 2026-12-22T00:00:00Z }
---

# astra_voxel meshes without the global lock; capsule and box edits are chunk-indexed

## Before

`astra_voxel_mesh_chunk`, `scatter_chunk_grass`, `sample_sdf_grid` and
`save_region` held the one global `g_voxel_mutex` for their whole run (file
writes included), so chunk meshes ran one at a time and any main-thread call
(`evaluate_sdf`, `apply_*_edit`) waited behind them. Every SDF sample walked
every capsule and box edit ever made.[^review]

## Now

- `snapshot_planet_region` copies, under the lock, the planet's descriptors and
  the edits whose chunk range overlaps the level-0 chunks of the sampled box,
  re-indexed for those chunks in their original order. For any point in the box
  the copy applies exactly the edits the planet would, so results are the same.
  The mesher pads the box by 3 voxels (gradients reach 0.35 voxel, cavity AO
  2.25 voxels); grass by 2.
- `sample_sdf_grid`'s height-field path has no index and applies every edit, so
  it copies them all; the planet path copies the box's region.
- `save_region` copies under the lock and writes without it; a separate mutex
  keeps two saves from writing the same files at once.
- Capsule and box edits have `chunk_capsule_indices` / `chunk_box_indices`
  (built on apply and on load). Pads: capsule radius x 1.15 (fracture noise is
  up to 14 %) + smoothness + a quarter chunk; box half-diagonal (any yaw) +
  smoothness + a quarter chunk.
- Same rule as sphere edits: an edit is skipped for samples outside its padded
  chunks. Its smooth max/min is exact there except deep inside solid or far in
  air (both signs kept), so meshes don't change.

## Evidence

One test, run on the old and the new code:[^test]

| | old | new |
| --- | --- | --- |
| Chunk mesh, 2 edits | 1.00 ms | 1.13 ms |
| Same chunk, plus 2500 edits 300 m away | 182.8 ms | 1.12 ms |
| `evaluate_sdf` + an edit while another thread meshes, p95 | 2.69 ms | 0.002 ms |

The mesh with 2500 far edits is byte-identical to the one with only the 2 near
edits (surface nets and QEF), and the SDF matches point by point within 3 m of
the surface; the old code gives the same identity, so the index changes no
output.

## Left

`mesh_water_chunk`, `load_region` and the water cell calls still run under the
lock (they are short or load-time). The touched-chunk lists `apply_box_edit`
and `apply_capsule_edit` return use the old, smaller pads (no yaw diagonal, no
fracture margin); that is unchanged.
