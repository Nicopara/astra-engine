---
type: Finding
title: Particle render sync follows the live count and skips hidden emitters
description: astra_particles built and uploaded a max_particles x 16 float MultiMesh buffer for every emitter every frame, hidden ones included. Now the MultiMesh grows to the high-water count, the buffer persists, hidden emitters are zeroed once and skipped, paused ones re-upload only on change.
tags: [particles, rendering, performance]
status: stable
sources:
  - id: review
    title: Engine review, 2026-12-22, finding P-1.
  - id: test
    title: "[AstraParticles] Render sync: sized to the live count, skipped while hidden", Linux editor build with tests=yes, 2026-12-22.
generated: { by: claude_code/claude-opus-5-5, at: 2026-12-22T00:00:00Z }
---

# Particle render sync follows the live count and skips hidden emitters

## Before

Every step, `_stage_sync_render` ran for every emitter: a new
`PackedFloat32Array` of `max_particles * 16` floats (64 B per instance; 6.4 MB
for a 100k emitter), copied and uploaded whole although only the live
particles were written. Culled, inactive, muted and paused emitters paid the
same.[^review] It also asked the RenderingServer for the instance count each
frame, which waits for the render thread when rendering is threaded.

## Now

- The MultiMesh starts at 0 instances and grows to the next power of two of
  the live count (at least 64, at most `max_particles`), never shrinking. The
  emitter tracks its allocation itself.
- The buffer is a member, written for the live particles only; instances the
  previous frame wrote past the live count are zeroed, as a new buffer would be.
- Hidden (inactive, muted, left out by solo, culled by distance): visible
  instances set to 0 once, ribbon hidden, nothing built or uploaded until the
  emitter shows again.
- Paused: still drawn from the last upload; synced again only after a burst,
  a clear or a new descriptor.

The test runner's dummy renderer stores no MultiMesh data, so the test checks
what the emitter records (allocation, instances written, hidden flag).[^test]
The frame-time gain in the game was not measured here.

## Not changed

The upload is still the whole allocation, which can be up to twice the live
count. A partial `RD::buffer_update` would remove that; it wasn't needed for
this fix. The ribbon path still rebuilds its mesh each frame.
