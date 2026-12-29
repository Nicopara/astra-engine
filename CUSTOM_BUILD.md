# Ad Astra Engine: upstream context and sync state

AGENTS.md asks for this file: the upstream context for the fork, and a sync state log that gets a row after every sync. Build steps are in [ASTRA_BUILD.md](ASTRA_BUILD.md).

## Upstream sources

| Source | Local remote / folder | Branch or tag | Notes |
| --- | --- | --- | --- |
| Diginaat/godot | `diginaat-upstream` (push locked to `no_push`), `diginaat-local` = `E:/godot-dev/diginaat` | `module/osc-gi` | OSC-GI, XeSS, FSR3, NVIDIA PT/DLSS. Local clone head `04212e1898` (2026-11-30) when this file was written. |
| uno1982/godot | `uno-local` = `E:/godot-dev/uno` (or fetched into `refs/remotes/uno-sync/*` on Linux) | tag `4.8-physx-0.6.0-beta` | Only `modules/godot_physx/` is taken. Never merge whole upstream trees into Astra. The local clone stays stock. |
| Godot upstream | merged through Astra history | 4.8 | Engine-level merges only. |

## Sync state log

One row per sync, added in the same commit as the sync.

| Date | Source | What changed | Astra commit | Verification |
| --- | --- | --- | --- | --- |
| 2026-10-07 | uno `godot_physx` | Module adapted to Godot 4.8 master | `63ea6da992` | not recorded |
| 2026-10-08 | uno `godot_physx` | Updated to physx module `5681d7519a` | `be69ff39db` | not recorded |
| 2026-10-31 | uno `godot_physx` | Updated to physx module `97bd583c28` | `04653f28ba` | not recorded |
| 2026-11-07 | uno `godot_physx` | Updated to physx module `92da57bda8` | `d55e32b399` | not recorded |
| 2026-11-16 | uno `godot_physx` | Updated to physx module `847b2ca459` | `ed6cd4a3e2` | not recorded |
| 2026-11-24 | uno `godot_physx` | Updated to physx module `aaafe7ed42` | `ca9be074b1` | not recorded |
| 2026-11-24 | Godot upstream | Merge of Godot master `94fc09c62d` | `50e5f5c491` | not recorded |
| 2026-12-04 | uno `godot_physx` | Ported `4.7-physx-0.3.0-beta` onto the 4.8 base | `cd4aaaf898` | not recorded |
| 2026-12-04 | uno `godot_physx` | PS3DE/PS3DT enums, `Color[]`, editor viewport includes | `ccc23cca96` | not recorded |
| 2026-12-12 | uno `godot_physx` | Three-way port of `4.8-physx-0.4.0-beta` (`990501ccc4`). Branch `astra-engine-0.3.0-physx` fast-forwarded from `6e072e1ded` | `0c0c0933a6` | Editor build with no warnings or errors. Mono glue and GodotSharp regenerated. Headless smoke test found all 12 PhysX classes. `_tests` build run with `--test`: 1535 test cases, exit 0. |
| 2026-12-14 | uno `godot_physx` | Editor icons for `PhysXFlowingWater3D` and `PhysXWaterSource3D` (`88a0bf1485`), cherry-picked | this commit | Editor build (SCons, `-j 16`) exit 0 with no errors. Icons are SVG only and were not checked in the editor UI. |
| 2026-12-29 | uno `godot_physx` | Linear line `990501ccc4..fd57f792` (`0.5.0-beta` and `0.6.0-beta`) cherry-picked commit by commit (per-file `git apply --3way`, only `modules/godot_physx/`). Brings PXTGI 0.5.0/0.6.0 improvements, space-query `SeparationRayShape3D` and surface contact points, cloth grab/attach + editor cloth preview, vehicles in `Area3D` and `PhysXVehicleBase3D`, Jolt 6DOF drive limits and motor limit `0` = no force, body speed caps (500 m/s, 2700 °/s), per-`World3D` screen effects, glslang error messages, MPM reaction-target serials and MPM surface-mode sync. `88a0bf1485` skipped (already at `cfe93315d1`), `3d695b24cb` already present (no-op). Four commits had conflicts, resolved by hand (see Local patches below). | this commit | Linux Mono editor build (SCons, CPU PhysX, `-j 24`) exit 0. Mono glue regenerated and `build_assemblies.py` exit 0. `nm -D` `astra_*` exports: 269/269 match the pre-sync binary. Headless PhysX GDScript suite 18/18 pass (new classes, speed caps, `SeparationRayShape3D`, `ShapeCast3D` surface point, hinge motor limit 0, 6DOF drive limit). Active-ragdoll C# suite `failures=0`, including link-body raycasts. MPM render-mode switch and clear smoke on Vulkan llvmpipe exit 0. PXTGI GPU output not visually checked. Audit: token-level check of all 3823 Astra-added lines against upstream base found 0 lost local lines; only `modules/godot_physx/` plus docs changed; diffstat matches upstream's 5812+/2535- delta. Fast-forwarded to `main` (`661afd6e96`). |

## Repeating a sync

1. Follow section 2 of [ASTRA_BUILD.md](ASTRA_BUILD.md). Vendor only `modules/godot_physx/`.
2. Keep the 4.8 adaptations (`PS3DE::` and `PS3DT::` enums, and `Color::operator[]`) and the patches listed under "Local patches to vendored modules".
3. Build the editor with the runbook command.
4. Regenerate the Mono glue, then rebuild GodotSharp.
5. For tests, build with `tests=yes extra_suffix=_tests`. Run `bin/godot.windows.editor.x86_64._tests.mono.console.exe --test`. Exit code 0 means no failures, because passing tests print nothing.
6. Add a row above.

## Local patches to vendored modules

Astra changes inside a vendored folder. A sync overwrites the files, so re-apply these afterwards.

### Articulation link bodies (`modules/godot_physx/objects/godot_physx_body_3d.h` and `.cpp`)

A `GodotPhysXBody3D` can adopt an articulation link as its actor. This gives each ragdoll link a body RID, so
raycasts report the link. `modules/astra_physx_abi/astra_physx_abi.cpp` calls it.

- Header: the `adopted_link` flag, `adopt_articulation_link()` and `is_adopted_articulation_link()`.
- Source: `adopt_articulation_link()`, and an early branch in `_destroy_actor()`, `_build_actor()` and `set_space()`.
- A lost `adopt_articulation_link()` fails the compile. A lost branch still compiles; without the one in
  `_destroy_actor()`, the body releases a link that the articulation owns.
- Check after a sync: run `modules/astra_animation/tests/active-ragdoll` and look for
  "ASTRA_TEST link bodies answer raycasts: PASS".

### Persistent fluid MultiMesh buffers (`modules/godot_physx/nodes/physx_particle_fluid_3d.h` and `.cpp`)

`_update_render()` writes the sphere and foam transforms into members (`sphere_buffer`, `foam_sphere_buffer`)
instead of a new `PackedFloat32Array` per update. A lost patch still compiles and only brings the allocation back.

### In-place MPM isosurface (`modules/godot_physx/nodes/physx_particle_fluid_3d.{h,cpp}`, new `nodes/astra_dynamic_triangle_surface.{h,cpp}`, `tests/`)

The MPM surface re-mesh writes into a persistent dynamic-update surface (`AstraDynamicTriangleSurface`) instead of
`mesh_clear` + `mesh_add_surface_from_arrays`. It is rebuilt only when the triangle soup outgrows it.
`MPMFluidSolver::get_surface_mesh` no longer clears its output arrays. Upstream 0.6.0's `_mpm_sync_surface_mesh()`
creates and frees `array_mesh` / `array_mesh_instance` on render-mode switches; it calls `mpm_surface.reset()` whenever
it creates or frees `array_mesh` so a recreated mesh gets a fresh surface 0. A lost patch still compiles and only brings
back the rebuilds (or draws nothing after a mode round-trip).

### MPM clear without an upload (`modules/godot_physx/particles/mpm_fluid_solver.{h,cpp}`)

`clear_particles()` zeroes only the slots written since the last clear (`dirty_slots`) with `buffer_clear` on the render
thread, and does nothing for an empty store. A lost patch still compiles and brings back the full zeroed upload.

### MPM solver Astra additions around `rt_step` / `rt_build` and reaction targets

- `modules/godot_physx/particles/mpm_fluid_solver.{h,cpp}`: Astra's `rt_set_absorb()` and `rt_set_blob_attractors()`
  sit directly above `rt_step()` (keep them when upstream edits `rt_step`'s signature), and Astra's `rt_build()` takes
  `int p_mm_stride` (multi-float stride for the particle buffer). Losing `p_mm_stride` breaks the `rt_build` definition
  and callers.
- `modules/godot_physx/nodes/physx_particle_fluid_3d.cpp`: on top of upstream 0.6.0's `b735a436` step-serial reaction
  targets, Astra clears `_mpm_in_flight` in the pooled MPM `clear_particles()` branch so pre-clear impulses never reach
  post-clear bodies.

### Precooked triangle meshes (`modules/godot_physx/shapes/godot_physx_shape_3d.{h,cpp}`)

`cook_concave()` cooks faces on any thread, with the same input and flags as `set_data()` (shared helper
`_concave_cooking_input`). `set_data()` accepts `{"faces", "backface_collision", "cooked"}` and loads the bytes
instead of cooking. `modules/astra_physx_abi` exports it as `astra_physx_cook_triangle_mesh`. A lost patch breaks
the `astra_physx_abi` compile.
