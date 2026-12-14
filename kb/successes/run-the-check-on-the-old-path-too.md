---
type: Success
title: Run a new system's check on the system it replaces
description: The same headless steps on the old rig separated real faults in the new one from mistakes in the check.
tags: [testing, active-ragdoll]
status: stable
sources:
  - id: session
    title: Active ragdoll stage 2, 2026-12-14. Windows editor build, headless, 60 Hz.
generated: { by: claude_code/claude-sonnet-5-5, at: 2026-12-14T00:00:00Z }
---

# Run a new system's check on the system it replaces

## What worked

A game project switched its character from a jointed rigid body rig to the
engine ragdoll. The headless check took a flag to run the same steps on the old
rig.

## Why it worked

The old rig stayed up, so the new one tipping over was a real fault. A hit check
failed on both, so the check was wrong: it read the velocity before the physics
step had run.

## When to reuse

Any replacement of a working system where the pass thresholds are chosen while
writing the check.
