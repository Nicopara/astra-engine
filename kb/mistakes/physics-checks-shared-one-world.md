---
type: Mistake
title: Physics checks left their bodies in the world for the next one
description: Most ragdoll checks never freed their ragdoll, so later ones spawned inside it. Two checks failed for that reason and were read as engine faults.
tags: [testing, physics, active-ragdoll]
status: stable
sources:
  - id: session
    title: Active ragdoll stage 2, 2026-12-14. Windows editor build, headless, 60 Hz.
generated: { by: claude_code/claude-sonnet-5-5, at: 2026-12-14T00:00:00Z }
---

# Physics checks left their bodies in the world for the next one

## What happened

Two checks of the ragdoll suite (standing still, and falling when told) failed
and were recorded as failures of unknown cause. Only the three newest checks
freed what they spawned. Every other ragdoll stayed standing at the origin, and
the next check spawned a new one inside it. The standing check saw an ankle
rolled 20 degrees past its joint limit; the falling check saw a limp body held
up by its neighbours.

With an empty world before each spawn, the standing error went from 0.376 rad to
0.095 rad.

## Which change fixes which check

Control runs, same day: the test and ragdoll code from before the fix, with the
two candidate changes switched on one at a time. Editor binary with the impulse
already sent as a force, which
[matches the old call](/mistakes/impulse-on-articulation-link.md).

| Changed | Standing joint error (limit 0.35 rad) | Pelvis up dot after a fall (limit 0.5) |
| --- | --- | --- |
| nothing | 0.373, fails | 0.996, fails |
| empty world before each spawn | 0.094, passes | 0.061, passes |
| limit brake as drive damping | 0.376, fails | -0.174, passes |
| both | 0.095, passes | 0.054, passes |

The standing failure has one cause, the second ragdoll. The fall failure goes
away with either change.

The earlier figure of 0.19 rad for standing was measured the same way, with the
ragdoll of the joint-following check still at the origin. It is not a baseline,
and the gap between 0.19 and 0.373 is not a regression of the ragdoll itself.

## Why it was hard to see

Self-collision is off inside one articulation but not between two, and headless
runs show nothing. A symptom that looks like solver weakness (a drive that ten
times the stiffness does not move) can be a second body in the way. Joint
armature also hid the symptom, which made it look like the fix. It does fix
[a different problem](/mistakes/rejected-armature-with-the-bug-it-masked.md).

## Rule

Every physics check starts from an empty world: free what earlier checks spawned
in the spawn helper, not at the end of each check. When a physics result makes no
sense, list what else is in the space before tuning the solver.
