---
type: Finding
title: Dec 10 perf audit, per-frame allocations fixed
description: Status of each Dec 10 static audit finding and what changed - uniform bus exact-size hand-off and O(1) dedupe, ballistics buffer reuse and static keys, a Dictionary-free camera stack API, an in-place ribbon surface, persistent fluid MultiMesh buffers.
tags: [performance, astra_core, particles, physx, audit]
status: stable
sources:
  - id: audit
    title: docs/astra_engine_perf_audit.md (static pass, 2026-12-10) and the engine review re-check of 2026-12-22.
  - id: test
    title: "[AstraCore] and [AstraParticles] test cases, Linux editor build with tests=yes, 2026-12-22."
generated: { by: claude_code/claude-opus-5-5, at: 2026-12-22T00:00:00Z }
---

# Dec 10 perf audit, per-frame allocations fixed

Re-checked against HEAD on 2026-12-22.[^audit] The particle MultiMesh finding was
already fixed ([particle render sync](/project/particle-render-sync.md)).

| Finding | Now |
| --- | --- |
| Particle MultiMesh buffer per frame | Fixed earlier (high-water allocation, persistent buffer). |
| Ribbon `mesh_clear` + `mesh_add_surface_from_arrays` per frame | The surface is built once for a power of two of particles with `ARRAY_FLAG_USE_DYNAMIC_UPDATE` and updated with `mesh_surface_update_vertex_region` / `_attribute_region` from persistent byte buffers. Rebuilt only when the trail outgrows it. Unused vertices collapse onto the last point; the trail bounds go in as the mesh's custom AABB. |
| `AstraGpuUniformBus::flush_multimesh_buffer` copy | A buffer already the allocation's size is handed over as it is (copy-on-write, no float copy). A larger one is still cut with one copy. |
| Uniform bus quadratic dedupe | `HashMap<StringName, uint32_t>` slot index, cleared in `begin_frame`. Order of first queue and last value kept. |
| Ballistics pool-sized buffer per step | Member buffer, resized only when the pool size changes; the tail the last step drew is zeroed. |
| Ballistics Dictionary per impact | Still a Dictionary (it is the bound API), but the eight keys are static `String`s, so no key allocation per impact. The `TypedArray` on the early-out is unchanged: returning a shared empty array would let callers mutate it. |
| Camera stack Dictionary per frame | `advance(delta)` plus `get_local_position/get_rotation/get_fov/get_clip` give the same pose with no Dictionary; `step()` keeps its Dictionary with static keys. |
| Fluid MultiMesh buffer per update (vendored godot_physx) | Sphere and foam buffers are members, resized only when the count changes. |

## Evidence

Tests:[^test] the uniform bus keeps one slot per name and the last value; the
ballistics buffer is resized once over 11 steps and once more when the pool
grows; `advance` and the getters match `step()`'s Dictionary after 30 steps;
the ribbon surface is built once over 11 frames, rebuilt once when 20 -> 50
particles outgrow 32, and its first vertex matches what the old rebuild wrote.
The dummy renderer stores no mesh data, so the GPU-side ribbon was checked by
stride and contents of the emitter's byte buffers, not by a render. Frame time
was not measured for these: they remove allocations, not a measured spike.
