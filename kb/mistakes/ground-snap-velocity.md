---
type: Mistake
title: Ground snap sent an idle capsule downhill
description: A downward floor probe slid along the slope and the locomotion controller reused the correction as velocity.
tags: [locomotion, physics, physx]
status: stable
generated: { by: codex/gpt-6, at: 2026-12-05 }
---

# Ground snap sent an idle capsule downhill

The native capsule used its movement-and-slide loop for ground snap. After
ending the downward sweep at the floor, it projected the unused portion
onto the slope and moved downhill. The reported velocity included that
correction, so the movement controller carried the sideways motion into
successive physics frames.

A Windows PhysX regression grounded a capsule on a 12-degree ramp, then
lifted it by 12 cm and stepped with zero input. The original solver moved
77 mm sideways in one tick and reported 4.65 m/s of lateral velocity.

Use the first contact for downward placement during snap and step-down.
Report velocity from the travel attributable to requested movement. Exclude
depenetration and downward placement corrections from that measurement.

With the patched solver, the Windows ramp regression passed on PhysX and
Jolt. In the final headless PhysX run through the main menu, the first
90 physics ticks went from 55.1 m of lateral drift to zero. The player also
walked, stopped, jumped, and landed using the normal input path.
