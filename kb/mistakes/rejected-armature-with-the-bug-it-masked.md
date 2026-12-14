---
type: Mistake
title: A real fix was dropped with the bug it had masked
description: Joint armature was rejected because it hid a test contamination bug, and was not measured again afterwards. It also fixes the ragdoll's soft ankle.
tags: [testing, physics, active-ragdoll]
status: stable
sources:
  - id: session
    title: Active ragdoll drift trace, 2026-12-14. Windows editor build, headless, 60 Hz.
generated: { by: claude_code/claude-sonnet-5-5, at: 2026-12-14T00:00:00Z }
---

# A real fix was dropped with the bug it had masked

## What happened

While two ragdoll checks were failing, a joint armature of 0.05 made the
standing error fall sharply. The real cause turned out to be
[checks sharing one world](/mistakes/physics-checks-shared-one-world.md), so
armature was removed as a mask. It was never measured again in a clean world,
and the drift of a game character was then recorded as "cause not traced".
Missing armature was part of the cause, though
[not all of it](/mistakes/drift-judged-over-three-seconds.md).

## Why it was hard to see

The suite passed without it. A standing error of 0.095 rad was inside the
check's limit, and it was 0.009 rad with armature 0.05.

## Rule

When a change is rejected because it masked a bug, measure it once more after
the bug is fixed. A change can hide one fault and repair another.
