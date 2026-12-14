---
type: Decision
title: Active ragdoll, reflex stack and motion matching
description: The player becomes an always-on PhysX articulation driven by motion matching through one command buffer; scope, physics and budget choices.
tags: [animation, active-ragdoll, motion-matching, physx, articulation]
status: draft
generated: { by: hermes_agent/glm-5.4, at: 2026-12-10T00:00:00Z }
---

# Active ragdoll, reflex stack and motion matching

The animation module is being rebuilt around an always-on active ragdoll. The
full plan, phases and acceptance criteria are in
`docs/active_ragdoll_motion_matching_plan.md` in the repository.

## Decision

- The player is never kinematic. The pelvis of a PhysX articulation is the player
  body; input becomes a desired trajectory, not a position.
- Every continuous layer (base pose, balance stepping, protective reflexes, hit
  tone) writes target rotations and gain scales into one command buffer. Only the
  last pass applies drives and forces, through the articulation ABI.
- The base pose comes from motion matching that queries the real ragdoll state.
  The first database is built from the existing locomotion clips.
- Native code for search, actuation and reflex math lives in the animation module
  with a C# API. Gameplay decisions stay in the game.
- First milestone: the player only, flat ground, no networking, no traversal moves.

## Why 60 Hz with more solver iterations

The specification asks for 90 to 120 Hz. A single ragdoll cannot be sub-stepped:
articulations are added to the same physics scene as everything else and step
with it. Raising the whole project's rate was rejected for frame-time reasons, so
the ragdoll gets more solver iterations on its own articulation instead. This is
not yet measured; the stress test scene measures it in phase 1.

## Removed to make room

- The old active-ragdoll joint-drive module and every reference to its brand.
- The shared pose buffer entry points that only that module used.
- Two fields of the animation ABI were renamed, which breaks the struct layout
  for callers built against the old header.

## State

Phase 0 of the plan is complete on a feature branch and verified with a full
editor build of that branch (2026-12-10):

- The pose warping regression test and the animation contract test pass
  (17 checks).
- A stress test scene drives skinned skeletons through the batch pose path and
  reports per-frame statistics. Baseline for one 85-bone skeleton, headless:
  pose batch 0.005 ms median and 0.008 ms at the 95th percentile; engine process
  pass 0.715 ms median on the branch build, against 0.040 ms on the previous
  build. That difference is not yet explained; later phases compare against the
  branch build only.
- GPU time is not measured headless and has no baseline yet.

- Phase 1 is complete on the same branch (2026-12-10): one physics articulation
  per character, the native actuation pass (drives with scaled gains and brake
  torques near joint limits), the native balance pass (support under the pelvis,
  drift force while supported, upright torque on the torso) and a ragdoll node.
  Nine checks pass in `modules/astra_animation/tests/active-ragdoll`; the pose
  pipeline contract test still passes all 17 checks.
- Measured headless on the branch build, 14 link 65 kg test humanoid at 60 Hz:
  it stands for two seconds with the pelvis at 0.979 m and every joint within
  0.19 radians of its command; after a 90 newton second push to the chest it is
  upright again and 0.19 m from where it stood; one ragdoll step costs 0.0082 ms
  against a 1 ms budget. The standing and push figures were taken with an
  earlier check's ragdoll still in the world
  ([why](/mistakes/physics-checks-shared-one-world.md)).
- Limits of phase 1: balance comes from external support forces, not from the
  feet, and the ragdoll does not step. Drives reach the solver one tick after
  they are computed. Only one ragdoll, the test rig and headless runs were
  tested.

- Link bodies (2026-12-14, Windows editor build, headless, 60 Hz): each link has
  a body that raycasts report, the ragdoll spawns at any orientation and can
  teleport, and the node can apply force or torque to a link and cut its drive. A
  cut drive does not detach the link. Force, torque and the drive cut have no
  check of their own.
- Game use (2026-12-14, same setup): link states now include velocities, links
  take the caller's collision layers, the batched native raycast reports link
  bodies, impulses go in as a force over one step, and the limit brake is drive
  damping. All 15 behaviour checks pass (standing error 0.095 rad). The two
  earlier failures came from
  [checks sharing one world](/mistakes/physics-checks-shared-one-world.md).
  Impulses [had been applied all along](/mistakes/impulse-on-articulation-link.md).
- In an empty world the hard shove check passes with little to spare: the pelvis
  dips to 0.730 m (limit 0.70) and tips to up dot 0.790 (limit 0.70).
- A game project can switch its humanoid to this ragdoll (21 links, its own
  drive targets, balance off). It stays up for three seconds and takes hits and
  severs, but drifts 1.0 m and sinks 13 cm, against 0.1 m and 1 cm for its
  jointed rigid body rig, so the old rig stays the default.
- Joint armature (2026-12-14, Windows editor build, headless, 60 Hz): each
  link's `JointArmature` (default 0.1) is set on its joint to the parent. In the
  engine suite the standing joint error goes from 0.095 to 0.004 rad and the
  error three seconds after two shoves from 0.414 to 0.039 rad.
- **The drift is not fixed.** Armature cures the soft ankle that caused the
  drift in the first three seconds (20.6 degrees off its target without it), but
  from about 2.5 s the game character walks sideways and falls. No armature from
  0 to 1.0 keeps it up for ten seconds. The old rig stays 0.10 m from its start.

| Joint armature | Ankle off target at 1.2 s | Pelvis drift at 3 s | Falls at |
| --- | --- | --- | --- |
| none | 20.6 deg | 1.04 m | 4.0 s |
| 0.05 | 2.4 deg | 0.39 m | 4.5 s |
| 0.1 | not traced | 0.17 m | between 6 and 7 s |
| 0.2 | 0.9 deg | 0.16 m | 6.5 s |
| 0.3 | not traced | 0.12 m | 6.0 s |
| 0.5 | not traced | 0.28 m | 4.0 s |
| 1.0 | 0.7 deg | 0.49 m | 4.5 s |
| jointed rigid body rig | 5.4 deg | 0.12 m | stays up for 10 s |

- What is left (armature 0.1): the game's stepping reaction is not the cause,
  because without it the ragdoll falls at 4.0 s. With the game's whole balance
  controller off, the ragdoll falls at 5.0 s and the old rig at 7.0 s. So neither
  stands without it, and it holds the old rig but not this one. Its forces and
  torques do reach the ragdoll links. The cause is not traced.
- Ruled out for the first three seconds: foot shape (the old rig stands with the
  same capsule feet, and longer feet do not help the new one), the one step delay
  before drives apply, the TGS solver, and gravity. In free fall the ragdoll's
  centre of mass accelerates at 9.6 m/s2 and the old rig's at 9.3 m/s2.
- Area gravity does not reach the ragdoll. Inside an area that replaces gravity
  with zero it falls as before, while the old rig floats. Link bodies are not in
  a physics space. This matters for any game with local or radial gravity.

## Decisions on falling and balance

- The player falls only when the game decides. Ordinary bumps never knock the
  character down; falls come from strong hits or scripted moments. The balance
  assist therefore has to hold a standing character through any ordinary shove,
  and falling is a state the game switches into, not an outcome of raw physics.
- Consistent means reliable: no random trips, and the character falls only in
  clear, repeatable situations.
- Off balance but not falling, the character catches itself with real steps
  chosen from the locomotion clips, not by leaning in place.
- After a fall it gets up by blending into a get-up animation from where it
  lies. Those clips do not exist yet and are added later.
