---
type: Success
title: Give an articulation link a Godot body by adopting it
description: A PhysX body object takes an existing articulation link as its actor, so each ragdoll link has a body RID that raycasts report, with no second actor to keep in step.
tags: [physx, articulation, active-ragdoll, raycast]
status: stable
sources:
  - id: session
    title: Active ragdoll link bodies, 2026-12-14. Ragdoll test run on a Windows editor build, headless, 60 Hz, 14 link test humanoid. The raycast, spawn orientation and teleport checks pass.
generated: { by: claude_code/claude-sonnet-5-5, at: 2026-12-14T00:00:00Z }
---

# Give an articulation link a Godot body by adopting it

## What worked

Articulation links had no `userData`, so a raycast that hit a ragdoll did not
resolve to a Godot body. The physics ABI now creates one body per link, and the
body adopts the link as its actor (`adopt_articulation_link`). The body never
releases, rebuilds or re-spaces the link. The articulation owns it and frees the
body RIDs when it is destroyed.

## Why it worked

Godot's space queries already read `userData` on the PhysX actor, so they needed
no change. The engine's batched native raycast did: until it was fixed the same
day it returned no body RID for a link and ignored RID exclusions
(see [the mistake](/mistakes/claimed-both-raycasts-after-testing-one.md)).

## When to reuse

A PhysX object that owns its actors and has to be visible to Godot body queries.

## Limits

- The link body is not in a physics space. Velocity reads on it are not verified.
- Collision exceptions do not apply to links.
- The patch is inside a vendored module. See "Local patches to vendored modules"
  in `CUSTOM_BUILD.md`.
