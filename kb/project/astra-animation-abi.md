---
type: Concept
title: Astra animation pose ABI
description: Batch local skeleton poses through a versioned native API while retaining the engine skeleton state.
tags: [animation, skeleton, csharp, abi]
status: draft
generated: { by: codex/gpt-6.1-terra, at: 2026-12-04T00:00:00+01:00 }
---

# Astra animation pose ABI

The Astra animation module exports a versioned C interface which applies a complete
array of float32 local positions and quaternions to a live Skeleton3D on the main
thread. It validates the object, bone count and all numeric values before writing.
Bone scale is preserved. The engine skeleton remains authoritative for attachment
and gameplay readers.

Version 2 also supports complete local transforms for ragdoll poses and reports
distinct validation errors. It supports a fully collapsed basis for severed
bones, while rejecting other degenerate bases before modifying a skeleton. The
version 1 submission entry point remains available.

The managed bridge resolves the optional entry points and submits one batch per
skeleton. It falls back to individual Godot calls only when the native entry
point is unavailable, including when ASTRA_DISABLE_ANIMATION_ABI=1. It validates
the whole fallback batch before writing.

On the Windows headless editor build, a two-bone validation checked positions,
rotations, scale preservation, invalid input and bone-count mismatch. A player
probe compared 85 bone poses with the native API enabled and disabled using
the same binary. The maximum absolute component difference was zero in that
sample. The native submission count advanced during idle and walking, and
ragdoll handoff returned to the animated pose.

The version 2 C ABI and managed wrapper have repeatable headless tests for pose
and scale equivalence, atomic invalid-input handling, thread enforcement, object
lifetime and collapsed bones. The Windows debug and release .NET export templates
both ran the contract test successfully. A separate player fixture passed
walking, ragdoll ownership and get-up with native submission and with the
fallback forced.

A synthetic headless Windows release-export microbenchmark on a Ryzen 9 5950X,
using 85 bones and 3,000 submissions per sample after warmup, measured native
batch submission at 1.494-1.686 microseconds per pose and individual managed
calls at 3.294-3.332 microseconds per pose across three alternating samples.
The build used engine revision dc2694d595 plus the uncommitted ABI module. This
is a narrow pose-submission test, not a whole-frame or startup benchmark.
Visual validation and end-to-end startup measurement remain open.

## Active ragdoll ABI (version 1)

`astra_active_ragdoll_abi.h` exports two passes that work on plain arrays, with
no physics or engine types:

- `astra_active_ragdoll_actuate`: joint rest properties, joint states and
  commands go in; one drive per joint comes out in the same 36 byte layout as the
  joint drive command of the PhysX ABI, plus a brake torque per joint in the
  joint frame.
- `astra_active_ragdoll_stabilize`: pelvis and torso state go in; a force for the
  pelvis and a torque for the torso come out.

Struct sizes: joint description 36, joint state 28, command 24, drive 36,
balance settings 36, balance state 80, balance output 24 bytes, all packed to 4.

Findings from wiring it up:

- A source file that only exports C functions and is not referenced inside the
  engine is dropped from the editor binary on Windows. The module's
  `register_types.cpp` calls the version function so the file stays linked.
- `astra_physx_articulation_sync_and_drive` returns the number of links it read,
  not zero on success. A caller that treats any non-zero value as failure reads
  nothing and sees a ragdoll frozen at the origin.
- `astra_physx_articulation_apply_force_or_impulse` has force, torque and
  impulse kinds, but no torque impulse kind. A braking torque is applied as a
  torque force for one tick.
- Joint drives take effect. Knees asked for one radian reached 1.006 to 1.027
  radians. A ragdoll with drives and no balance still falls over, because
  capsule feet cannot keep it upright.
