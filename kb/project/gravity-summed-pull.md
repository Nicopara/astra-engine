---
type: Decision
title: AstraGravityServer sums the pull of every planet in range
description: get_gravity() adds the pull of every planet whose sphere of influence contains the point, and boxes that contain the point still override the sum. The old rule picked the strongest planet. Outside every sphere the result is the flat default (0, -9.81, 0), not zero. Verified by a probe and the engine's world and galaxy tests on 2026-12-13.
tags: [gravity, astra-core, planets, locomotion]
status: stable
sources:
  - id: probe
    title: Headless gravity probe on the astra-engine-0.3.0-physx build (SCons exit 0), 2026-12-13. Sample points: midpoint between two planets, off-axis, near one planet, beyond every sphere of influence, and up.
  - id: tests
    title: modules/astra_core/tests/test_world.gd and test_galaxy.gd, same build, exit 0 (ALL ASTRA CORE & WORLD TESTS PASSED; ALL GALAXY SIMULATION TESTS PASSED)
generated: { by: claude_code/claude-opus-5-5, at: 2026-12-13T00:00:00Z }
---

# Summed planet gravity

## Rule

For a point `p`:

* If a gravity box contains `p`, the box's local gravity is returned (boxes override planets, as before).
* Otherwise every planet with `|p - centre| < soi` adds `-radial * magnitude * fade`. The magnitude is `surface_gravity` at or inside the surface and `surface_gravity * (R / d)^2` outside it. `fade` is 1 until the outer 20% of the sphere of influence, then falls smoothly to 0 at its edge.
* If no planet contributed, the result is `default_gravity`.

`get_up(p)` is the normalised negative of `get_gravity(p)`, so the up vector and the pull always come from the same sum.

## Why

The old rule used only the strongest planet. In a cluster of several small planets, a player between two planets would feel one planet's pull, and the seam between them would snap. A sum gives a smooth blend, and the star can pull on ships the same way as the planets.

## Probe results (2026-12-13)

| Point | Result |
| --- | --- |
| Midpoint between the two planets | (0, 0, 0): pulls cancel |
| Off-axis between the planets | (0, -0.074224, 0): small net pull |
| Near planet A | (0, -4.36, 0): dominated by A |
| Beyond every sphere of influence | (0, -9.81, 0): the default, not zero |
| Up, off-axis | (0, 1, 0) |

## Consequences

* Callers that want "no planet here" must compare with the default vector. Zero is never returned.
* The sum is computed in the engine. Game code only reads `get_gravity` and `get_up`, and nothing in the game registers planets yet, so flat behaviour is unchanged.
* Registering planets is a game-side step. It needs a walkable surface first, or the player falls to the planet's centre.
* Cost per query was not measured. The sum touches every planet, so measure it before relying on many planets per frame.

## Related

* The per-frame frame for player nodes (mesh, camera, input) follows `get_up`. Flat worlds use an identity frame.
* Game-side wiring (registration, orbit clock, ship hover) lives in the the game project workspace, not in this engine fork.
