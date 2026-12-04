# Upscaler integration log: XeSS 3.0.2 and AMD FSR (FFX SDK 2.4.0)

Branch: `module/osc-gi` (Windows, Vulkan, Forward+).
Read-only notes plus the code that has been written so far. No SDK binaries are
committed: only headers live in `thirdparty/`, runtime DLLs are installed next to
the editor (Diginaat/Streamline pattern).

## SDKs

- FidelityFX SDK 2.4.0 (local SDK checkout; not committed)
  - The upscaler runtime (`amd_fidelityfx_upscaler_vk.dll` behind
    `amd_fidelityfx_loader_vk.dll`) contains **FSR Upscaling 4.1.2**, **FSR 3.1**
    and legacy FSR 2 providers in one DLL. Automatic selection picks the newest
    implementation the GPU supports; `ffxOverrideVersion` can pin one.
  - Frame generation has a Vulkan provider (`framegeneration/fsr3/vk/`,
    `FrameInterpolationSwapchainVK`). Ray regeneration and the radiance cache are
    DX12-only.
- XeSS SDK 3.0.2 (local SDK checkout; not committed)
  - Super resolution has a Vulkan path (`xess_vk.h`). Frame generation (`xess_fg`)
    and XeLL low latency are D3D12-only.

## Build environment

- MSVC (Visual Studio 18 Community), Windows SDK 10.0.26100.
- SCons 4.11.1 in a uv-managed Python 3.12 venv
  (`%LOCALAPPDATA%\Temp\scons-venv`); the system Python 3.14 has no SCons.
- Configured with `platform=windows target=editor production=yes d3d12=no
  accesskit=no angle=no -j 16` (d3d12/accesskit/angle dependencies are not
  installed on this machine; PhysX module stays disabled without its SDK).
- **Baseline build succeeded**: `bin\godot.windows.editor.x86_64.exe`
  (3 min 21 s incremental) before the upscaler changes.

## Files added

### Third-party headers (vendored, no binaries)

- `thirdparty/xess/include/xess.h`, `xess_vk.h`
- `thirdparty/ffx/api/include/ffx_api.h`, `ffx_api_types.h`, `vk/ffx_api_vk.h`
- `thirdparty/ffx/upscalers/include/ffx_upscale.h`

### Runtime loaders (`LoadLibraryA`/`GetProcAddress`, no link-time SDK dependency)

- `drivers/xess/xess_context.{h,cpp}`
  - Loads `libxess.dll`.
  - Device negotiation helpers: instance extensions, device extensions, device
    feature chain for `vkCreateDevice`.
  - Device context, per-viewport `xessVKInit` (+ `xessVKBuildPipelines`),
    velocity/jitter/exposure scales, `xessVKExecute` with color/velocity/depth/
    exposure/responsive/output image views.
- `drivers/ffx/ffx_context.{h,cpp}`
  - Loads `amd_fidelityfx_loader_vk.dll` (`ffxCreateContext`, `ffxDestroyContext`,
    `ffxConfigure`, `ffxQuery`, `ffxDispatch`).
  - Vulkan backend description with `VkDeviceContext`; `vkGetDeviceProcAddr` is
    resolved from `vulkan-1.dll` when the caller does not supply it.
  - Upscaler context creation (HDR, inverted/infinite depth, max render/upscale
    sizes), dispatch description (color, depth, motion vectors, exposure,
    reactive, output, jitter, sharpness, camera near/far/fov, reset).
  - `query_upscaler_versions()` and an optional `ffxOverrideVersion` in the
    context-creation chain so FSR 4.1.2, FSR 3.1 or a driver-provided version can
    be selected. The project setting `rendering/scaling_3d/fsr_version` takes
    `"auto"` (default) or an implementation name printed by `--verbose`
    (`"4.1.2"`, `"3.1.6"`, `"2.3.4"`, ...); names are matched against the runtime
    query, so a runtime update does not invalidate the setting.

### Effects (`servers/rendering/renderer_rd/effects/`)

- `xess.{h,cpp}`: `XeSSEffect` / `XeSSEffectContext`. Creates the device context
  lazily from `RD` native handles, derives quality from the internal/target
  ratio, injects a `driver_callback_add` graph callback, and executes XeSS with
  the native command buffer. Fails soft with a warning when the DLL is absent.
- `fsr3.{h,cpp}`: `FSR3Effect` / `FSR3EffectContext`, same shape, dispatching the
  FFX upscaler. This is the single path for FSR 3.1 **and** FSR 4.1.2 because the
  FFX runtime chooses the implementation.

### Editor integration

- `editor/settings/upscaler_installer.{h,cpp}`: "Install XeSS / FSR Runtimes..."
  in the editor's Settings menu. The runtime DLLs are Intel/AMD binaries and are
  not bundled with the editor; the dialog copies `libxess.dll` (or the
  FidelityFX Vulkan DLLs) from an SDK folder the user picks into the editor's
  executable directory.
- `editor/export/native_runtime_export_plugin.cpp`: export options
  `native_runtime/include_intel_xess` and `native_runtime/include_amd_fsr`
  (default on) copy the installed runtime DLLs next to exported Windows games,
  exactly like the existing PhysX and Streamline options.

### Driver build files

- `drivers/xess/SCsub`, `drivers/ffx/SCsub` (include paths gated on
  `use_xess` / `use_fsr3` and `vulkan`, sources added to `drivers_sources`).

## Files modified

- `SConstruct`: new options `use_xess` and `use_fsr3` (default on, Windows +
  Vulkan only), defining `XESS_ENABLED` / `FSR3_ENABLED`.
- `drivers/SCsub`: includes `xess/SCsub` and `ffx/SCsub`.
- `servers/rendering/rendering_server_enums.h`: new
  `VIEWPORT_SCALING_3D_MODE_XESS` (7) and `VIEWPORT_SCALING_3D_MODE_FSR3` (8)
  before `MAX`; both classified as temporal.
- `servers/rendering/rendering_server.cpp`: project-setting enum hints
  (“Intel XeSS:7”, “AMD FSR 3.1:8”) and `BIND_ENUM_CONSTANT` entries.
- `servers/rendering/renderer_viewport.cpp`: availability/fallback checks for
  XeSS and FSR (runtime DLL loaded), Forward+ warnings, temporal resolution
  handling, load-on-demand includes.
- `servers/rendering/renderer_rd/renderer_scene_render_rd.cpp`: upscaled-texture
  usage and “temporal upscaler active” checks include XeSS/FSR3.
- `servers/rendering/renderer_rd/forward_clustered/render_forward_clustered.{h,cpp}`:
  - `SCALE_3D_XESS`, `SCALE_3D_FSR3`.
  - Per-viewport `XeSSEffectContext` / `FSR3EffectContext` with `ensure_*`
    lifecycle and `free_data()` cleanup.
  - `_resolve_scale_3d_mode()` cases and `_render_3d_upscaling()` branches that
    feed color, depth, velocity, reactive, exposure, output, jitter, camera data
    and set `upscaler_ready`.

## Current status

- Done: SDK/header inventory, runtime loaders, effect wrappers, Phase 0 wiring
  (enum/settings/availability/fallback/context lifecycle/dispatch), build
  options, FSR version query/override, XeSS Vulkan instance extensions, device
  extensions and feature negotiation at `vkCreateDevice` (with a fallback retry
  that disables XeSS instead of failing engine startup), XeSS init flags
  (inverted depth, exposure, reactive), editor runtime installer, export plugin
  options, docs and smoke tests.
- Done: FSR 2.x, DLSS and the path tracer paths are untouched; the new branches
  only run for the new enum values.
- Done: both build configurations compile and link (`use_xess=yes use_fsr3=yes`
  and both `no`); with both off the effect classes compile to stubs that are
  never ready, so the viewport falls back to bilinear.
- Done: script API. `RenderingServer.VIEWPORT_SCALING_3D_MODE_XESS` (7) and
  `..._FSR3` (8), plus `Viewport.SCALING_3D_MODE_XESS` / `..._FSR3` and the
  `Viewport.scaling_3d_mode` property hint, so precompiled binaries can be
  driven from GDScript without a rebuild.
- Pending: AMD Vulkan frame generation (see feasibility below), path-tracer
  denoiser limits, and an on-hardware quality comparison with textured content.

## Test results (Windows, Vulkan, Forward+, AMD Radeon RX 6800, 1280x720 at 0.5)

Test project: a rotating box on a plane, `rendering/scaling_3d/mode` set per
run, runtime DLLs passed through `PATH` from the local SDK folders.

| Mode | Result |
| --- | --- |
| 0 (bilinear) | renders, reference image |
| 2 (FSR 2.2) | renders, unchanged path |
| 8 (FSR 3.1) | context created 640x360 -> 1280x720; runtime lists 4.1.2, 3.1.6, 2.3.4; automatic selection picks 4.1.2; `fsr_version="3.1.6"` pins 3.1.6 |
| 7 (XeSS) | `XeSS: initialized 640x360 -> 1280x720, quality 101, init flags 0xa` (inverted depth + responsive mask); renders |
| 8/7 without DLLs | clear error message, falls back to bilinear, no crash |

The upscaled images differ from bilinear only at edges (0.5-0.7% of pixels,
max delta ~100), which is what a working spatial/temporal upscaler looks like on
a flat-shaded test scene. A colour-graded or textured scene is still needed for
a quality comparison.

## Frame generation feasibility (AMD, Vulkan)

The FidelityFX SDK 2.4.0 has a Vulkan frame-generation provider
(`framegeneration/fsr3/vk/ffx_provider_framegenerationswapchain_vk.cpp`,
`ffx_api_framegeneration_vk.h`), but it is a swapchain replacement, not a
fire-and-forget dispatch:

- The application hands over its `VkSwapchainKHR` and the create info; the
  provider returns replacement `vkCreateSwapchainKHR`, `vkDestroySwapchainKHR`,
  `vkGetSwapchainImagesKHR`, `vkAcquireNextImageKHR`, `vkQueuePresentKHR` and
  `vkSetHdrMetadataEXT` entry points
  (`ffxQueryDescSwapchainReplacementFunctionsVK`).
- Each frame the application dispatches with HUD-less colour, depth, motion
  vectors, UI resource registration, and frame-pacing configuration.
- Godot's Vulkan swapchain lives in `RenderingDeviceDriverVulkan` and present is
  a direct `vkQueuePresentKHR`; there is no HUD-less UI texture (the 2D HUD is
  drawn into the same framebuffer), and Streamline already intercepts swapchain
  creation for DLSS. Replacing the swapchain under both upscalers needs a
  renderer-level present abstraction plus a UI extraction pass, so it is out of
  scope for this change. It is feasible later as a dedicated renderer project;
  the loader and export lists already include
  `amd_fidelityfx_framegeneration_vk.dll`.

XeSS frame generation and XeLL are D3D12-only, so they cannot be offered on
Vulkan.

## Risks

- XeSS requires device extensions/features at `vkCreateDevice`
  (`VK_EXT_mutable_descriptor_type`, `shaderStorageImageWriteWithoutFormat`,
  optional `shaderInt8`); Godot's device creation merges XeSS's pNext chain and
  falls back to a device without XeSS if the driver rejects it.
- Output textures must have storage usage for XeSS/FFX; `can_be_storage` is not
  guaranteed in every configuration (not observed to fail on desktop Vulkan).
- FFX resource states (`COMPUTE_READ` / `UNORDERED_ACCESS`) must match the
  Vulkan layouts produced by Godot's callback barriers.
- AMD frame generation replaces the swapchain and can conflict with Streamline's
  `MODIFY_SWAPCHAIN` marker path.
- XeSS frame generation and XeLL are D3D12-only, so they cannot be offered on
  Vulkan.
- Path tracer: the DLSS RR denoiser path is NVIDIA-specific; FSR/XeSS have no
  equivalent denoiser, so the PT path can only use them for spatial/temporal SR,
  not ray reconstruction.

## Acceptance criteria

- Engine builds with `use_xess=yes use_fsr3=yes` and also with both set to `no`.
- Absent DLLs: no crash, fallback to bilinear/FSR2 with a clear warning.
- Project setting exposes “Intel XeSS” and “AMD FSR 3.1” and both are selectable
  in Forward+/Vulkan.
- On hardware: XeSS and FSR produce a stable, correctly jittered image at
  scale < 1.0; FSR selects FSR 4.1.2 automatically where supported and falls
  back to FSR 3.1 otherwise; version override pins the requested version.
- Existing FSR2 and DLSS paths are unchanged when the new modes are not used.
- No SDK binaries in the repository; installer/export plugin copy them only
  when installed.
