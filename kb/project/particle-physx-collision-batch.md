---
type: Finding
title: Particle PhysX collision casts one ray batch per step, from the stepping thread
description: astra_particles collision rays had no static or dynamic flag (never hit) and were cast one per particle from worker threads, which can block forever without a physics thread. Now one batch per step from step()'s thread, with both flags.
tags: [particles, physx, threading, performance]
status: stable
sources:
  - id: review
    title: Engine review, 2026-12-22, findings A-1 (threading) and A-2 (ray flags).
  - id: test
    title: "[AstraParticles] PhysX collision rays hit, cast in one batch per step", Linux editor build with tests=yes, 2026-12-22.
generated: { by: claude_code/claude-opus-5-5, at: 2026-12-22T00:00:00Z }
---

# Particle PhysX collision casts one ray batch per step

## Before

- `AstraRayQuery` was built with `flags = 0`. The ABI tests static bodies
  only with `INCLUDE_HEIGHTFIELDS` or `INCLUDE_SDF_VOLUMES` and moving ones
  only with `INCLUDE_DYNAMIC_BODIES`, so no particle ever hit anything.[^review]
- Each moving particle made its own `astra_physx_raycast_batch` call, from
  the WorkerThreadPool whenever the world had more than one emitter. Off the
  physics server thread, each call is a queued command plus a wait. Without a
  physics thread, the queue runs only when the main thread calls the physics
  server, and the main thread was waiting for those workers: a deadlock as soon
  as the rays were reached.

## Now

- The simulation stage (worker threads or not) only moves the particles of an
  emitter with `ASTRA_BEHAVIOR_COLLIDE_PHYSX` and marks it pending.
- `step()` gathers the rays of every pending emitter into one array and makes
  one call from its own thread, then applies hits, plane and curves per emitter,
  walking particles from the last so swap-removal stays valid.
- Rays set `ASTRA_RAY_INCLUDE_HEIGHTFIELDS | ASTRA_RAY_INCLUDE_DYNAMIC_BODIES`;
  the flag constants are now public in `astra_physx_abi.h`.
- The test drops particles onto a static PhysX floor through the serial path,
  the per-emitter worker path and the block path, and checks every particle
  hits, none falls through and each step makes one call.[^test]

## Cost that remains

`step()` on the main thread with physics on its own thread, outside physics
process, still waits once per step for the physics thread to reach the query
(behind the step in progress). Not measured. Calling `step()` from
`_physics_process`, where the main thread may touch the scene, makes the call
direct.
