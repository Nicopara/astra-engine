<p align="center">
  <img src="misc/logo/astra_logo.svg" alt="Ad Astra Engine" width="480">
</p>

<h1 align="center">Ad Astra Engine</h1>

<p align="center">
  A custom <strong>Godot 4.8 .NET / Mono</strong> engine fork for ambitious 3D games and simulations.
</p>

Ad Astra Engine (`astra-engine`, version 0.11.0) is a fork of Godot 4.8 that combines upstream Godot with three layers of custom work:

- **Godot 4.8 (.NET / Mono)** — the upstream editor, Forward+ renderer, scene system, and C# bindings.
- **[Diginaat/godot](https://github.com/Diginaat/godot)** — OSC-GI on-surface radiance cache GI, DDGI, NVIDIA path tracing, DLSS / Streamline integration, and Intel XeSS / AMD FSR3 upscaling.
- **[uno1982/godot](https://github.com/uno1982/godot)**'s `modules/godot_physx/` — a PhysX 5 implementation of Godot's `PhysicsServer3D`, adapted for Godot 4.8, with GPU rigid-body dynamics, MPM fluids, cloth, destruction, Flow, water and more.
- **Astra modules (`modules/astra_*`)** — native C++ `ClassDB` / GodotSharp modules and in-process C ABIs with `.NET 10` managed SDKs for audio, DSP, animation, physics batching, voxel planets, AI and crowd navigation, UI, networking, particles, VFX, procedural content and tooling.
- **Ad Astra branding** — the pure-black splash, Ad Astra icons, and the built-in PS3 XMB-style editor overlay.

**Who it is for:** teams and solo developers building large-scale 3D games and simulations in Godot with C#/.NET, who want production-grade physics, ray-traced lighting and path tracing, streaming worlds, and ready-made engine subsystems with a C#-first API. This fork is the engine behind the Ad Astra game stack; if you just need stock Godot, upstream Godot is the simpler choice.

**Status:** DDGI support is not fully baked — probe GI is still experimental.

## Features

### Rendering, lighting and upscaling

- **OSC-GI + DDGI** — on-surface radiance cache GI (`modules/osc_gi/`, in development) with two-level primary/secondary radiance entries that reuse the renderer's ray-tracing state, `DDGIVolume` probe GI, budgeted `ReflectionProbe` updates, and `PlanarReflector3D`. DDGI support is not fully baked yet — probe GI is still experimental.
- **NVIDIA path tracing** — `RenderForwardClusteredPT` with DLSS Super Resolution, Ray Reconstruction and Reflex through Streamline (`use_streamline=yes`).
- **Upscalers** — Intel XeSS 3.0.2 (`use_xess=yes`) and AMD FidelityFX FSR (4.1.2 / 3.1 / 2.x, `use_fsr3=yes`, `fsr_version=auto`) in `ViewportScaling3D`, next to DLSS and FSR 2.2; the SDK runtime libraries are loaded dynamically and fail soft when absent.
- **PS3 XMB editor theme** — the built-in `EditorPs3Overlay` particles/theme overlay and Ad Astra editor branding.

### Physics

- **PhysX 5 (`modules/godot_physx/`)** — full `PhysicsServer3D` backend with CPU rigid bodies and GPU dynamics on NVIDIA hardware: `PhysXParticleFluid3D` / MPM fluid (cohesive `BlobAttractors`, Vulkan MLS-MPM isosurfaces, voxel SDF collision, multi-point emission), chunked sliding-window water and `PhysXBuoyancy3D`, skinned cloth and groom, Blast destruction, Flow smoke/fluid, vehicles, `PXTGI3D`, sky/atmosphere and more.
- **`astra_physx_abi`** — batched PhysX raycasts, body sync and joint drives, and articulation ragdolls (`astra_physx_*` C ABI) for hot loops in C#.

### World, streaming and weather

- **`astra_world`** — 6-plane frustum culling with 5-tier significance, 2D/3D chunk streaming with hysteresis and lookahead, an O(1) offline virtual simulation graph, VFX pooling and shader prewarming.
- **Streaming** — `level_streaming` (cell-based 3D level residency with editor/export plugins) and `texture_streaming` (GPU texture mip/residency budgets).
- **Weather and wind** — `WindServer` global wind sampled by CPU code, PhysX cloth and shaders; `WindZone3D` / `WindReceiver3D`; `Weather` profiles and modular rain, haze, motes, lightning, sky, lighting and sound effects.
- **Procedural worlds** — `astra_voxel` spherical SDF planets with Surface Nets / Dual Contouring meshing, CSG edits and `.avox`/`.acaps`/`.awtr` persistence; `astra_atmosphere` 3D spherical planet atmospheres with Coriolis jet streams and aerodynamic re-entry heating; `astra_pcg` deterministic point-graph scatter with 3-tier MultiMesh assembly; `astra_lod` adaptive LOD, 8-band impostors and terrain/foliage streaming helpers; `astra_fire` sparse gravity- and wind-coupled fire propagation.

### Audio

- **`astra_audio`** — OpenAL Soft HRTF spatial playback (EAX reverb, low-pass occlusion), runtime acoustic geometry (boxes, voxels, colliders), `AstraAudioServer` with `AstraAudioSource3D` / `AstraAudioListener3D` / `AstraAudioGeometry3D`, and the `SoundCue` managed graph compiler (`AstraSoundCue`, `AstraSoundClass`, `AstraSoundCueCompiler`). Vercidium Audio CPU raytracing is an optional integration: it is off by default and its SDK is not shipped (see [modules/astra_audio/README.md](modules/astra_audio/README.md)).
- **`astra_dsp`** — native C++17 procedural synthesis and DSP: 16-voice `BubbleGunSynth`, 4-bus `DoomParallelRig`, 48-band `ResonantToneFilterBank`, fused blocks and offline WAV bake.

### Gameplay, AI and UI

- **AI and crowds** — `astra_ai` (utility AI, 7-modality perception, hazard-aware 3D EQS, behavior trees, collectives with token/biomass budgets, 4-tier AI LOD) and `astra_horde_nav` (multi-channel Dijkstra flow fields, lock-free 2D spatial hash, fused crowd steering).
- **Animation** — `astra_animation` v2 batch pose/transform ABI, `AstraPoseWarping3D` (orientation/stride warping, ground adaptation, foot locking), kinematics solvers (spring chains, twist bones, FK retargeting, two-bone IK, traversal) and `.NET` animation blueprints with state machines and 2D blend spaces.
- **Game feel** — `astra_feel` trauma shake, hitstop, slow-mo with audio pitch warp, FOV/recoil kicks, haptics and sphere-blast impulses.
- **Networking** — `astra_net` server-authoritative ECS replication over `Arch.Core.World` and Godot's `ENetMultiplayerPeer`, with a C++ XOR-RLE delta + quaternion codec, a Roslyn `[NetComponent]` generator, prediction/interpolation, tiered interest filtering and a network simulator.
- **UI** — `astra_ui` *s&box*-style retained UI engine: Meta Yoga v3.2.2 Flexbox, CSS cascade/custom properties/transitions/keyframes/`@media`, direct `RenderingServer` + `Font` rendering, `AstraUIRoot` with `.css` hot-reload and Frame-Gen HUD isolation, the `Astra.UI` runtime, and the `Astra.UI.Razor` `.razor` source generator.

### Particles, VFX and tooling

- **`astra_particles`** — SoA ECS particle engine, `WorkerThreadPool` simulation, forces/turbulence/vortex/attractors, plane collision, sub-emitters, quality budgets, batched PhysX raycast collision, `MultiMesh` batching, and the `ParticleAudit` editor tab.
- **`astra_vfx_sandbox`** — zero-dependency headless C++20 VFX SDK, `.astravfx.json` bundles (GLSL/SPIR-V + pipeline metadata), live `RenderingDevice` `AstraVfxCompositorEffect` runtime, `AstraVfxInstance3D` with flipbook fallback, and an atlas/SPIR-V baker.
- **`astra_mcp` (Astra.Mcp 2.0)** — stateless MCP `2026-07-28` server, Code Mode 2.0, `io.modelcontextprotocol/tasks`, MRTR `input_required`, SSE `subscriptions/listen`, Unity-style `AstraMcp` C# API, and the `astra_mcp_*` native telemetry/capture ABI.
- **Managed .NET 10 SDKs** — `Astra.Mcp`, `Astra.UI`, `Astra.Dsp`, `Astra.HordeNav`, `Astra.Animation`, `Astra.Ai`, `Astra.Voxel`, `Astra.Lod`, `Astra.Feel`, `Astra.Net`, `Astra.Particles`, `Astra.Atmosphere`, `Astra.Pcg`, `Astra.VfxSandbox`, `Astra.Vehicle`, plus MCP packs and managed fallbacks when a native ABI is unavailable.

## Modules

| Module | Path | What it provides | Integration |
| --- | --- | --- | --- |
| **Astra.Mcp** | `modules/astra_mcp/` | Stateless MCP 2.0 (`2026-07-28`), Code Mode 2.0, tasks/SSE, Unity-style `AstraMcp` C# API, native telemetry/capture ABI | `Astra.Mcp.csproj` + `astra_mcp_*` + C# |
| **Astra.Audio** | `modules/astra_audio/` | OpenAL Soft HRTF playback, runtime geometry, Unity-like `AstraAudioSource3D`/`AstraAudioListener3D`, SoundCue graph compiler, optional Vercidium raytracing (SDK not shipped, off by default) | Native C++ `ClassDB`/GodotSharp + `Astra.Audio.csproj` |
| **Astra.Dsp** | `modules/astra_dsp/` | 16-voice `BubbleGunSynth`, 4-bus `DoomParallelRig`, 48-band `ResonantToneFilterBank`, fused pipeline and WAV bake | `astra_dsp_*` + `Astra.Dsp.csproj` |
| **Astra.HordeNav** | `modules/astra_horde_nav/` | Multi-channel Dijkstra flow fields, lock-free 2D spatial hash, fused crowd steering | `astra_horde_*` + `Astra.HordeNav.csproj` |
| **Astra.UI** | `modules/astra_ui/` | Yoga v3.2.2 Flexbox, CSS cascade/transitions/keyframes/`@media`, direct `RenderingServer` rendering, `AstraUIRoot` hot-reload, `Astra.UI` runtime, `Astra.UI.Razor` generator | `astra_ui_*` + `Astra.UI.csproj` + `Astra.UI.Razor.csproj` |
| **Astra.Animation** | `modules/astra_animation/` | v1/v2 `Skeleton3D` batch pose/transform C ABI, `AstraPoseWarping3D`, spring/twist/retarget/IK/traversal kinematics, animation blueprints and 2D blend spaces | `astra_animation_*` + `Astra.Animation.csproj` + `ClassDB` |
| **Arch PhysX ABI** | `modules/astra_physx_abi/` | Batched PhysX raycasts, body sync, joint drives, articulation ragdolls | `astra_physx_*` C ABI |
| **Astra.Voxel** | `modules/astra_voxel/` | Spherical SDF planets, Surface Nets / Dual Contouring QEF meshing, heightfield fast path, capsule CSG edits with `RestoreSphere`, `.avox`/`.acaps`/`.awtr` persistence, biomes and grass scatter | `astra_voxel_*` + `Astra.Voxel.csproj` |
| **Astra.Ai** | `modules/astra_ai/` | Utility AI, 7-modality perception, hazard-aware 3D EQS, behavior trees, `AstraAiCollective` split/merge budgets, 4-tier AI LOD | `astra_ai_*` + `Astra.Ai.csproj` |
| **Astra.Vehicle** | `modules/astra_vehicle/` | Managed-only pure .NET vehicle core: parts, constructs, mating, snap search and stats over Arch ECS data and `System.Numerics` | `Astra.Vehicle.csproj` (not compiled into the engine) |
| **Astra.World** | `modules/astra_world/` | `AstraWorldServer` (frustum culling, 5-tier significance, 2D/3D chunk streaming, ragdoll eviction), `AstraVirtualSimServer` (O(1) catch-up + 5 Hz virtual graph), `AstraVfxPool3D`, `AstraShaderPrewarmer3D` | Native C++ `ClassDB`/GodotSharp |
| **Astra.Lod** | `modules/astra_lod/` | Screen-size LOD hysteresis, EMA frame-time budget scaling, 8-band impostors, terrain heightfield + ground snap, foliage concealment grids, `AstraLodGroup` | `astra_lod_*` + `Astra.Lod.csproj` |
| **Astra.Feel** | `modules/astra_feel/` | Trauma shake, hitstop, slow-mo/time scale, FOV and recoil kicks, controller haptics, `AstraFeelCue`, sphere-blast impulse batches | `astra_feel_*` + `Astra.Feel.csproj` |
| **Astra.Fire** | `modules/astra_fire/` | Sparse SoA fire propagation in `AstraSpatialHash3D`, gravity buoyancy, wind plume spread, PhysX fluid water/fuel interaction, embers | Native C++ `ClassDB`/GodotSharp + `Astra.Fire.csproj` |
| **Astra.Atmosphere** | `modules/astra_atmosphere/` | 3D spherical planet atmospheres (Earth/Mars/Titan/Moon + custom), Rayleigh/Mie/ozone sampling, Coriolis jet-stream winds, aero + Sutton-Graves re-entry heating | `astra_atmosphere_*` + `Astra.Atmosphere.csproj` |
| **Astra.Net** | `modules/astra_net/` | Server-authoritative ECS multiplayer: XOR-RLE delta/quantized snapshots, `[NetComponent]` Roslyn generator, ENet transport, prediction/interpolation, tiered interest filtering, network simulator | `astra_net_*` + `Astra.Net.csproj` |
| **Astra.Pcg** | `modules/astra_pcg/` | Deterministic point-graph scatter (material/altitude/noise masks, spatial-hash self-pruning, parent exclusion, sub-scatter) feeding 3-tier MultiMesh + far impostor assembly | `astra_pcg_*` + `Astra.Pcg.csproj` |
| **Astra.Particles** | `modules/astra_particles/` | SoA ECS particles, `WorkerThreadPool` simulation, forces/attractors, collision, sub-emitters, quality budgets, `MultiMesh` batching, `ParticleAudit` editor tab | `astra_particles_*` + `Astra.Particles.csproj` + `ClassDB` |
| **Astra.Core** | `modules/astra_core/` | `AstraGravityServer` (multi-planet radial gravity + oriented gravity boxes), `AstraLocomotionSolver`, `AstraBallisticsServer`, `AstraSpatialHash3D`, `AstraClock`, `AstraGpuUniformBus`, `AstraCameraStack`, `AstraRegionStore` | Native C++ `ClassDB`/GodotSharp |
| **Astra.VfxSandbox** | `modules/astra_vfx_sandbox/` | Headless C++20 VFX SDK, `.astravfx.json` bundles, `RenderingDevice` `CompositorEffect` runtime, flipbook fallback, atlas/SPIR-V baker, editor dock | `astra_vfx_sandbox_*` + `Astra.VfxSandbox.csproj` + `ClassDB` |
| **Godot PhysX 5** | `modules/godot_physx/` | PhysX 5 `PhysicsServer3D` backend (CPU + GPU), MPM fluid, water/buoyancy, cloth, Blast destruction, Flow, vehicles, PXTGI/sky; optional SDK (`physx_sdk=`) | Native C++ `ClassDB` + `astra_physx_abi` |
| **OSC-GI** | `modules/osc_gi/` | On-surface radiance cache GI (in development), DDGI, path tracing and upscaler integration; see `modules/osc_gi/AGENTS.md` | Native Vulkan RD |
| **Weather** | `modules/weather/` | `WindServer`, `WindZone3D`, `WindReceiver3D`, `Weather` + `WeatherProfile`/`WeatherLibrary` and modular lighting/sky/rain/haze/motes/lightning/sound effects | Native C++ `ClassDB` + shaders |
| **Level Streaming** | `modules/level_streaming/` | `LevelStreamer3D` / `LevelStreamCell3D` 3D cell residency with editor and export plugins | Native C++ `ClassDB` |
| **Texture Streaming** | `modules/texture_streaming/` | `TextureStreaming` GPU texture mip/residency budgets | Native C++ `ClassDB` |

## Getting started

### 1. Install the prerequisites

- **All platforms:** Python 3.12, SCons with `zstandard` (the repository's commands use `uvx --from scons --with zstandard scons`), Git, and a C++17/20 compiler toolchain plus the usual Godot build dependencies.
- **Windows (primary target):** Visual Studio 2022 (or the Build Tools) with the "Desktop development with C++" workload and the Windows SDK; CMake and Git to build the PhysX SDK; the **.NET 10 SDK** for the C# editor and the managed `Astra.*` assemblies; CUDA Toolkit 12.8 only if you want the PhysX GPU build.
- **Linux:** a working Godot/SCons toolchain and the .NET 10 SDK for the C# editor.

### 2. Set up a Windows development PC (one time)

Run [devtools/setup/setup_dev_windows.ps1](devtools/setup/setup_dev_windows.ps1) from PowerShell in the repository root. It checks the tools, installs SCons and Godot's D3D12 build dependencies, builds the PhysX/Blast/Flow SDKs once with [modules/godot_physx/misc/build_physx.py](modules/godot_physx/misc/build_physx.py), writes the SDK paths into your untracked `custom.py`, and (with `-Build`) builds the editor. See [devtools/README.md](devtools/README.md) for the script reference.

### 3. Build the editor

On Windows, use [devtools/build/build.ps1](devtools/build/build.ps1):

```powershell
devtools\build\build.ps1            # editor
devtools\build\build.ps1 -Mono      # C# (.NET) editor, Mono glue and GodotSharp assemblies
devtools\build\build.ps1 -Target templates -Mono   # .NET export templates
```

The script reads `custom.py` and always builds with `production=yes`, so objects are shared and incremental. The full runbook — including the manual SCons command lines, upstream sync rules, and LWC (`precision=double`) builds — is in [ASTRA_BUILD.md](ASTRA_BUILD.md) and [CUSTOM_BUILD.md](CUSTOM_BUILD.md).

On **Linux**, build the same editor directly with SCons:

```sh
uvx --from scons --with zstandard scons platform=linuxbsd target=editor \
  module_mono_enabled=yes accesskit=no angle=no \
  physx_sdk=/path/to/PhysX -j $(nproc)
```

Omit `physx_sdk=` to build without PhysX (the module is skipped with a notice), and add `use_xess=yes use_fsr3=yes` to compile the XeSS/FSR loaders. The PhysX SDK itself is built out of tree with [modules/godot_physx/misc/build_physx.py](modules/godot_physx/misc/build_physx.py) (see [modules/godot_physx/README.md](modules/godot_physx/README.md)).

### 4. Regenerate Mono glue and GodotSharp assemblies

After changing C++ APIs or `ClassDB` bindings, regenerate the `.NET` glue and assemblies from the built editor:

```sh
./bin/godot.linuxbsd.editor.x86_64.mono --headless --generate-mono-glue modules/mono/glue
uv run --python 3.12 modules/mono/build_scripts/build_assemblies.py --godot-output-dir=bin
```

On Windows, `build.ps1 -Mono` runs both steps for you.

### 5. Optional: add the NVIDIA Streamline DLLs (only for DLSS)

The DLSS / Ray Reconstruction / Frame Generation / Reflex and Streamline runtime files are **not included** in this repository or its releases. Everything else works without them: the editor runs, the path tracer still works (without DLSS denoising), and upscaling falls back. If you want DLSS, download the [NVIDIA Streamline SDK 2.10.0](https://github.com/NVIDIA-RTX/Streamline/releases/tag/v2.10.0), copy `sl.interposer.dll`, the `sl.*.dll` plugins, the `nvngx_dlss*.dll` models and `NvLowLatencyVk.dll` next to the editor executable, and accept NVIDIA's license terms. See [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md#nvidia-dlss-reflex-and-streamline-runtime-files-not-included).

## Offline documentation stack (`docs/`)

The repository carries a self-contained offline documentation site and archive. Open [docs/index.html](docs/index.html) directly in any browser (`file:///` works) or read the plain-text mirrors.

**Online docs:** <https://nicopara.github.io/astra-engine/>

- **Offline HTML manual:** [docs/index.html](docs/index.html) plus [docs/pages/](docs/pages/) — instant offline search, compact reading theme, SVG diagrams, keyboard jump, and interactive quiz pages.
- **~300-page archive:** [docs/archive/index.html](docs/archive/index.html) mirrors the repository Markdown notes (module READMEs, devtools, `kb/` notes, runbooks) as browsable HTML with its own archive search index.
- **Plain-text mirrors:** every manual page in [docs/txt/](docs/txt/) and the all-in-one [docs/astra-engine-all.txt](docs/astra-engine-all.txt).
- **Regenerate the docs:** from the repository root, in this order:

  ```sh
  python3 docs/build_docs.py       # manual pages, search index, txt mirrors, all-in-one bundle
  python3 docs/build_archive.py    # archive pages + archive search index
  python3 docs/patch_core.py       # wire the compact theme and archive navigation back in
  python3 docs/build_archive.py
  python3 docs/patch_core.py
  ```

  The generators are deterministic; `build_docs.py` and `patch_core.py` need only the Python standard library, and `build_archive.py` uses `markdown-it-py`.

## Optional and third-party components

A summary of licenses and what is or is not shipped is in [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md) (with Godot's bundled third-party notices in [COPYRIGHT.txt](COPYRIGHT.txt)).

- **NVIDIA PhysX 5 / Blast / Flow** — BSD-3-Clause. The SDK is not vendored: build it with [modules/godot_physx/misc/build_physx.py](modules/godot_physx/misc/build_physx.py) and pass `physx_sdk=<dir>`; the license text is in [modules/godot_physx/PHYSX-LICENSE.md](modules/godot_physx/PHYSX-LICENSE.md).
- **NVIDIA DLSS / Reflex / Streamline runtime DLLs** — **not included** (see step 5 above).
- **Vercidium Audio** — optional and **not shipped**: its SDK header and runtime are separately licensed by Vercidium and off by default. Build with `vercidium_audio=yes vercidium_sdk=<include dir>` only after obtaining the SDK and accepting Vercidium's EULA; see [modules/astra_audio/README.md](modules/astra_audio/README.md).
- **Intel XeSS 3.0.2 and AMD FidelityFX FSR** — SDK headers are in `thirdparty/`; the runtime libraries (`libxess.dll`, `amd_fidelityfx_*_vk.dll`) are **loaded at runtime** from next to the executable and are not shipped, so the upscalers fail soft when absent.

## License and credits

Ad Astra Engine is released under the **MIT License** — see [LICENSE.txt](LICENSE.txt). Godot's bundled third-party code and its notices are in [COPYRIGHT.txt](COPYRIGHT.txt); the fork's additional third-party components are listed in [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md).

Credits and upstreams: the Godot Engine contributors (MIT), Diginaat/godot (OSC-GI, XeSS, FSR3, path tracing/DLSS), uno1982/godot's `godot_physx` (PhysX 5), NVIDIA (PhysX, Blast, Flow, Streamline), Intel (XeSS), AMD (FidelityFX FSR), Meta (Yoga), Vercidium (optional Vercidium Audio), and the PlayStation 3 XMB-style UI inspiration for the editor overlay.
