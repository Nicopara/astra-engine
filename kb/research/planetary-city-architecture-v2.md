---
type: Decision
title: Planetary city architecture v2 — the seven amendments
description: The decisions that convert the audited planetary-city design from "not feasible as written" to feasible on this fork, and why each was chosen over its alternatives.
tags: [pcg, planetary, determinism, physics, networking, architecture, decision]
status: stable
generated: { by: mistral_vibe, at: 2026-12-08T00:00:00Z }
---

# Planetary city architecture v2 — decisions

Made 2026-12-08 after the [five-lens audit](/research/planetary-city-architecture-audit.md).
The rewritten design lives at
[docs/planetary_scale_procedural_city_architecture_v2.md](../../docs/planetary_scale_procedural_city_architecture_v2.md).

1. **Determinism: canonical integer contract** (over CPU-authority-only and
   server-streamed alternatives). All placement decisions in integer/fixed-point math,
   hierarchical integer IDs replacing coordinate hashing, per-region digests verified on
   load and join. Chosen because it is the only option that keeps zero-bandwidth static
   geometry *and* gives the server an authoritative world for collision/LOS/anticheat.
   GPU compute may re-derive render-only decoration; nothing authoritative is GPU-only.
2. **Physics: PhysX 5 per-SOI**, one float32 PhysX scene per sector-rebased local frame,
   using the fork's existing SOI handoff. Double-precision Jolt documented as fallback.
   Chosen to keep one physics engine and its GPU/batched features; rebasing removes the
   precision problem PhysX cannot.
3. **Planet geometry: adopt the fork's voxel-SDF chunk planets** and drop the
   cube-sphere quadtree geometry (largest hidden cost: two planet systems). The
   cube-face lattice survives purely as the PCG addressing scheme.
4. **Interiors: no portals.** Buildings are deterministic kit-piece assemblies, so
   interiors contain no unique data and nothing to stream; residency, culling and
   collider activation fall to the existing significance tiers. Hero zones stream as
   ordinary levels. (Portal machinery was over-engineering once interiors became pure
   functions of the seed.)
5. **Houdini: cut.** No fork integration, HAPI runtime licensing, and the audit showed
   baked editor-time output is the only consistent reading. Hero zones are authored
   in-editor against the kit library.
6. **Netcode: full dynamic server meshing spec as a staged annex** (static jurisdictions
   first, then entity migration, border physics arbitration, replication layer,
   per-city subdivision, fast-mover transit). The ambitious road, knowingly chosen over
   static-only; it is the largest remaining open work.
7. **Rendering: screen-size-keyed LOD tiers** with archetype-shared impostor atlases and
   a planetary virtual-texture mid band, replacing v1's distance bands and
   per-unique-block impostors.

## Open work this creates

Hierarchical-ID implementation in `astra_pcg`; grammar/assembly layer; region digest +
manifest support in `Astra.Net`; significance-gated collider activation; per-archetype
interior lighting rigs; the meshing annex design docs; measured budgets for impostor
texel density, mask tiles and shadows (the audits were analysis, these need benchmarks).

## Second-audit amendments (same day)

A second full audit run (new model) confirmed every decision above and added ten
concrete amendments, now folded into v2: sector-local instance transforms with a shader
origin delta; contact-continuity rules at SOI rebase; mask and always-resident budgets;
grammar border halos with exact clipping; collision/navmesh as baked digest-keyed
blobs; a limb silhouette tier plus lattice-derived night lights; per-instance material
variants and cached static shadow pages; a signed world manifest with kit deprecation;
and meshing's shared static-collision arbiter plus aggregate handoffs. Details and
register rows in the [audit finding](/research/planetary-city-architecture-audit.md)
and the document's appendices.
