---
type: Mistake
title: Claimed raycasts reported ragdoll links after testing one of two raycast paths
description: Only the Godot space query was checked. The batched native raycast returned no body RID for links and ignored RID exclusions.
tags: [testing, raycast, active-ragdoll]
status: stable
sources:
  - id: session
    title: Active ragdoll stage 2, 2026-12-14. Windows editor build, headless, 60 Hz.
generated: { by: claude_code/claude-sonnet-5-5, at: 2026-12-14T00:00:00Z }
---

# Claimed raycasts reported ragdoll links after testing one of two raycast paths

## What happened

The link body work was reported as "raycasts report ragdoll links". The check
used `PhysicsDirectSpaceState3D.IntersectRay`. The engine's batched native
raycast has its own filter and result code, which treated articulation shapes by
link handle only: hits carried no RID, and excluding a ragdoll's RIDs did
nothing. Game code uses that path for shots and for ground rays.

## Fix

Both the filter and the result branch now read the link's body.

## Rule

Before saying queries resolve to something, list the query paths and test the
one the caller uses.
