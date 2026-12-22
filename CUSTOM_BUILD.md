# Ad Astra Engine: upstream context and sync state

AGENTS.md asks for this file: the upstream context for the fork, and a sync state log that gets a row after every sync. Build steps are in [ASTRA_BUILD.md](ASTRA_BUILD.md).

## Upstream sources

| Source | Local remote / folder | Branch or tag | Notes |
| --- | --- | --- | --- |
| Diginaat/godot | `diginaat-upstream` (push locked to `no_push`), `diginaat-local` = `E:/godot-dev/diginaat` | `module/osc-gi` | OSC-GI, XeSS, FSR3, NVIDIA PT/DLSS. Local clone head `04212e1898` (2026-11-30) when this file was written. |
| uno1982/godot | `uno-local` = `E:/godot-dev/uno` | tag `4.8-physx-0.4.0-beta` | Only `modules/godot_physx/` is taken. Never merge the whole 4.7 tree into 4.8. The local clone stays stock. |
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
`MPMFluidSolver::get_surface_mesh` no longer clears its output arrays. A lost patch still compiles and only brings back the rebuilds.

### MPM clear without an upload (`modules/godot_physx/particles/mpm_fluid_solver.{h,cpp}`)

`clear_particles()` zeroes only the slots written since the last clear (`dirty_slots`) with `buffer_clear` on the render
thread, and does nothing for an empty store. A lost patch still compiles and brings back the full zeroed upload.

### Precooked triangle meshes (`modules/godot_physx/shapes/godot_physx_shape_3d.{h,cpp}`)

`cook_concave()` cooks faces on any thread, with the same input and flags as `set_data()` (shared helper
`_concave_cooking_input`). `set_data()` accepts `{"faces", "backface_collision", "cooked"}` and loads the bytes
instead of cooking. `modules/astra_physx_abi` exports it as `astra_physx_cook_triangle_mesh`. A lost patch breaks
the `astra_physx_abi` compile.
