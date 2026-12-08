# Planetary-Scale Procedural City Architecture — v2

**A systems design for spherical PCG, kit-based cities, and MMO streaming on the astra-engine fork.**

Status: v2, 2026-12-08. Supersedes the v1 theoretical design after a five-lens adversarial
audit (rendering/precision, deterministic PCG, streaming/networking, adversary, engine
realism). Every v1 pillar was either kept, amended, or cut; the change log is section 0
and the decision log is Appendix A. The audit's risk register with dispositions is
Appendix B.

---

## 0. What changed from v1

| v1 pillar | v1 claim | v2 resolution | Why |
| :--- | :--- | :--- | :--- |
| GPU-only generation | Scatter-and-filter runs as GPU compute, writes instance transforms to GPU buffers with no CPU readback, bit-identical on every machine | **Canonical integer generation contract** (section 3): CPU is the authority; the GPU re-derives render-only decoration from the same integer spec | Cross-vendor bit-exact GPU generation is not achievable (FMA contraction, transcendental error bounds, wave sizes, atomic compaction ordering); "no readback" starves server validation of collision/LOS |
| Cube-sphere quadtree geometry | 6-face quadtree, per-leaf tangent grids | **Voxel-SDF chunk planets** (`astra_voxel`); the cube-face lattice survives only as a data-addressing scheme | The fork already ships voxel-SDF planets with LOD rings and crack-hiding skirts; running two planet-geometry systems is the largest hidden cost in v1 |
| "64-bit physics" | Physics in float64 | **PhysX 5 per-SOI**: one float32 PhysX scene per sector-rebased frame | PhysX 5 is float32-only; the fork's SOI handoff plumbing makes per-sector rebasing the honest equivalent |
| Houdini microservice (v1 §4) | Live editor↔Houdini bridge returning instance point clouds | **Cut.** Hero zones are authored in-editor against the kit library; Houdini is at most an offline export tool (FBX/glTF kits) | The fork has zero Houdini integration and HAPI in a shipping runtime is license-restricted; the audit showed baked editor-time output is the only consistent reading |
| VisArea/portal interiors (v1 §5.3) | Interiors sealed in containers connected by portals | **No portals.** Interiors are deterministic kit assemblies governed by the existing significance tiers (section 4) | Buildings are pure functions of the seed, so interiors hold no unique data to stream; culling already handles visibility; residency is a significance-tier problem |
| Server meshing (v1 §6) | Two paragraphs, no mechanism | **Full dynamic meshing spec annex** (section 7), staged: static jurisdictions first | Dynamic server meshing is the hardest 80% of the problem and v1 asserted it rather than specifying it |
| Seed hashing | `Hash(planet, floor(x), floor(y), floor(z))` over float64 world coordinates | **Hierarchical integer IDs** (section 3.2) | `floor()` of a float is a determinism anti-pattern: a 1-ULP difference at a cell boundary flips the hash |

---

## 1. Executive overview

A seamless planet-wide city requires four properties, now stated as contracts rather
than aspirations:

* **Deterministic:** identical `(planet_seed, region_id, content_version)` inputs produce
  identical placement on every client and server, verified by per-region digests —
  under a canonical *integer* generation contract, not floating-point goodwill.
* **Hybrid:** procedural grammars handle macro-scale placement; artists own hero landing
  zones, authored directly in the editor against the same kit library the generator uses.
* **Data-driven:** no baked per-building meshes. Generation recipes (integer IDs, masks,
  grammar parameters) expand into kit-piece instances; interiors contain no unique data
  and therefore nothing to stream.
* **Fork-grounded:** every layer maps to existing astra-engine machinery
  (`astra_voxel`, `astra_pcg`, `astra_world`, `Astra.Net`, `level_streaming`,
  `osc_gi`/DDGI) or is explicitly scoped as net-new work (grammars, meshing annex).

---

## 2. Coordinates, precision, and physics

### 2.1 Large-world coordinates

* World state is stored in double precision: builds use `precision=double`;
  `AstraGalaxyServer` holds double-precision sector coordinates (1e12 m range) and the
  world rebases onto discrete integer sectors (`astra_world` rebase path), which is the
  engineered equivalent of v1's per-draw camera-relative subtraction. The camera is
  permanently at the local origin in render space.
* Render-space math stays float32. Shader-level opt-outs that bypass the local frame —
  triplanar materials, `world_vertex_coords`/`skip_vertex_transform`, world-space
  `GPUParticles3D` — still jitter at planetary offsets and are forbidden in city and
  orbital shaders. Precision numbers to design against, in a world-frame float: float32
  ULP is ~0.06 mm at 1 km, ~4 mm at 50 km and ~62 mm at 1000 km from origin — which is
  why everything beyond the local frame goes through sector rebasing and the physics
  rules of 2.3, not raw world floats.
* **Instance transforms are never world-space floats.** Instance buffers store
  sector-local float32 positions with a double-precision sector origin; the vertex
  shader applies a per-frame origin delta (`P_render = float32(P_obj − P_origin) −
  float32(Δframe)`), so an instance's precision budget is the sector size, not the
  planet radius. A city block never shears against its collision shell because both
  derive from the same sector-local origin, and no CPU readback is needed to rebase —
  the delta is a shader constant.

### 2.2 Planet geometry

* The planet is a **voxel-SDF chunk planet** (`astra_voxel`): spherical SDF with
  Surface Nets / Dual Contouring, LOD 0–6 rings, and boundary skirts that already hide
  T-junction cracks between rings. `CarveSphere`/`AddSphere`/`RestoreSphere` edits stand
  in for v1's "hero footprint carving".
* Local up and surface basis come from `AstraGravityServer` (`GetUp` / `GetSurfaceBasis`),
  which also serves multi-planet scenes.
* Rigid city blocks do not bend with curvature; foundations extend downward as skirts.
  The sagitta at planetary radii is millimetres per city block — the skirt budget is a
  few metres and absorbs curvature plus terrain noise.
* The cube-sphere survives **as data, not geometry**: the PCG addressing lattice
  (section 3.2) uses six cube-face UV spaces because they are distortion-bounded and
  tileable. No quadtree geometry system is built.

### 2.3 Physics precision — PhysX 5 per-SOI

* PhysX 5 (`modules/godot_physx`) is float32-only; this is accepted. Each Sector of
  Interest (SOI) runs its own PhysX scene in a **sector-rebased local frame**: entity
  transforms enter the scene relative to the sector origin (double-precision absolute
  position kept by `AstraGalaxyServer`), so float32 ULP never grows with distance from
  "the origin" — there is no single origin.
* SOI handoff (`astra_world` sector rebase + `AstraGalaxyServer` SOI plumbing) transfers
  dynamic entity state across sector borders; handoff uses the same quantized local-frame
  convention as the netcode (section 6).
* **Contact continuity across a rebase is explicit.** A body crossing an SOI boundary is
  re-seated in the destination frame from the canonical sector transform; accumulated
  contact manifolds, joint state and ragdoll articulation are rebuilt, never carried.
  Acceptance test: a vehicle resting on a curb at the boundary must not re-capture
  contacts with a visible pop, and a ragdoll mid-fall must land in the same pose in
  both frames.
* Static-world colliders (terrain chunks, building shells) are generated per chunk from
  the same integer contract (section 3) and activated by significance. Interior colliders
  are significance-gated (section 4.2) so 1e5 tower interiors never sit active at once.
* Double-precision Jolt (`JPH_DOUBLE_PRECISION`, available in the fork's
  `jolt_physics` module) is the documented fallback if a per-SOI float32 case is ever
  proven insufficient. It is not the plan.

---

## 3. The canonical integer generation contract

This section replaces v1 §3 and is the load-bearing amendment.

### 3.1 Contract

All placement decisions are computed in **integer or fixed-point arithmetic**. Floating
point may be used for render-side transforms only, never for a decision at a
discontinuity. Rules:

1. Every threshold decision (slope, mask value, exclusion SDF, density) quantizes its
   input onto an integer sample lattice *before* comparing. No raw float comparisons.
2. The placement algorithm is a pure function of
   `(planet_seed, region_id, content_version)` — never of camera position, render LOD,
   quadtree/subdivision state, or wall-clock.
3. The C# implementation (`astra_pcg` managed side) is the reference. Any GPU port must
   reproduce it exactly (integer ops only) or confine itself to render-only decoration
   (3.6).
4. Each region's generator emits a **digest** (hash of the placed-instance list). Digests
   are computed at generation, checked on region load, and exchanged on netcode join
   (section 6.2). A digest mismatch is a hard error, not a silent divergence.

### 3.2 Addressing — hierarchical integer IDs

The v1 spatial hash of float coordinates is replaced by discrete hierarchical IDs:

```text
module_id = (planet_id, face, cell_x, cell_y, subcell, slot)
```

* Six cube faces, each an integer lattice of cells at fixed resolution (resolution is a
  content-versioned constant, not a runtime choice).
* Sub-cells subdivide cells at fixed integer ratios; a building's archetype, floor count,
  tint, and clutter derive from an integer hash of its `module_id` and the planet seed.
* Region IDs are lattice-aligned rectangles (or voxel-chunk-aligned volumes), so region
  regeneration is deterministic and partial.
* Because IDs never touch floats, a 1-ULP difference in any intermediate transform
  cannot change what exists in the world.

### 3.3 Global lattice and cell ownership

* Each point of the planet surface belongs to exactly one lattice cell (half-open
  interval rules at cell borders; face borders owned by exactly one face via a fixed
  tie-break rule). Adjacent regions therefore cannot double-place or gap a building on a
  shared border.
* Generation never samples "the neighbour patch's" state: border continuity is achieved
  because both sides evaluate the same pure function on the same lattice, not because
  patches exchange data.

### 3.4 Biome and zoning masks

* Global masks (urban density, zoning, height, hero exclusion SDFs) are **streamed
  tiles**, not resident globals: a 16k²/face RGBA layer is ~1 GB per face, a 4k²/face
  layer ~67 MB per face (~400 MB across six faces) — both stream with mip/tile
  management like any other asset. The always-resident composite (orbital night-lights,
  height, normal) is budgeted at ≤ 100 MB total.
* Mask sampling is **mip-locked**: every LOD and every machine samples the same mip
  chain for a decision, so a coarser render LOD cannot flip a zoning classification.
* Street-scale decisions need ~8–16 m effective texel alignment; orbital-resolution
  masks (v1's 16k/face ≈ hundreds of metres/texel) are for zoning *coarse structure*
  only and are refined by region-authored detail layers where density matters.

### 3.5 Assembly — grammars, not free WFC

* Buildings are stackable archetypes: `[Foundation] + N × [Mid-Section] + [Roof/Spire] +
  [Props/Signage]`, assembled from the kit library onto lattice slots
  (C# grammar rules over `ScatterAssemblyAsset`-style outputs). `N`, tint, and clutter
  come from the integer hash of 3.2.
* **WFC is off by default.** Parallel wave-function collapse is scheduler-nondeterministic
  and has exponential worst cases. If a constrained-fill case ever justifies WFC, it runs
  as a serialized, integer-indexed collapse schedule per region with frozen border
  bands — never as a parallel GPU pass.
* Arteries and transit splines are assigned to regions by integer parameter-segment
  rules (one global double-precision curve definition, integer segmentation), so a road
  crossing a region border cannot double-spawn or kink.
* **Border halos with exact clipping.** A region evaluates neighbour modules within one
  maximum-footprint radius of its border, then clips the result exactly at the border.
  The halo is evaluated, never generated: ownership stays unique (3.3), and a building
  whose footprint straddles a border is emitted once, by its owning cell, with the
  neighbour's evaluation used only to reject overlapping placements.

### 3.6 CPU authority, GPU decoration

* `astra_pcg` (CPU) is the **authority**: it produces instance transform buffers,
  collider descriptions, and the region digest.
* The GPU path (RenderingDevice compute; the fork's `RenderingDevice` exposes
  `draw_list_draw_indirect` and `draw_list_draw_indirect_count`, plus indirect MultiMesh
  storage) may **re-derive render-only variation** — scatter jitter, debris, decals —
  from the same integer spec straight into GPU buffers. It never produces gameplay data;
  nothing authoritative is read back from a GPU-only pass because there is nothing
  GPU-only in the authority path.
* This keeps the v1 dream (GPU-scale scatter, no per-frame readback) while making
  divergence impossible by construction on the authority path.

### 3.7 Runtime budget

* Regions generate asynchronously on worker threads; a dense region's target is
  milliseconds of CPU for placement (instance math at ~1e6 instances/s/core makes this
  realistic), with collider build and instantiation deferred until activation.
* **Procedural towers are data, never Nodes**: MultiMesh/instance-buffer rendering and
  batched collider proxies. Scene-node instantiation is reserved for hero zones.
  This is the difference between a working city and a hitching one.
* **Collision and navmesh are baked per region, keyed by the region digest.** This is a
  bounded, deliberate exception to the data-driven rule: regenerating a dense district's
  collision takes minutes, so collision/navmesh blobs ship like assets and are selected
  by digest, while *placement* stays recipe-generated. The "no mesh-baked artifacts"
  principle survives for geometry and streaming; it never claimed collision data would
  be recomputed on demand.

---

## 4. Streaming and interiors — no portals

v1 §5.3's portal/VisArea system is cut. Its two actual jobs are covered elsewhere:

* *"Interiors are not loaded when outside"* — for procedural towers this is free: an
  interior is a pure function of the seed (kit pieces, shared meshes) and simply is not
  evaluated unless its significance tier says so. `AstraWorldServer`'s significance
  classification (`Critical / High / Medium / UltraFarImpostor / LowCulled`) already
  governs existence by distance and screen contribution.
* *"The skyline outside is occluded when inside"* — a culling problem, handled by the
  significance batch plus Godot occluders (`OccluderInstance3D`). No portal graph.

Rules:

1. **Interiors are static kit assemblies**: shared meshes, deterministic layout, static
   trimesh collision, and a **shared lighting rig per interior archetype** (probe/
   radiance setups authored per archetype; per-room DDGI budgets are reserved for hero
   zones). No unique per-tower interior content exists, so no interior streaming exists.
2. **Collider gating:** interior colliders activate and deactivate with significance
   (the same eviction pattern `astra_world` applies to ragdoll pools). A tower's interior
   collision exists only while a player is near enough for its tier.
3. **Dynamic things inside interiors are entities**, owned by the simulation/net layer —
   not part of the static world and not affected by this section.
4. **Hero zones** (landing zones, spaceports, transit hubs) hold the game's unique
   handcrafted content. They stream as ordinary levels via `LevelStreamer3D` /
   `AstraRegionStore` with entry-trigger load and exit eviction. If one specific hero
   zone ever needs an open-doorway sightline, that zone gets a hand-built solution —
   an interior-design concern, not an engine system.
5. Sealed interiors accept a one-frame pop when a door opens from outside. At city scale
   this is the correct trade; v1's portal machinery bought nothing that survives the
   kit-piece model.

---

## 5. Rendering — the LOD cascade

### 5.1 Tiers keyed on screen size

Tier membership keys on **projected screen size**, never on distance alone (v1's
distance bands left a 5–20 km altitude gap where no tier had adequate texel density).

* **Orbital tier:** the city is a shader — planetary virtual texture/clipmap ground,
  emissive night-light grids, parallax high-rises on the orbital composite
  (`astra_atmosphere` supplies the planetary frame). The emissive night grid is
  generated **from the same lattice** as the buildings (section 3.2), so descent can
  never show lights that do not belong to a footprint.
* **Silhouette tier (city against the limb):** a surface shader cannot occlude sky, so a
  city seen edge-on from orbit needs a rendering answer at 5–50 km extent: coarse
  silhouette meshes built from the lattice's occupied cells (one merged, monotone mesh
  per region at impostor-cluster scale), blended with the orbital shader by view angle.
  This is the tier v1 lacked entirely.
* **Impostor tier:** block-scale cards from the fork's 8-band impostor packer, using
  **archetype-shared atlases**. Per-unique-block atlases are forbidden by budget:
  1e5 unique deterministic blocks at block-atlas resolution is hundreds of GB, and even
  one 1024²×64-view BC7 atlas is ~67 MB per subject; a 10,000 km² city at 2 km clusters
  would hold ~17 GB if every cluster were unique. Per-building variation is preserved
  by parameterizing the archetype (tint, spire height band, clutter mask), not by
  unique captures.
* **Mesh tier:** full kit modules via MultiMesh + indirect draw, HiZ/occlusion culled.

### 5.2 Mid band

A planetary **virtual texture / clipmap layer** carries city ground, zoning colour, and
emissive detail between the orbital composite and the impostor band. This closes the
gap the audit found; it is the one genuinely new renderer system in v2.

### 5.3 Transitions

Dithered cross-fades with hysteresis between all three tiers (`AstraLodGroup` already
provides screen-size LOD with hysteresis and an EMA budget). No hard tier cuts: a
descending camera must not sweep a popping ring through the city.

### 5.4 Culling and shadows

* GPU occlusion culling (HiZ) for the instanced tier; urban canyons are the canonical
  occlusion case. Indirect draws fix draw-call count, not fill/overdraw, so the
  occlusion pass is mandatory, not optional.
* **Material variants are per-instance data, not draw calls.** Tint, decals and variant
  ID fold into instance attributes so draw count scales with kit *shape* count, not
  shape × material combinations (target: well under 1,000 draws before shadows).
* Shadows: near-field cascaded maps over the active street set; impostor and orbital
  tiers are unshadowed by design (their shading implies ambient occlusion). Static city
  shadow pages are cached and reused — the geometry does not move, so re-rendering the
  whole cascade every frame is rejected.
* Street-level visible set is ~1e3 blocks → 1e5–1e6 module instances, which is inside
  MultiMesh + indirect budgets. (v1's "millions of visible buildings" overstated by
  10–100x; the budgets in this section are the corrected ones.)

---

## 6. Networking — single authority, verified determinism

### 6.1 Base stack

`Astra.Net` as it exists: server-authoritative ECS, `ENetAstraTransport`,
`ClientPredictionBuffer`, `SnapshotInterpolator`, XOR-RLE `NetDeltaCodec`,
`TieredInterestFilter`. Dynamic entities (players, ships, NPCs, physics props) replicate
normally; positions use quantized sector-local float32 (24 B/vector world-frame floats
are never sent).

### 6.2 Zero-bandwidth static geometry — restated honestly

The server never streams procedural building positions *because it does not have to
trust the client's version of them*:

1. Server and client both run the canonical CPU generation (section 3); the server's
   copy is authoritative for collision, line-of-sight, and navmesh — the anticheat
   posture v1 wanted but could not justify.
2. On join, the server sends per-region **digests**. A matching digest means the client's
   locally generated region is identical; nothing is streamed.
3. A mismatched digest (version skew, kit hotfix, tampering) falls back to streaming the
   server's baked instance list for that region. Determinism is verified, not assumed.
4. Without step 2–3 the claim is unfalsifiable; with them it is a real bandwidth win
   (~40 MB of static placement per dense city that never crosses the wire in the common
   case).

### 6.3 Versioning and persistence

* Stable content-addressed IDs: `(region_id, content_version, module_id)`. Entities and
  artist deltas anchor to these; after a `content_version` bump, anchors re-resolve by
  module role and position band, and unresolvable anchors surface as reviewable
  conflicts rather than silent loss.
* A hotfix bumps the digests of the regions it touches — never a full-planet
  regeneration event. Rolling deploys tolerate mixed versions per region because each
  region's digest names its exact content.
* **World manifest.** A signed manifest maps region → content hash → kit-set version.
  Deprecated kits stay installed until every region still referencing them is re-baked,
  and the manifest is what lets mixed old/new content coexist safely during rolling
  deploys. Without the manifest, `content_version` is a convention, not a contract.

---

## 7. Server meshing annex (full spec, staged)

v1 §6 named the goal and skipped the mechanism. The mechanism is its own workstream,
staged so the game ships before it is finished:

1. **Stage 1 — static jurisdictions.** Fixed server ownership of coarse regions with
   entity handoff at borders only. This is the tier of meshing with shipped industry
   precedent (CIG: static meshing live since Dec 2024; quasi-dynamic still in internal
   testing as of 2026). Design target for `Astra.Net` + `AstraWorldServer`.
2. **Stage 2 — dynamic subdivision.** Requires, each as its own design doc before
   implementation:
   * entity migration protocol (serialize → transfer → commit, asynchronous by design);
   * cross-border physics arbitration (projectiles, hit validation, capital ships
     straddling a boundary), including a **shared static-collision arbiter**: a hit
     computed on DGS-A against geometry owned by DGS-B must resolve against one
     authority, not two;
   * a replication layer with interest management at city scale;
   * per-city internal subdivision (a dense city on one DGS recreates the single-server
     bottleneck v1 existed to remove);
   * a fast-mover transit answer (predictive pre-migration or a transit layer — at
     quantum speeds a ship crosses a hemisphere jurisdiction in tens of milliseconds);
   * persistence deltas that survive handoff (section 6.3 anchoring), including
     **aggregate handoffs** — a crewed ship with cargo, attachments and crew roster is
     one transfer unit, not N independent entity migrations.

---

## 8. Summary comparison: v1 vs v2

| Layer | v1 | v2 |
| :--- | :--- | :--- |
| World geometry | Cube-sphere quadtree (`float64`) | Voxel-SDF chunk planet (`astra_voxel`); cube-face lattice as data only |
| Coordinates | float64 world + camera-relative float32 | `precision=double` builds + discrete sector rebasing (`AstraGalaxyServer`) |
| Physics | "64-bit physics" | PhysX 5 per-SOI, sector-rebased float32 scenes; Jolt-double documented fallback |
| Generation | GPU-only scatter, no readback, hash of float coords | Canonical integer contract, hierarchical integer IDs, CPU authority + GPU decoration, per-region digests |
| Assembly | WFC / grammars, unspecified determinism | Stackable archetype grammars; WFC off by default |
| Houdini | Live microservice bridge | Cut; hero zones authored in-editor, Houdini at most an offline kit exporter |
| Interiors | VisArea/portals, nested containers | Kit assemblies + significance tiers + collider gating; hero zones stream as levels |
| Streaming unit | Nested 3D object containers | `AstraWorldServer` significance tiers + `ComputeStreamingChunks3D` + `AstraRegionStore` |
| Rendering | Distance-banded LODs, unique-block impostors | Screen-size-keyed tiers (orbital shader → limb silhouette → archetype impostors → mesh), planetary virtual-texture mid band |
| Networking | "Zero-bandwidth, server meshing" | Verified determinism (digests + fallback), single-authority `Astra.Net`, staged meshing annex |

---

## Appendix A: Decision log (2026-12-08)

1. **Verdict bar:** paper consistency + fork realism, all layers weighted equally.
2. **Determinism substrate:** canonical integer spec with per-region hash checkpoints
   (over CPU-authority-only and server-streamed alternatives) — the only option that
   keeps zero-bandwidth static geometry while giving the server an authoritative world.
3. **Physics:** PhysX 5 per-SOI sector-rebased float32 scenes.
4. **Planet geometry:** adopt the fork's voxel-SDF planets; drop the cube-sphere
   quadtree geometry; keep the cube-face lattice as the PCG addressing scheme.
5. **Interiors:** no portal/VisArea system; kit-piece interiors governed by significance
   tiers, gated colliders, and per-archetype lighting rigs.
6. **Houdini:** cut section 4 of v1 entirely.
7. **Netcode:** full dynamic meshing spec as a staged annex (ambitious road, knowingly
   chosen over static-only).

## Appendix B: Audit risk register (two runs, condensed, with v2 dispositions)

Rows B1–R10 come from the first audit run; B7–B9 and R11–R15 were added by the second
run (new model, same document, same verdict).

| ID | Severity | Finding (v1) | v2 disposition |
| :--- | :--- | :--- | :--- |
| B1 | Blocker | Cross-vendor bit-exact GPU generation impossible | Resolved: integer contract, CPU authority (3.1, 3.6) |
| B2 | Blocker | Zero-bandwidth contradicts server validation | Resolved: server runs canonical generation; digests + fallback (6.2) |
| B3 | Blocker | Generation coupled to runtime quadtree; per-leaf grids don't tile | Resolved: global lattice, ownership rules, LOD-independent generation (3.2, 3.3) |
| B4 | Blocker | Collision/navmesh/lighting for procedural buildings unarchitected | Partially resolved: server-side generation (6.2), HordeNav flow fields for streets, per-archetype lighting rigs (4); street navmesh design still open |
| B5 | Blocker | No portal/VisArea system in Godot 4.8 or the fork | Dissolved: portals cut; significance-gated colliders + hero-zone level streaming (4) |
| B6 | Blocker | PhysX 5 is float32-only; "64-bit physics" false | Resolved: per-SOI rebasing (2.3) |
| R1 | Risk | Impostor economics; 5–20 km band with no adequate tier | Mitigated: archetype-shared atlases, screen-size keying, virtual-texture mid band (5.1, 5.2); texel budgets still to be measured |
| R2 | Risk | Server meshing asserted, not solved | Accepted knowingly: staged annex (7); hardest open work |
| R3 | Risk | `Hash(floor(x,y,z))` anti-pattern | Resolved: hierarchical integer IDs (3.2) |
| R4 | Risk | WFC nondeterministic in parallel pass | Resolved: grammars default; WFC only serialized (3.5) |
| R5 | Risk | Version drift, unstable IDs, hotfix = full-world event | Mitigated: stable anchors, per-region digests (6.3); anchor re-resolution rules need implementation |
| R6 | Risk | Houdini section self-contradictory; no fork integration | Resolved by cut (Appendix A.6) |
| R7 | Risk | On-the-fly vs streamed contradiction; instantiation is the real bottleneck | Resolved: containers carry recipes; towers are data, never Nodes (3.7) |
| R8 | Risk | Mask resolution/streaming/mip flipping | Mitigated: streamed tiles, mip-locked sampling (3.4); tile budget to be measured |
| R9 | Risk | Cracks, transitions, culling/shadows unspecified | Partially resolved: voxel skirts (2.2), cross-fades (5.3), culling/shadow spec (5.4); shadow budget to be measured |
| R10 | Risk | GPU float32 jitter via shader opt-outs | Mitigated: opt-outs forbidden in city/orbital shaders (2.1) |
| B7 | Blocker | No aggregate tier for a skyline against the limb | Resolved: silhouette tier (5.1) |
| B8 | Blocker | No determinism/version contract beyond convention | Resolved: signed world manifest + kit-deprecation policy (6.3) |
| B9 | Blocker | Camera-relative rendering vs persistent float32 instance buffers | Resolved: sector-local instances + shader origin delta (2.1) |
| R11 | Risk | Material-variant draw explosion; static shadow cost | Mitigated: per-instance variants, cached static shadow pages (5.4) |
| R12 | Risk | Dense-district collision regen takes minutes | Accepted: baked hash-keyed collision/navmesh blobs (3.7) |
| R13 | Risk | Grammar borders duplicate or clip buildings | Resolved: halo rule with exact clipping (3.5) |
| R14 | Risk | Mask residency (~400 MB–1 GB per layer per face) | Budgeted: streamed tiles, ≤ 100 MB always-resident (3.4) |
| R15 | Risk | Meshing: no shared arbiter, no aggregate handoff | Specified in annex (7) |

## Appendix C: Audit anchors

External anchors used by the audit, cited as public references: CIG static server
meshing (live Dec 2024) and quasi-dynamic meshing (in internal testing, 2026); CIG
Genesis/Starchitect generating at authoring time over a modular kit library; the
Turbulent "Mighty Bridge" editor↔Houdini tool (EPC 2024); Epic's UE5 PCG determinism
guidance (integer snapping) and UE5 GPU PCG performing CPU readbacks for gameplay data.
In-engine facts were verified against the fork's source (`SConstruct` double-precision
option, `rendering_device.h` indirect draw entry points, `jolt_physics/SCsub`
`JPH_DOUBLE_PRECISION`, `astra_world`/`astra_pcg`/`astra_net` module docs).

The second audit run added: CIG's ArcCorp/Lorville are substantially handcrafted
(artist breakdowns are public), and expanded multi-server meshing was demonstrated at
CitizenCon 2025 but is not shipped — the doc's analogies were weakened accordingly.
