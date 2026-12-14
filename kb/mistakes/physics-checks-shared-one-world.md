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

## Why it was hard to see

Self-collision is off inside one articulation but not between two, and headless
runs show nothing. A symptom that looks like solver weakness (a drive that ten
times the stiffness does not move) can be a second body in the way. Joint
armature also hid the symptom, which made it look like the fix.

## Rule

Every physics check starts from an empty world: free what earlier checks spawned
in the spawn helper, not at the end of each check. When a physics result makes no
sense, list what else is in the space before tuning the solver.
