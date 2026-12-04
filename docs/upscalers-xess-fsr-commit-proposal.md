# Commit proposal: XeSS and AMD FSR upscaling over Vulkan

Status: **prepared, not committed**. This document describes the change set in
the working tree so it can be reviewed and committed deliberately.

Branch context: `module/osc-gi` (Windows, Vulkan, Forward+).

## Summary

Adds two 3D scaling modes to `ViewportScaling3D`, next to the existing DLSS,
FSR 1/2 and MetalFX paths:

- `VIEWPORT_SCALING_3D_MODE_XESS` (7) — Intel XeSS 3.0.2 super resolution.
- `VIEWPORT_SCALING_3D_MODE_FSR3` (8) — AMD FidelityFX upscaling. The runtime
  provides FSR 4.1.2, FSR 3.1 and FSR 2.x implementations; automatic selection
  picks the newest supported one, and `rendering/scaling_3d/fsr_version` can pin
  one by name.

Nothing links against the vendor SDKs at build time. `libxess.dll` and AMD's
`amd_fidelityfx_loader_vk.dll` / `amd_fidelityfx_upscaler_vk.dll` are loaded at
runtime from next to the executable. The editor can copy them there, and the
Windows export plugin can ship them with a game.

Both modes fall back to bilinear with one clear error when the DLL, the Vulkan
device support, or the compiled-in feature is missing.

## What changed

### Build

- `SConstruct`: `use_xess` and `use_fsr3` options (default on). They define
  `XESS_ENABLED` / `FSR3_ENABLED` only on Windows with Vulkan; otherwise the
  option is turned off.
- `drivers/SCsub`: includes `drivers/xess/SCsub` and `drivers/ffx/SCsub`.
- `drivers/xess/SCsub`, `drivers/ffx/SCsub`: include paths for the vendored
  headers and the Vulkan headers, gated on the options.

### Vendor runtime loaders (no link-time SDK dependency)

- `drivers/xess/xess_context.{h,cpp}` (433 + 110 lines)
  - Loads `libxess.dll` with `LoadLibraryA` and resolves the Vulkan entry
    points into a function table.
  - Vulkan negotiation helpers: required instance extensions and minimum API
    version, required device extensions, and the device feature chain for
    `vkCreateDevice`.
  - Device context plus per-viewport context (`xessVKInit`,
    `xessVKBuildPipelines`), velocity/jitter/exposure setters, and
    `xessVKExecute`.
- `drivers/ffx/ffx_context.{h,cpp}` (296 + 123 lines)
  - Loads `amd_fidelityfx_loader_vk.dll` and resolves `ffxCreateContext`,
    `ffxDestroyContext`, `ffxConfigure`, `ffxQuery`, `ffxDispatch`.
  - Vulkan backend descriptor (`ffxCreateBackendVKDesc`) with a device context;
    `vkGetDeviceProcAddr` is resolved from `vulkan-1.dll` when not supplied.
  - Upscaler context creation (HDR, inverted/infinite depth, max sizes),
    dispatch description (colour, depth, motion vectors, exposure, reactive,
    output, jitter, sharpness, camera near/far/fov, reset).
  - `query_upscaler_versions()` plus an optional `ffxOverrideVersion` in the
    context-creation chain.
- `thirdparty/xess/include/xess.h`, `xess_vk.h` and
  `thirdparty/ffx/api/include/{ffx_api.h,ffx_api_types.h,vk/ffx_api_vk.h}`,
  `thirdparty/ffx/upscalers/include/ffx_upscale.h`: vendored headers only, no
  binaries.

### Vulkan device creation

- `drivers/vulkan/rendering_context_driver_vulkan.{h,cpp}`: XeSS is loaded
  before `vkCreateInstance`; its required instance extensions are registered
  and its minimum API version (Vulkan 1.3) is folded into the application API
  version.
- `drivers/vulkan/rendering_device_driver_vulkan.cpp`: registers XeSS's
  required device extensions, applies its feature chain through
  `VkPhysicalDeviceFeatures2` (so `VkDeviceCreateInfo::pEnabledFeatures` is
  null), and retries device creation without XeSS if the driver rejects the
  chain. A rejection disables XeSS instead of failing engine startup.

### Renderer

- `servers/rendering/renderer_rd/effects/xess.{h,cpp}` (233 + 89 lines):
  `XeSSEffect` / `XeSSEffectContext`. Lazy device context from RD native
  handles, quality from the internal/target ratio, `driver_callback_add` graph
  callback, native command buffer execution. Init flags: inverted depth,
  exposure scale texture, responsive pixel mask. Jitter is converted to pixels
  with the Y sign flipped (Intel's Vulkan convention); velocity scale is the
  render resolution because Godot's velocity buffer is UV-space.
- `servers/rendering/renderer_rd/effects/fsr3.{h,cpp}` (225 + 87 lines):
  `FSR3Effect` / `FSR3EffectContext`, same shape, dispatching the FFX upscaler.
  This is the single path for FSR 4.1.2, 3.1 and 2.x.
- Both files compile to "never ready" stubs when their feature is off, so the
  renderer can reference the classes unconditionally.
- `servers/rendering/renderer_rd/forward_clustered/render_forward_clustered.{h,cpp}`:
  `SCALE_3D_XESS`, `SCALE_3D_FSR3`, per-viewport effect contexts,
  `ensure_xess` / `ensure_fsr3`, `_resolve_scale_3d_mode()` cases, and
  `_render_3d_upscaling()` branches feeding colour, depth, velocity, reactive,
  exposure, output, jitter, camera data and `upscaler_ready`.
- `servers/rendering/renderer_rd/renderer_scene_render_rd.cpp`: the new modes
  use the upscaled texture and count as temporal upscalers.
- `servers/rendering/renderer_viewport.cpp`: availability checks, error
  messages, Forward+ warnings, and render-resolution handling for the new
  modes.
- `servers/rendering/rendering_server_enums.h`: enum values 7 and 8 before
  `MAX`, classified as temporal.
- `servers/rendering/rendering_server.cpp`: enum bindings and the
  `rendering/scaling_3d/fsr_version` setting.
- `scene/main/viewport.{h,cpp}`: script-facing `SCALING_3D_MODE_XESS` /
  `..._FSR3` constants and the property hint, so GDScript can select the modes
  with precompiled binaries.

### Editor installation and export

- `editor/settings/upscaler_installer.{h,cpp}` (208 + 75 lines): Settings >
  "Install XeSS / FSR Runtimes...". The DLLs are Intel/AMD binaries and are not
  bundled; the dialog copies `libxess.dll` or the FidelityFX Vulkan DLLs from a
  folder the user picks into the editor's executable directory.
- `editor/editor_node.{h,cpp}`: menu entry and dialog lifetime.
- `editor/export/native_runtime_export_plugin.cpp`: options
  `native_runtime/include_intel_xess` and `native_runtime/include_amd_fsr`
  (default on) copy installed runtime DLLs next to exported Windows games.

### Documentation and knowledge base

- `docs/upscalers-xess-fsr.md`: SDK inventory, file list, status, test results,
  frame-generation feasibility and risks.
- `CUSTOM_BUILD.md`: export options and runtime bundling.
- `kb/project/upscalers-xess-fsr.md`: findings worth keeping (FSR version
  query/override, XeSS instance/device negotiation, depth/velocity/jitter
  conventions, frame-generation feasibility, test results).
- `kb/mistakes/feature-macro-mismatch.md`: the `FFX_ENABLED` vs
  `FSR3_ENABLED` guard mismatch that hid a class from its own caller.
- `kb/log.md`: update-log entry.

## Verification

Builds (Windows, MSVC, `production=yes d3d12=no accesskit=no angle=no -j 16`):

- `use_xess=yes use_fsr3=yes`: compiles and links.
- `use_xess=no use_fsr3=no`: compiles and links; with both off the effect
  classes are stubs that never report ready, so the viewport falls back to
  bilinear.
- Headless editor startup works in both configurations.

Runtime smoke tests (Windows, Vulkan, Forward+, AMD Radeon RX 6800, 1280x720
rendered at 0.5, simple rotating-cube scene; vendor DLLs from local SDK
folders):

| Mode | Result |
| --- | --- |
| 0 bilinear | renders, reference |
| 2 FSR 2.2 | renders, unchanged path |
| 8 FSR | context 640x360 -> 1280x720; lists 4.1.2, 3.1.6, 2.3.4; auto picks 4.1.2; `fsr_version="3.1.6"` pins 3.1.6 |
| 7 XeSS | initialized 640x360 -> 1280x720, quality 101, flags `0xa` (inverted depth + responsive mask); renders |
| 8/7 without DLLs | one clear error, bilinear fallback, no crash |

Script API check: `Viewport.SCALING_3D_MODE_XESS` prints 7 and
`Viewport.SCALING_3D_MODE_FSR3` prints 8 from GDScript.

Image check: upscaled output differs from bilinear only at edges (0.5-0.7% of
pixels, max delta ~100) on the flat-shaded test scene. This confirms it runs,
not that the quality is good; a textured scene is still needed.

## Known limitations and follow-ups

- AMD Vulkan frame generation is **not implemented**. The FFX Vulkan provider
  is a swapchain replacement (create/destroy/acquire/present entry points,
  HUD-less colour, UI composition, pacing), and Godot has no presentation
  abstraction or HUD-less UI texture. Streamline currently owns the swapchain
  through its interposer, so the two cannot both wrap it. Feasibility is
  documented in `docs/upscalers-xess-fsr.md`.
- No neural denoiser for FSR or XeSS. DLSS Ray Reconstruction remains the only
  denoiser path and is NVIDIA-specific.
- XeSS frame generation and XeLL are D3D12-only and cannot be offered on
  Vulkan.
- The editor installer's copy path and the export plugin's DLL packaging were
  compiled and constructed but not exercised interactively.
- HDR/auto-exposure, resize, dynamic resolution, multi-view/XR and path-tracer
  use with the new modes are untested.
- Only an AMD RX 6800 was available: XeSS on Intel GPUs and FSR on other
  vendors are untested.
- Quality was not compared on textured content (no ghosting/stability test).

## Pre-commit checklist

- [ ] Confirm the vendored XeSS and FidelityFX headers' licenses and add the
      required license files under `thirdparty/` if they are not already
      covered.
- [ ] Do **not** stage the unrelated pre-existing modifications
      (`modules/godot_physx/editor/physx_editor_plugin.cpp`,
      `modules/godot_physx/godot_physx_project_settings.cpp`) or the unrelated
      untracked docs (`docs/automated_weapon_pipeline_guide.md`,
      `docs/frutiger_aero_skeuomorphism_themes.md`).
- [ ] Re-run both build configurations on a clean object directory.
- [ ] Optionally run one textured-scene comparison for FSR and XeSS.

## Suggested commit message

```
feat(rendering): XeSS and AMD FSR upscaling over Vulkan

Add VIEWPORT_SCALING_3D_MODE_XESS and VIEWPORT_SCALING_3D_MODE_FSR3 for
Windows + Vulkan Forward+. Vendor runtimes are loaded at runtime from next to
the executable (libxess.dll, amd_fidelityfx_loader_vk.dll): nothing links
against the SDKs.

- XeSS: instance/device extension and feature negotiation at Vulkan instance
  and device creation, inverted-depth/exposure/reactive init flags, pixel-space
  jitter with Intel's Y convention, UV-space velocity scaling.
- FSR: one FFX upscaler path for FSR 4.1.2, 3.1 and 2.x; the runtime's
  implementations are enumerated and can be pinned by name with
  rendering/scaling_3d/fsr_version.
- Expose both modes through RenderingServer and Viewport enums/property hints.
- Editor "Install XeSS / FSR Runtimes..." dialog and export options
  native_runtime/include_intel_xess / include_amd_fsr.
- Clear error + bilinear fallback when the DLL, device support or compiled-in
  feature is missing; effect stubs keep the disabled build linking.
- Docs and kb notes, including AMD Vulkan frame-generation feasibility.
```

Optional split if a smaller review is preferred: (1) build options + vendor
loaders + Vulkan negotiation, (2) renderer effects and enums, (3) editor
installer/export, (4) docs/kb.
