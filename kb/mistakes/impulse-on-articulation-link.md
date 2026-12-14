---
type: Mistake
title: A PhysX header note was recorded as measured behaviour
description: The header says articulation links take no impulses, so two check failures were blamed on dropped impulses. PhysX 5.10 applies them.
tags: [physx, articulation, active-ragdoll, testing]
status: stable
sources:
  - id: session
    title: Active ragdoll stage 2, 2026-12-14. Windows editor build, headless, 60 Hz.
  - id: probe
    title: Standalone program on the PhysX 5.10.0 static libraries, 2026-12-14. Two-link floating articulation, no gravity, 40 N.s push, 1/60 s step.
generated: { by: claude_code/claude-sonnet-5-5, at: 2026-12-14T00:00:00Z }
---

# A PhysX header note was recorded as measured behaviour

## What happened

The ragdoll's impulse call passed `PxForceMode::eIMPULSE` to an articulation
link. `PxRigidBody.h` states that `eIMPULSE` and `eVELOCITY_CHANGE` cannot be
applied to articulation links. From that note alone it was recorded that the
impulses had never been applied, and that this caused two failing checks. The
old call was never measured.

It was wrong. The probe[^probe] reads a total momentum of -40.000 N.s one step
after the push, both for `eIMPULSE` and for a force of impulse divided by step
length, on the root and on a child link, with the PGS and the TGS solver. The
link velocities match to the three decimals printed. The SDK source agrees: it
turns the velocity change on a link into an acceleration over the next step.

The two checks failed because they
[shared one world](/mistakes/physics-checks-shared-one-world.md).

## What stays

The ABI still sends the impulse as a force over one physics step. That keeps to
the documented call and delivers the same impulse, because the module steps the
scene once per tick. The check that reads a link's velocity after an impulse
stays too.

## Rule

A cause goes into the record only after the old behaviour was measured with and
without it. A vendor header says what is supported, not what the library does.

[^probe]: Source `probe`.
