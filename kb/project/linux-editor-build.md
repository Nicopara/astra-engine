---
type: Playbook
title: Linux editor build with Mono and CPU PhysX
description: Build Ad Astra Engine on Linux with Mono, CPU PhysX and regenerated GodotSharp assemblies; includes the GCC portability fixes and the dev_mode warning-as-error trap.
tags: [build, linux, mono, physx, scons]
status: stable
sources:
  - id: build
    title: Local Linux editor build, 2026-12-16. SCons platform=linuxbsd target=editor module_mono_enabled=yes accesskit=no angle=no physx_sdk=... produced bin/godot.linuxbsd.editor.x86_64.mono.
  - id: smoke
    title: Headless smoke test, 2026-12-16. Engine reported 4.8.rc.mono.custom_build.c5853e1d5 and --headless --quit exited cleanly.
generated: { by: opencode/deepseek-v4.1-flash, at: 2026-12-16T00:00:00Z }
---

# Linux editor build with Mono and CPU PhysX

## Prerequisites

On Ubuntu, install the usual Godot Linux build packages (X11, Xi, Xcursor,
Xinerama, GL/GLU, ALSA, PulseAudio, udev, fontconfig, freetype, yasm,
xkbcommon, Wayland protocols, Vulkan drivers) plus `cmake` and `clang` for the
PhysX SDK. SCons and `zstandard` can be supplied through `uvx`:

```sh
uvx --from scons --with zstandard scons --version
```

Use a .NET 10 SDK on `PATH` for the managed assemblies.

## PhysX SDK

Build the CPU SDK out of tree before configuring SCons with PhysX:

```sh
python3 modules/godot_physx/misc/build_physx.py --platform linuxbsd --jobs 32
```

This clones NVIDIA PhysX into a sibling `physx-sdk/` directory and prints the
`physx_sdk=<path>` to pass to SCons. The path is the platform folder inside the
install (`physx-sdk/physx/install/linux64-godot/PhysX`). Given the install
root, SCons stops at once with "no PhysX SDK include/ directory". GPU PhysX, Blast, Flow and Alembic are
optional and were not built for the baseline setup.

## Editor build

```sh
uvx --from scons --with zstandard scons \
  platform=linuxbsd target=editor module_mono_enabled=yes \
  accesskit=no angle=no \
  physx_sdk=<physx-sdk install path> -j 32
```

For a binary that runs the game (for example the game's `astra-ui`), add
`"linkflags=-Wl,--export-dynamic-symbol=astra_*"`. The managed Astra packages
find the native `astra_*` C ABI with `dlsym` on the main program, and an
executable exports nothing unless told to. Without the flag the binary builds
and starts, but `nm -D --defined-only` lists only 10 glibc symbols, and the
game logs "Astra.UI could not bind its native API". With it, the list holds the
259 `astra_*` functions too (261 from 2026-12-22, which added `astra_horde_flow_rebuild_channel_sliced` and
`astra_physx_cook_triangle_mesh`). Compare that list with the binary being replaced: every old name must still be there.

For `perf` or `gdb`, add `debug_symbols=yes separate_debug_symbols=yes`. With GCC
`-g` doesn't change the generated code. The build writes
`<binary>.debugsymbols` (about 2.2 GB) and strips the binary, which keeps a
`.gnu_debuglink` to that file name. If the binary is renamed, rename the
symbols file to match and re-point the link
(`objcopy --remove-section=.gnu_debuglink` then
`objcopy --add-gnu-debuglink=<new>.debugsymbols`).

Do **not** pass `dev_mode=yes` for this tree with GCC: it enables
`warnings=extra` and `werror=yes`, and the weather module's shared shader
header has unused `static const char *` variables that fail the build. The
default warning level builds successfully.

Two portability fixes are required on GCC/Linux:

* `modules/astra_lod/astra_lod_abi.cpp` — the parallel range invoker must not
  use `try`/`catch`; the engine is built with `-fno-exceptions`.
* `modules/astra_world/astra_world_abi.cpp` — include `<cerrno>` for `errno`
  used by the seed parser.

## Mono glue and assemblies

After the editor binary is built:

```sh
./bin/godot.linuxbsd.editor.x86_64.mono --headless --generate-mono-glue modules/mono/glue
python3 modules/mono/build_scripts/build_assemblies.py --godot-output-dir=bin
```

The script builds `GodotSharp` in Debug and Release (Release is written last
into the NuGet package), then builds `GodotTools` and `Godot.NET.Sdk`.
Packages land in `bin/GodotSharp/Tools/nupkgs/`.

Regenerate the glue again whenever modules are added or enabled (for example
when enabling PhysX), then rebuild the assemblies.
