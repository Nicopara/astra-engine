---
type: Finding
title: Resolve the Astra UI native library by name when the main program handle lacks its exports
description: NativeLibrary.GetMainProgramHandle() can fail to expose astra_ui exports in the Android Mono runtime. Fall back to NativeLibrary.TryLoad for the platform Godot library before treating Astra UI as unavailable.
tags: [astra-ui, android, linux, interop, mono]
status: stable
sources:
  - id: device
    title: Mobile-menu device verification, 2026-12-16. After the fallback, an Android build rendered the main menu and opened the Options sheet without crashing.
  - id: build
    title: dotnet build of modules/astra_ui/managed/Astra.UI.csproj in Debug and Release and modules/astra_ui/tests/AstraUITests.csproj in Debug, 2026-12-16, 0 warnings and 0 errors.
  - id: note
    title: Mobile-menu status note, 2026-12-16. Earlier Android builds showed the same empty scene because AstraUINativeAbi reported IsAvailable=false.
generated: { by: opencode/deepseek-v4.1-flash, at: 2026-12-16T00:00:00Z }
---

# Astra UI native library selection

## Finding

On Android, the Mono runtime's main program handle does not expose the native
`astra_ui_*` exports. The Java loader opens `libgodot_android.so` with local
symbol visibility, so `NativeLibrary.GetMainProgramHandle()` followed by
`NativeLibrary.TryGetExport` fails and `AstraUINativeAbi.IsAvailable` stays
false. That leaves stylesheet, layout and panels empty even though the managed
menu opens normally.

## Fix

`AstraUINativeAbi` keeps the explicit `ASTRA_UI_NATIVE_DLL` override and the
main program handle lookup first. If the handle is zero or lacks
`astra_ui_abi_version`, it tries named libraries in order:

1. `libgodot_android.so`
2. `libgodot_linuxbsd.so`

The first loadable library supplies the exports. Other platforms still use the
main program handle path.

## Consequences

* Android and Linux can resolve the UI ABI through the named Godot library when
  the main handle has no visible exports.
* Keep the `ASTRA_UI_NATIVE_DLL` override working for local debugging.
* The managed build was verified with `Astra.UI.csproj` (Debug, Release) and
  `AstraUITests.csproj` (Debug) on 2026-12-16. A device run on Android was
  reported separately; desktop and other platforms were not re-tested here.
