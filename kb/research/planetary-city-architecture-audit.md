---
type: Finding
title: Planetary-scale procedural city architecture — five-lens audit
description: Verdict, blockers and risks from the adversarial audit of the v1 planetary city design (GPU-only deterministic PCG, cube-sphere, Houdini bridge, portal interiors, server meshing).
tags: [pcg, planetary, determinism, streaming, networking, architecture]
status: stable
generated: { by: mistral_vibe, at: 2026-12-08T00:00:00Z }
---

# Audit of the planetary-scale procedural city design (v1)

A five-lens agent audit (rendering/precision, deterministic PCG, streaming/networking,
adversary, engine realism against this fork) of the v1 design document. This was
**analysis, not measurement**: all numbers below are order-of-magnitude engineering
estimates from the audit, not benchmarks run on this fork.

## Verdict

Theoretically possible, **not as written**. The visibility/precision skeleton is sound
and mostly already engineered in this fork, but v1's two headline differentiators
("GPU-only, no-readback, bit-identical generation" and dynamic server meshing) have no
sound mechanism, and the document contains three internal contradictions.

## Blockers

1. Cross-vendor bit-exact GPU generation is impossible as specified (FMA contraction,
   transcendental error bounds, wave sizes, atomic compaction ordering); "no readback"
   hides divergence instead of preventing it. One-ULP mask-threshold flips at planet
   scale mean ~1e4-1e5 divergent buildings between machines.
2. "Zero-bandwidth static geometry" contradicts the server's duty to validate physics
   on the generated city: without a CPU copy there is no collision/LOS authority.
3. Generation coupled to the runtime quadtree: the server has no camera, so any
   LOD-dependent evaluation diverges; per-leaf tangent-frame grids also do not tile
   across seams.
4. Simulation data (collision proxies, navmesh, street lighting, destruction persistence)
   for ~1e6 procedural buildings is unarchitected — the majority of real cost.
5. Godot 4.8 (and this fork) has no portal/VisArea system.
6. PhysX 5 is float32-only, so v1's "64-bit physics" row is false; Jolt compiles
   double (`JPH_DOUBLE_PRECISION`) as the alternative.

## Highest risks

Impostor economics for 1e5 unique blocks (hundreds of GB; archetype-shared atlases
required) and a 5-20 km band with no adequate texel density; server meshing asserted
with no mechanism (industry precedent: static meshing shipped, quasi-dynamic still in
internal testing); `Hash(floor(x),floor(y),floor(z))` over float coords as a
determinism anti-pattern (1 ULP at a cell boundary flips the hash); WFC collapse-order
sensitivity in a parallel GPU pass; version drift with no stable IDs or hotfix story;
the Houdini section promising unique geometry while mandating instance-only output.

## What survived

float64 storage + camera-relative/sector-rebased float32 submission; foundation skirts
(millimetre sagitta per block at planetary radii); hollow shells; object-container-style
streaming bounding RAM; editor-time baked Houdini output (the honest reading of the
Mighty Bridge pattern); per-instance entropy from a spatial hash of *discrete* IDs.
The fork already covers roughly the coordinate, planet, PCG, LOD/impostor and
single-authority netcode layers (`astra_voxel`, `astra_pcg`, `astra_world`,
`Astra.Net`, double-precision builds, indirect draw).

## Outcome

Decisions taken the same day: see [the v2 decision record](/research/planetary-city-architecture-v2.md)
and the rewritten document [docs/planetary_scale_procedural_city_architecture_v2.md](../../docs/planetary_scale_procedural_city_architecture_v2.md).

## Second run (new model, same document, 2026-12-08)

The full five-lens audit was repeated later the same day with a different orchestrating
model and fresh auditors. It reproduced the verdict unchanged ("not possible as
written") and independently converged on the same amendments already adopted in v2,
while adding findings the first run missed:

* no aggregate tier for a city silhouette against the limb — a surface shader cannot
  occlude sky;
* camera-relative rendering versus persistent float32 instance buffers: world-space
  instance transforms shear at 6 cm/1e6 m and 0.5 m/6.4e6 m; rebasing needs the
  forbidden readback, so instances must be sector-local with a shader origin delta;
* placement defined twice, incompatibly: per-patch tangent grids versus world-space
  hashing, so refining a leaf pops and replaces buildings instead of refining them;
* quantified seed-hash failure: ~45 wrong buildings per urbanized planet from a pure
  float64 chain, ~5e5 if one float32 leaks in;
* v1's precision motivation overstated ~1000x (float32 ULP is ~4 mm at 50 km, not
  "jitter after a few kilometres"), and the LOD distance bands off by 5-10x;
* fp64 in shaders is a portability hazard (unsupported or 1/16-rate on consumer GPUs);
* dense-district collision regeneration takes minutes, so collision/navmesh must ship
  as baked, digest-keyed blobs — the only budget-feasible answer;
* "zero-bandwidth" is the wrong win: a session saves ~10-25 MB, while storage savings
  are the real benefit;
* a signed world manifest with kit deprecation policy is needed, not just version
  strings;
* grammar borders need halos of one footprint radius with exact clipping;
* meshing needs a shared static-collision arbiter and aggregate handoffs (crewed ship
  plus cargo is one transfer unit).

All ten were folded into v2 the same day (amendments in sections 2.1, 2.3, 3.4, 3.5,
3.7, 5.1, 5.4, 6.3 and 7; new register rows B7-B9 and R11-R15).
