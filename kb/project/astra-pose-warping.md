---
type: Finding
title: Astra pose warping
description: Warp authored locomotion poses based on planar motion and solve the resulting foot targets with the engine's two-bone IK solver.
tags: [animation, skeleton, locomotion, ik]
status: stable
generated: { by: codex/gpt-6, at: 2026-12-05 }
---

# Astra pose warping

`AstraPoseWarping3D` pivots the pelvis in place and distributes counter-yaw
up the spine. It scales leg stride from planar velocity and the effective
clip speed. Foot targets follow the warped clip direction, with knee poles
derived from the animation. The solver preserves the animated foot orientation.

On Windows, the native test covered idle, airborne motion, matching speed,
shortened and lengthened strides, two turn directions, turn rate, and modifier
influence. A pilot on the same headless editor used the UE4 mannequin and eight
authored walk and jog samples at 75% and 125% of their reference speeds. It
checked idle, two sharp turns, and a peak sampled foot shift of about 0.10 m.
A .NET fixture compiled against the rebuilt SDK and exercised `SetMotion`
through the generated C# binding.

The ground pass probes walkable surfaces and uses authored foot-contact curves
or ankle clearance to acquire world-space anchors. A short horizontal blend
returns the foot to the animated path during swing. Anchors are cleared by
takeoff, rig teleports, and disabling the modifier for a pose override.

A headless run of the live UE4 player with PhysX compared the modifier toggle
on flat ground, a ramp, and two stair treads. A controlled 100 mm lateral body
shift moved the planted foot approximately 100 mm with the modifier disabled
and 2.1 mm with it enabled. The ramp sample applied approximately 11.5 degrees
of foot tilt. Takeoff cleared both anchors, landing reacquired them and handing
pose ownership to the ragdoll cleared them again.

Standalone Windows Debug and Release exports exercised the typed C# ground API
with PhysX. Both preserved the plant through a body shift and cleared it on
takeoff. The Windows exporter staged the Slang runtime and its notices next
to the executable, including the loader and compiler DLLs required by these
templates.

For live diagnostics, the editor and debug runtime register
`animation_get_pose_warping` with Astra MCP `2026-07-28`. It reads the
modifier's settings and per-leg lock state on the main thread. The same
operation works inside `arch_execute` and through the optional local
Cloudflare Code Mode bridge. The bridge gives the Dynamic Worker a single
read-only diagnostic callback and disables outbound network access.

On Windows, a headless UE4 player running PhysX reported a planted foot
through both `arch_execute` and the local Dynamic Worker. The smoke test
also verified bearer authentication, scene-relative paths, call limits, and
that a direct sandbox fetch to the game endpoint was blocked.

An idle modifier may leave the pose untouched, so `skeleton_updated` may not
fire. For tests that need to read both changed and unchanged poses, a following
modifier can observe the blended pose through `modification_processed`.
