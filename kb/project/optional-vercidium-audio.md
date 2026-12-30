---
type: Decision
title: Vercidium Audio is optional and its SDK is not shipped
description: The astra_audio Vercidium integration is off by default and builds an SDK-free stub; the separately licensed header and runtime stay out of the repository.
tags: [astra_audio, vercidium, licensing, build]
status: stable
sources:
  - id: verify
    title: Linux Mono editor builds on this tree, 2026-12-30 (default build exit 0; enabled build with the old header dumped to a scratch dir exit 0; missing-SDK run prints the error and exits non-zero).
generated: { by: commandcode/agent, at: 2026-12-30T23:30:00Z }
---

# Vercidium Audio is optional and its SDK is not shipped

`modules/astra_audio/` used to vendor the Vercidium Audio SDK header
(`vaudio.h`, 2734 lines) and its EULA under
`modules/astra_audio/thirdparty/vaudio/`. Vercidium Audio is separately
licensed and its EULA does not allow redistribution, so those files are
removed from the repository and the drop-in directory is gitignored.

- **Default build (`vercidium_audio=no`)** compiles and links without
  `<vaudio.h>`: `vaudio_loader.h` provides a placeholder `VaudioAPI`,
  `OpenALBackend::apply_listener_reverb` takes a local
  `OpenALBackend::ListenerReverb` struct instead of `VAEAXReverb` (the
  enabled server code converts from `VAEAXReverb`), and `AstraAudioServer`
  keeps the same `ClassDB`/C# API as stubs: `initialize()` returns `false`,
  geometry adders return `0`/`false`, play/voice calls return `false`/`0`,
  `query_muffling()` reports `raytraced=false` with neutral gains,
  `get_stats()` returns an empty dict, and `step()` /
  `wait_for_raytracing()` / `shutdown()` / `update_listener()` are no-ops.
- **Enabled build (`vercidium_audio=yes vercidium_sdk=<include dir>`)** adds
  the SDK include path and `ASTRA_AUDIO_VERCIDIUM`, and fails with a clear
  message when `vaudio.h` is missing. The runtime library
  (`vaudionative.dll` / `libvaudionative.so`) is loaded at runtime and is
  not shipped either.
- **Verified** on Linux (`platform=linuxbsd target=editor
  module_mono_enabled=yes`): the default build exited 0 with no astra_audio
  warnings; the enabled build compiled `modules/astra_audio/` against the
  previous `vaudio.h` and exited 0; the missing-SDK path printed the expected
  error and exited non-zero. `git ls-files modules/astra_audio/thirdparty`
  is empty.
