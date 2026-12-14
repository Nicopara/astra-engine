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
  against a 1 ms budget.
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
  bodies, impulses reach the solver, and the limit brake is drive damping. All
  15 behaviour checks pass (standing error 0.095 rad). The two earlier failures
  came from [checks sharing one world](/mistakes/physics-checks-shared-one-world.md)
  and [impulses being dropped](/mistakes/impulse-on-articulation-link.md).
- A game project can switch its humanoid to this ragdoll (21 links, its own
  drive targets, balance off). It stays up for three seconds and takes hits and
  severs, but drifts 1.0 m and sinks 13 cm, against 0.1 m and 1 cm for its
  jointed rigid body rig. The cause is not traced, so the old rig stays the
  default. Joint armature is not set on the articulation and has not been tried
  on this.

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
