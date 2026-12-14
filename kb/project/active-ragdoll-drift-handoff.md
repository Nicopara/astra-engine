---
type: Plan
title: Active ragdoll drift, what to try next
description: Where the ragdoll stands after joint armature, the causes ruled out, the next experiments in order, and the traps to avoid.
tags: [active-ragdoll, physx, articulation, testing]
status: draft
generated: { by: claude_code/claude-sonnet-5-5, at: 2026-12-14T00:00:00Z }
---

# Active ragdoll drift, what to try next

## Where it stands

- The engine ragdoll suite passes (16 of 16, headless, 60 Hz).
- A game character (21 links, engine balance off, driven by the game's own
  balance controller) walks sideways from about 2.5 s and falls at about 7 s.
  Its previous jointed rigid body rig stays 0.10 m from its start for 10 s.

## Already tried

- Armature from 0.05 to 1.0: every value still falls, between 4 and 7 s.
- The game's stepping reaction off: the ragdoll falls at 4.0 s.
- The whole balance controller off: the ragdoll falls at 5.0 s, the old rig at
  7.0 s. The controller holds the old rig up and cannot hold the new one.
- Drive gains are not being capped: the game commands at most 2,027 N·m/rad,
  under the limit of 8 times the 1,500 spawn value.
- Forces and torques from the controller do reach the links.

## Try next, in this order

1. **Drive velocity target.** The jointed rig's drives are given how fast their
   target moves. The articulation path in `modules/astra_physx_abi` sets only
   the position target (`apply_articulation_drive_cmd`), so drive damping works
   against a moving target. Set `setDriveVelocity` per axis from the previous
   target and the step time.
2. **The one tick delay.** `AstraActiveRagdoll.Tick` hands the solver the drives
   computed on the previous tick, while forces go in at once. Send the drives
   after actuation and run ten seconds. It was ruled out only for the first
   three seconds.
3. **Per command torque limits.** `AstraRagdollJointCommand` has no torque
   limit. The game asks for 800 N·m and its adapter leaves the ragdoll at the
   1,000 it spawned with. It is a real mismatch, though it gives more torque,
   not less.
4. **What the controller reads.** Compare the link poses and velocities the two
   rigs report to it on the first ticks, before they diverge.

## How to reproduce

The game project's ragdoll check stands the character and judges it at three
seconds. Move that to ten seconds, print the pelvis position every half second,
and run both rigs. Change one thing per run and compare the time of the fall.

That check lives outside the engine and depends on an old behaviour library. A
standing test with a moving balance target in the engine suite would keep the
reproduction from being lost.

## Watch out for

- [Judge stability well past the check's window](/mistakes/drift-judged-over-three-seconds.md).
  Three seconds looked fixed.
- [One ragdoll per physics world in checks](/mistakes/physics-checks-shared-one-world.md).
- [Run the ABI harness after any native ABI change](/mistakes/new-abi-merged-without-the-abi-harness.md):
  `devtools/test/astra_abi_runtime.ps1`, plus the export manifest and test
  counts. Build the managed assembly in Release first.
- A game can hold its own copy of an ABI struct. Add a function rather than grow
  a struct, or bump the ABI version and update every copy.
- `--build-solutions` on a test project can rewrite its `.csproj` and leave a
  `.csproj.old`. Restore them before committing.
- Area gravity does not reach the ragdoll yet.
