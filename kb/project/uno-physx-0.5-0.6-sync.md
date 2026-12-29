---
type: Finding
title: godot_physx sync to upstream 0.5.0-beta and 0.6.0-beta — behavior changes to watch
description: What changed in the PhysX module from uno1982/godot 990501ccc4..fd57f792, which defaults changed in ways existing scenes can feel, and what was verified on Linux.
tags: [godot_physx, sync, physx, pxtgi, mpm]
status: stable
sources:
  - id: upstream
    title: uno1982/godot feature/physx5-module commits 990501ccc4..fd57f792 (tags 4.8-physx-0.5.0-beta and 4.8-physx-0.6.0-beta), https://github.com/uno1982/godot/releases/tag/4.8-physx-0.6.0-beta
  - id: verify
    title: Linux Mono editor build and headless runs on this tree, 2026-12-29 (SCons exit 0; GDScript physics checks 18/18; active-ragdoll suite failures=0; MPM render-mode/clear smoke on Vulkan llvmpipe exit 0).
generated: { by: opencode/kimi-k3.2-flash, at: 2026-12-29T15:10:00Z }
---

# godot_physx sync to 0.5.0-beta and 0.6.0-beta

Ported the 48-commit linear upstream line `990501ccc4..fd57f792` (PXTGI module
only; two commits were already present). Procedure and conflict-resolution
notes live in `CUSTOM_BUILD.md` (Sync state log and Local patches). Only
`modules/godot_physx/` came from upstream.

## Defaults and behaviors that changed under existing scenes

1. **A joint motor force/torque limit of 0 is now no force, not unlimited**
   (upstream `fbf3565a`). Pass `INF` (or a large force) for an unlimited motor.
   Checked on Linux: a `HingeJoint3D` with `motor/max_impulse = 0` and target
   velocity 10 rad/s held angular speed at 0.0000 rad/s over 30 ticks, then
   reached 9.92 rad/s after setting `max_impulse = 1000`.
2. **Rigid body speed caps default to Jolt's values** (upstream `b17686d6`):
   `physics/physx_3d/simulation/max_linear_velocity` = 500 m/s and
   `max_angular_velocity` = 2700 °/s (47.12 rad/s, lower than PhysX's previous
   100 rad/s cap). Projects moving or spinning bodies faster than these must
   raise or override them in ProjectSettings. Read once into project settings;
   verified in headless physics (a body launched at 5000 m/s settled at ~493 m/s
   and spin at ~46.4 rad/s).
3. **6DOF drive limits now bind motor and spring** (upstream `24e1a6dc`):
   `linear_drive_x/force_limit` / `angular_drive_x/torque_limit` properties on
   `Generic6DOFJoint3D` take effect once explicitly set and win over motor and
   spring limits. Their getters return the set value.
4. **`collide_shape()` and `get_rest_info()` report points on the collider's
   surface, and `ShapeCast3D` finds flat box/cylinder contacts** (upstream
   `121788df`). Remove any game-side offset that compensated the old shifted
   contact points. Also `SeparationRayShape3D` casts along its local **+Z** and
   works in `intersect_shape` without the old null-shape error. Verified
   headless: `ShapeCast3D` over a box top at y = -49.0 returned contact point
   y = -49.0000.
5. **Sky light no longer leaks into closed rooms, and water reflects the sky**
   (upstream `05099c91`, `8d049699`). Rooms closed to the sky go dark; window-lit
   rooms look ~7–15% darker (raise light intensity where scenes were tuned with
   the leak). Water nodes default `receive_gi` off so they reflect the real sky
   instead of a near-camera GI grid seam; turn `receive_gi` back on for water
   under roofs. Water nodes also gain render `layers`.
6. **PXTGI `light_update_speed`** (default 1.0, range 0.5–4): higher follows
   light changes faster with more grain; lower averages over more frames. New
   default history window is longer (up to 128 frames when light and camera are
   still). PXTGI reflection pass now samples the pre-transparent frame and skips
   stereo viewports (`PhysXGICaptureEffect`). PXTGI visual quality was not
   re-benchmarked on this port (GPU GI not measured here).

## New capabilities added

- **Cloth grabbing and editor preview**: `PhysXCloth3D` and
  `PhysXSkinnedCloth3D` gain `grab(node, radius)` / `release(node)`; new
  `PhysXClothGrabber3D` node (keyframable); `attachments` on
  `PhysXSkinnedCloth3D`; editor **Simulate Cloth** toolbar button from
  `PhysXClothPreviewPlugin` (preview state is not saved).
- **Vehicles**: `PhysXVehicle3D`, `PhysXMotorcycle3D`, `PhysXTank3D` now extend
  `PhysXVehicleBase3D`; `Area3D` detects them and applies gravity/wind; vehicles
  fall with space gravity and reset custom center of mass when mode returns to
  Auto.
- **Screen-space effects stay in their own `World3D`**: `PhysXFlow3D`, lens dirt,
  lens flare, light shafts, screen-space hair and screen-space fluid no longer
  draw into `SubViewport`s that have a different world.
- **Error reporting**: shader compile failures print glslang's message.

## MPM interplay with Astra's local rework

- Upstream `b735a436` tags GPU reaction-impulse readbacks with a step serial and
  applies each batch to the bodies recorded for that step, not the current
  frame's collider list. On this fork, also clear `_mpm_in_flight` in the pooled
  `clear_particles()` branch so pre-clear impulses never reach post-clear
  bodies.
- Upstream `68e95ecf` (`_mpm_sync_surface_mesh`) creates/frees the isosurface
  mesh on render-mode switches; adapted to call `mpm_surface.reset()` whenever
  the mesh is created or freed so Astra's in-place
  `AstraDynamicTriangleSurface` rebuilds cleanly on the new mesh. Smoke-tested
  on Vulkan llvmpipe (Xvfb): spawn → isosurface → particles → isosurface → emit
  → clear ran with exit 0 and no MPM warnings.

## Verification summary (2026-12-29)

- Linux editor build (`platform=linuxbsd target=editor module_mono_enabled=yes
  accesskit=no angle=no physx_sdk=... linkflags=-Wl,--export-dynamic-symbol=astra_*`):
  exit 0. Baseline binary retained before rebuild; all 269 `astra_*` dynamic
  exports still present after rebuild.
- Mono glue regenerated; `build_assemblies.py` exit 0. Generated
  `PhysXClothGrabber3D.cs`, `PhysXVehicleBase3D.cs` and `Pxtgi3D.LightUpdateSpeed`.
- Active-ragdoll C# suite (`dotnet build`, 0 errors; headless run):
  `failures=0`, including "link bodies answer raycasts" (confirms the
  articulation-link adoption local patch and joint drive paths still work).
- Local-patch audit: a token-level check of all 3823 lines Astra added to
  `modules/godot_physx/` relative to the shared upstream base found 0 lost
  lines; the only deleted file is upstream's own `godot_physx_vehicle_control.h`
  replacement by `physx_vehicle_base_3d.{h,cpp}`.
