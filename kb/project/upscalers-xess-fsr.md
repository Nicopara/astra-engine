---
type: Finding
title: XeSS and AMD FSR upscaling over Vulkan
description: Runtime-loaded XeSS 3.0.2 and FidelityFX FSR (4.1.2 / 3.1 / 2.x) in ViewportScaling3D, the Vulkan negotiation they need, and why AMD frame generation is a swapchain project.
tags: [rendering, upscalers, vulkan, xess, fsr, dlss]
status: verified
generated: { by: hermes/savant, at: 2026-12-04T00:00:00+01:00 }
---

# What was built

`ViewportScaling3D` modes `XESS` (7) and `FSR3` (8) next to the existing
DLSS and FSR 2.2 modes, Windows + Vulkan only. Nothing links against the SDKs:
`libxess.dll` and AMD's `amd_fidelityfx_loader_vk.dll` /
`amd_fidelityfx_upscaler_vk.dll` are loaded at runtime from next to the
editor, and the export plugin copies them into games when they are installed.
The details and file list are in [docs/upscalers-xess-fsr.md](../../docs/upscalers-xess-fsr.md).

# Findings worth keeping

* **FSR is one DLL with several implementations.** The loader exposes
  `ffxQueryDescGetVersions` (`FFX_API_QUERY_DESC_TYPE_GET_VERSIONS`) with a
  Vulkan backend descriptor; version ids are `uint64_t` and can exceed
  `INT64_MAX`, so a project setting must not store them as an int. Pin by
  name (`"3.1.6"`, `"4.1.2"`) and resolve the id at runtime; `auto` lets the
  runtime pick the newest supported implementation.
* **XeSS needs the instance and the device.** `xessVKGetRequiredInstanceExtensions`
  must be enabled at `vkCreateInstance` (and it asks for Vulkan 1.3), not only
  at device creation. At `vkCreateDevice`, XeSS patches the pNext chain with
  its features, so the core features must go through
  `VkPhysicalDeviceFeatures2` and `VkDeviceCreateInfo::pEnabledFeatures` must
  be null. If the driver rejects the chain, retry without XeSS rather than
  failing engine startup.
* **Depth and velocity conventions.** Godot uses reverse depth, so
  `XESS_INIT_FLAG_INVERTED_DEPTH` and `FFX_UPSCALE_ENABLE_DEPTH_INVERTED` are
  required. Godot's velocity buffer is UV-space, so the upscaler velocity
  scale is the render resolution. Jitter is converted to pixels
  (`taa_jitter * internal_size * 0.5`); XeSS wants the Y sign flipped, matching
  Intel's Vulkan sample.
* **The upscaler output must be a storage image.** Both APIs write the output
  from a compute shader; `can_be_storage` happened to hold on desktop Vulkan,
  but a configuration without it would need a fallback.
* **Expose both enums.** `RenderingServer`'s `ViewportScaling3DMode` and the
  script-facing `Viewport.Scaling3DMode` are separate enums with parallel
  values; adding a mode to only one leaves GDScript unable to select it. Keep
  them in sync (values 7 and 8 here) and update the property hint string.
* **Compile stubs, not missing symbols.** When a feature is compiled out, the
  effect class must still define its methods (returning "never ready") because
  the renderer references them unconditionally; otherwise the link fails with
  unresolved externals only in the disabled build.
* **AMD frame generation is a swapchain replacement.** The Vulkan provider
  returns replacement create/destroy/acquire/present entry points and needs
  HUD-less colour, depth, motion vectors and UI composition. Godot presents
  directly from `RenderingDeviceDriverVulkan`, and Streamline already
  intercepts swapchain creation for DLSS, so this is a separate renderer
  project, not a dispatch. XeSS frame generation and XeLL are D3D12-only.

# Measured (Windows, Vulkan, Forward+, AMD RX 6800, 720p at 0.5)

* FSR runtime listed 4.1.2, 3.1.6 and 2.3.4; automatic selection created a
  640x360 -> 1280x720 context, and pinning `"3.1.6"` selected its id.
* XeSS initialized 640x360 -> 1280x720 with init flags `0xa` (inverted depth +
  responsive mask) and rendered.
* With the DLLs absent both modes print one clear error and fall back to
  bilinear; no crash.
* Upscaled images differ from bilinear only at edges (0.5-0.7% of pixels,
  max delta ~100) on a flat-shaded test scene. A textured scene is still
  needed to judge quality.
