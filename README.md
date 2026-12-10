# Ad Astra Engine (`astra-engine`)

Custom **Godot 4.8 `.NET` / Mono** engine fork featuring:

- **`Astra.Mcp` 2.0 (`modules/astra_mcp/`)** — Pure stateless MCP `2026-07-28` server, Code Mode 2.0, `io.modelcontextprotocol/tasks`, MRTR `input_required`, SSE `subscriptions/listen`, Unity-style `AstraMcp` C# API, and `astra_mcp_*` native telemetry/capture C++ ABI.
- **`Astra.Audio` (`modules/astra_audio/`)** — Vercidium CPU acoustic raytracing, OpenAL Soft HRTF spatial playback, `SoundCue` graph compiler (`DspSynth`), and `AstraSoundCueMcp` / `AstraDspMcp` packs.
- **`Astra.Dsp` (`modules/astra_dsp/`)** — Native C++17 `BubbleGunSynth`, 4-bus Mick Gordon `DoomParallelRig`, 48-band `ResonantToneFilterBank`, and WAV bake (`astra_dsp_*` ABI).
- **`Astra.HordeNav` (`modules/astra_horde_nav/`)** — Multi-channel C++ Dijkstra flow fields, lock-free 2D spatial hashing, and fused crowd steering (`astra_horde_*` ABI + Unity-style `AstraHordeNav` API).
- **`Astra.UI` (`modules/astra_ui/`)** — Low-latency *s&box*-style retained UI engine: Meta Yoga v3.2.2 C++ Flexbox layout, CSS cascade & transitions, direct `RenderingServer` + `Font` rendering, `AstraUIRoot` (`Node2D` + `.css` hot-reload), C# `Astra.UI` runtime, and `Astra.UI.Razor` compile-time `.razor` source generator.
- **Native Performance ABIs** — `modules/astra_animation/` (`Skeleton3D` batch pose/transform v1/v2) and `modules/astra_physx_abi/` (batched PhysX raycasts, joint drives, and articulation ragdolls).
- **World & Rendering** — NVIDIA PhysX 5 (`modules/godot_physx/`), `osc_gi` radiance cache + DDGI + Path Tracing, Intel XeSS 3.0.2 & AMD FSR (`use_xess=yes use_fsr3=yes`), native `WindServer` & `Weather` (`modules/weather/`), `level_streaming`, `texture_streaming`, and built-in PS3 XMB theme & particle overlay.
- **PhysX 5 MPM Fluid (`PhysXParticleFluid3D`)** — Cohesive MPM `BlobAttractors` (`binding = 16`, `std430`, `1040 B`) plus voxel SDF collision and multi-point emission for merging, stretching, and tearing isosurface water.
- **Astra.Voxel (`modules/astra_voxel/`)** — Spherical SDF planets with `CarveSphere` / `AddSphere` / `RestoreSphere` (`ASTRA_VOXEL_RESTORE_SPHERE = 2`) edits that losslessly restore the natural base snapshot.
- **Astra.Ai (`modules/astra_ai/`)** — `AstraAiCollective.TrySplit` / `Merge` biomass budgeting with multi-slot utility behaviors (`AiBehaviorSlots`) for swarms, slimes, and Shapeshifter destabilization.

## Offline Documentation Stack (`docs/`)

Open [docs/index.html](docs/index.html) directly in any browser (`file:///`) or read the plain-text mirrors:

- **Offline HTML Manual:** [docs/index.html](docs/index.html) (+ `docs/pages/*.html`, instant offline search, SVG diagrams)
- **Plain-Text Mirrors:** [docs/txt/](docs/txt/) & all-in-one bundle [docs/astra-engine-all.txt](docs/astra-engine-all.txt)
- **Regenerate Offline Docs:** `uv run python docs/build_docs.py` deterministically rebuilds `docs/pages/*.html`, the search index, and the `docs/txt/` + `docs/astra-engine-all.txt` mirrors
- **Build & Upstream Sync Runbook:** [ASTRA_BUILD.md](ASTRA_BUILD.md)
