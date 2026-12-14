---
type: Mistake
title: Impulses on articulation links were never applied
description: PhysX does not take impulses on articulation links. The ABI passed them anyway and no check measured the effect.
tags: [physx, articulation, active-ragdoll, testing]
status: stable
sources:
  - id: session
    title: Active ragdoll stage 2, 2026-12-14. Windows editor build, headless, 60 Hz.
generated: { by: claude_code/claude-sonnet-5-5, at: 2026-12-14T00:00:00Z }
---

# Impulses on articulation links were never applied

## What happened

The ragdoll's impulse call passed `PxForceMode::eIMPULSE` to an articulation
link. The PhysX header `PxRigidBody.h` states that `eIMPULSE` and
`eVELOCITY_CHANGE` cannot be applied to articulation links. The push checks
still passed, because standing back up after a push that never happened passes
too.

## Fix

The ABI turns the impulse into a force over one physics step (impulse divided by
step length). A check now reads the link's velocity one step after an impulse.

## Rule

A call that pushes something needs a check that measures the push, not only what
the body does afterwards.
