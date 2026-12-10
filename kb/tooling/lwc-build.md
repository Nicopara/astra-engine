---
type: Decision
title: Large-world coordinates as a second build variant
description: LWC is the scons precision=double variant with its own objects, binaries and C# assemblies, not a runtime switch; what it broke in this fork and how the toggle is wired.
tags: [build, precision, lwc, large-world, scons, mono]
status: stable
generated: { by: mistral_vibe/vibe-desktop, at: 2026-12-09T16:30:00Z }
sources:
  - id: runbook
    resource: ../../ASTRA_BUILD.md
    title: ASTRA_BUILD.md, section 3 "Large World Coordinates"
  - id: plan
    resource: ../../docs/planetary_scale_procedural_city_architecture_v2.md
    title: planetary-scale city architecture v2, section 2.1
---

# Decision

Large-world coordinates are a build variant, not a setting: scons
`precision=double` defines `REAL_T_IS_DOUBLE` and makes `real_t` 64-bit
(`Vector3`, `Transform3D`, physics, the version banner). There is no runtime
flag to switch, because the ABI of every `real_t` struct changes with it.

The variant is chosen per build and kept beside the single-precision one,
never in place of it.

# Keeping the two variants side by side

- scons puts the precision in the binary and static-library names
  (`godot.windows.editor.double.x86_64.mono.exe`,
  `core.windows.editor.double.x86_64.lib`), so links do not collide.
- Object files do **not** carry the precision in their name. Without
  `object_prefix=double_` every toggle rewrites `bin/obj/` and costs a full
  rebuild in both directions; with it each variant keeps its own objects in
  the same tree.
- The C# side is shared, not per variant: `modules/mono/glue` and
  `bin/GodotSharp`. The glue must come from the binary of the same variant
  (`--generate-mono-glue`) and the assemblies must be built with
  `--precision double`, which passes `GodotFloat64=true` to `Godot.NET.Sdk`.
  Regenerating them therefore switches the whole checkout's .NET stack: a
  single-precision .NET editor needs them regenerated back before it works
  again.

# What the double build broke (4.8 fork, 2026-12-09)

First full double compile: 12 files, all in fork-owned code, none in stock
Godot. After the fixes a full build is clean — no errors, no warnings.

| File | Error |
| --- | --- |
| `modules/astra_animation/astra_animation_abi.cpp` | C2397, ABI transform written from `real_t` into `float` fields |
| `modules/astra_particles/astra_particles_ecs.cpp` | C2397, `AstraRayQuery` origin/direction brace-init |
| `modules/astra_ui/render/astra_ui_renderer.cpp` | C2672/C2665/C2737, `std::max(float, real_t)` and the `Vector2` built from it |
| `modules/godot_physx/cloth/physx_skinned_cloth_3d.cpp` | C2397, `distance_to()` into a float constraint |
| `modules/godot_physx/water/physx_buoyancy_3d.cpp` | C2666, `Math::lerp(real_t, real_t, float)` |
| `modules/godot_physx/water/physx_water_surface_3d.cpp` | C2666, `Math::smoothstep` fed a `real_t` ratio |
| `modules/godot_physx/nodes/pxtgi_3d.cpp` | C2666, `Math::fposmod` on UVs |
| `modules/weather/effects/weather_{haze,motes,sky}_effect.cpp` | C2666, `Math::fposmod` on drift offsets |
| `scene/resources/voxel_proxy_builder.cpp` | C2666, `Math::pow(real_t, float)` |
| `servers/rendering/renderer_rd/forward_clustered/render_raytracing.cpp` | C2666, same `Math::pow`; C4838 on the DDGI float array |

# Rules that came out of it

- **float32 stays float32 where it is data**: ABI structs, GPU upload arrays
  and shader-mirroring math cast at the boundary (`(float)value`). Letting
  them follow `real_t` is what the errors above were.
- **One type per `Math::` call**: `fposmod`, `lerp`, `smoothstep`, `pow` and
  `std::max`/`min` have float and double overloads, so one `real_t` argument
  next to one `float` argument is ambiguous in a double build. Cast the
  arguments to agree — `(real_t)` when the math is world math, `(float)` when
  the value is float32 data.
- **Braced initializers are the loud ones**: `{ x, y, z }` and
  `float a[3] = { ... }` turn `real_t`→`float` narrowing into an error
  (C2397/C4838), while copy-init with `=` only warns. Prefer an explicit
  cast over relying on the warning.
