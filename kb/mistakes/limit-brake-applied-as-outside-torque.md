---
type: Mistake
title: The joint limit brake was applied as an outside torque
description: A velocity-dependent brake added once per tick overshot on light links and made the ragdoll tip over and resist falling.
tags: [physx, articulation, active-ragdoll, stability]
status: stable
sources:
  - id: session
    title: Active ragdoll stage 2, 2026-12-14. Windows editor build, headless, 60 Hz.
generated: { by: claude_code/claude-sonnet-5-5, at: 2026-12-14T00:00:00Z }
---

# The joint limit brake was applied as an outside torque

## What happened

Within 0.25 rad of a limit, the actuation pass asks for a brake torque of up to
twice the joint's torque limit, and the ragdoll applied it with `addTorque`.
Standing knees and every spine joint sit inside that band. With a 1000 N.m
torque limit, a game character tipped over while standing; with the brake off it
stayed up.

## Why

An outside torque that depends on velocity is integrated explicitly. Its gain
here was hundreds of N.m.s/rad on links with inertia far too small for a 60 Hz
step.

## Rule

Damping-like terms go into the joint drive, where the solver integrates them
implicitly. The brake now raises the drive's damping (up to three times) and
fades while the character falls.
