---
type: Mistake
title: A drift fix was judged over three seconds
description: Joint armature was reported as the cause of a ragdoll drift from three-second runs. Over ten seconds every armature value still ends in a fall.
tags: [testing, physics, active-ragdoll]
status: stable
sources:
  - id: session
    title: Ten second runs of the game ragdoll check, 2026-12-14. Windows editor build, headless, 60 Hz.
generated: { by: claude_code/claude-sonnet-5-5, at: 2026-12-14T00:00:00Z }
---

# A drift fix was judged over three seconds

## What happened

The game check stood the character for three seconds. Armature cut the drift at
that moment from 1.04 m to 0.17 m, and was written down as the cause. Run for
ten seconds, the same character walks sideways from about 2.5 s and falls.

## Why it was hard to see

The pass or fail line and every figure came from the same three-second window,
and the drift was still small when the window closed. It was growing: 0.05 m at
1 s, 0.06 m at 2 s, 0.17 m at 3 s.

## Rule

Before calling a stability fix done, run well past the check's window and see
that the value has stopped growing. A figure that is still rising at the last
sample is not a result.
