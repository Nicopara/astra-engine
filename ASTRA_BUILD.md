# Ad Astra Engine (`astra-engine`) — Fork & Build Runbook

`E:\godot-dev\astra-engine` is the custom **Ad Astra Engine** fork (Godot 4.8 `.NET`/Mono + NVIDIA PhysX 5 + `astra_physx_abi` + `osc_gi` + XeSS 3.0.2 + FSR 3 + Ad Astra branding + built-in PS3 XMB particle overlay).

> See [docs/index.html](docs/index.html) (or [docs/txt/02-build-and-sync.txt](docs/txt/02-build-and-sync.txt)) for the full offline documentation stack.

---

## 1. Local Folder & Remote Layout

| Folder | Remote / Repo | Purpose |
| --- | --- | --- |
| `E:\godot-dev\astra-engine` | `origin` → `https://github.com/Nicopara/astra-engine.git` (private, branch `astra-engine-0.3.0-physx`) | Active custom engine fork & build workspace |
| `E:\godot-dev\diginaat` | `https://github.com/Diginaat/godot.git` (`module/osc-gi`) | Clean stock Diginaat clone for upstream pulls |
| `E:\godot-dev\uno` | `https://github.com/uno1982/godot.git` (`4.7-physx-0.3.0-beta`) | Clean stock `uno1982` clone for `modules/godot_physx` pulls |

Remotes configured in `E:\godot-dev\astra-engine`:
- `origin` → `https://github.com/Nicopara/astra-engine.git` (default branch: `astra-engine-0.3.0-physx`)
- `diginaat-upstream` → `https://github.com/Diginaat/godot.git` (push locked to `no_push`)
- `diginaat-local` → `E:/godot-dev/diginaat`
- `uno-local` → `E:/godot-dev/uno`

---

## 2. Upstream Sync Workflow

### Syncing from `Diginaat/godot` (engine / `osc_gi` / upscalers)
```powershell
cd E:\godot-dev\diginaat
git pull

cd E:\godot-dev\astra-engine
git fetch diginaat-upstream
git merge diginaat-upstream/module/osc-gi
```
If a merge conflicts on branding/theme files (`methods.py`, `main/main_builders.py`, `editor/icons/TitleBarLogo.svg`, `editor/themes/editor_ps3_overlay.*`, `editor/settings/editor_settings.cpp`), keep the `astra-engine` version.

### Syncing `modules/godot_physx/` from `uno1982/godot`
`uno` targets Godot **4.7**, while `astra-engine` is on **4.8**. **Never `git merge uno-local/master`** (that would pull 4.7 engine commits into 4.8). Pull only `modules/godot_physx`:
```powershell
cd E:\godot-dev\uno
git pull

cd E:\godot-dev\astra-engine
git fetch uno-local
git checkout uno-local/master -- modules/godot_physx
```
Then verify/re-apply the 4.8 compatibility adaptations in `modules/godot_physx/`:
- `PS3DE::` (`PhysicsServer3DEnums`) for physics enums (keep `PhysXChunkEmitter3D::ChunkShape`'s `SHAPE_BOX`/`SHAPE_SPHERE` unqualified).
- `PS3DT::` (`PhysicsServer3DTypes`) for `MotionParameters`, `MotionResult`, `MotionCollision`, `RayParameters`, `RayResult`, `PointParameters`, `ShapeParameters`, `ShapeResult`, `ShapeRestInfo`.
- `Color::operator[]` instead of `Color.components[...]`.
- Explicit `#include "servers/physics_3d/physics_server_3d_manager.h"` (`register_types.cpp`) and `#include "editor/scene/3d/node_3d_editor_viewport.h"` (`pxtgi_3d.cpp`, `physx_sky_atmosphere_3d.cpp`, `pxtgi_emission_dialog.cpp`).
- `PhysXCloth3D.use_global_wind` and `config.py`/`SCsub` `env.get(...)` options.

### Pushing to Private Repo
```powershell
cd E:\godot-dev\astra-engine
git push origin astra-engine-0.3.0-physx
```

---

## 3. Building the Editor (`.NET` / Mono + PhysX 5 + XeSS + FSR3)

### SCons Editor Build
```powershell
cd E:\godot-dev\astra-engine
uvx --from scons --with zstandard scons platform=windows target=editor module_mono_enabled=yes physx_sdk=E:\godot-dev\physx-sdk\physx\install\vc17win64-godot\PhysX use_xess=yes use_fsr3=yes production=yes d3d12=no accesskit=no angle=no -j 16
```
*(Optional `flow_sdk=`, `blast_sdk=`, `physx_gpu=yes`, `alembic_sdk=` can be added once those SDKs are built in `E:\godot-dev\physx-sdk`.)*

### Regenerating Mono Glue & `GodotSharp` Assemblies
Run after C++ API / `ClassDB` changes:
```powershell
cd E:\godot-dev\astra-engine
.\bin\godot.windows.editor.x86_64.mono.console.exe --headless --generate-mono-glue modules/mono/glue
uv run --python 3.12 modules\mono\build_scripts\build_assemblies.py --godot-output-dir=bin
```
*(Clean up `.venv` / `uv.lock` afterward if `uv run` creates them in the repo root.)*

> **Note on `version_generated.gen.h`:** If `methods.py` (`version_info["name"]`) changes, SCons may not recompile `.cpp` files that include `core/version.h` (`editor_node.cpp`, `project_manager.cpp`, `project_dialog.cpp`, `editor_log.cpp`, `editor_version_button.cpp`). Delete their `.obj` files under `bin\obj\` before relinking.

### Large World Coordinates (`precision=double`)

LWC is the `precision=double` SCons variant: `real_t` becomes 64-bit and
`REAL_T_IS_DOUBLE` is defined. This is the build the planetary-scale plan
assumes ([docs/planetary_scale_procedural_city_architecture_v2.md](docs/planetary_scale_procedural_city_architecture_v2.md) §2.1).

```powershell
cd E:\godot-dev\astra-engine
uvx --from scons --with zstandard scons platform=windows target=editor module_mono_enabled=yes physx_sdk=E:\godot-dev\physx-sdk\physx\install\vc17win64-godot\PhysX use_xess=yes use_fsr3=yes production=yes d3d12=no accesskit=no angle=no precision=double object_prefix=double_ -j 16
```

- The double build is additive: its binaries and static libs carry `.double`
  (`bin\godot.windows.editor.double.x86_64.mono.exe`), so the single-precision
  build in `bin\` keeps working.
- `object_prefix=double_` gives the double `.obj` files their own names in
  `bin\obj\`; object filenames otherwise carry no precision, so without it every
  toggle between the two variants is a full rebuild.
- The C# side must match the engine variant — glue from the **double** binary and
  assemblies built with `--precision double` (which sets `GodotFloat64`):
```powershell
.\bin\godot.windows.editor.double.x86_64.mono.console.exe --headless --generate-mono-glue modules/mono/glue
uv run --python 3.12 modules\mono\build_scripts\build_assemblies.py --godot-output-dir=bin --godot-platform=windows --precision double
```
- `devtools\build\build.ps1 -Mono -Lwc` does all three steps; `-Lwc` alone builds
  the double editor without `.NET`. Without `-Lwc` the script is unchanged and
  builds single precision. The script takes the PhysX/XeSS/FSR3 options from
  `custom.py` (written by `devtools\setup\setup_dev_windows.ps1`, ignored by git);
  on a checkout without it, use the scons line above, which passes them directly.
- **Shared `bin\GodotSharp` hazard:** `build_assemblies.py --precision double --godot-output-dir=bin`
  overwrites the single-precision `GodotSharp` that *every* binary in `bin\` loads, which makes the
  single-precision editor segfault on project autoloads. After a double build, copy the assemblies to
  `bin\double\GodotSharp\`, regenerate the single glue
  (`bin\godot.windows.editor.x86_64.mono.console.exe --headless --generate-mono-glue modules/mono/glue`)
  and rebuild the single assemblies (`build_assemblies.py --godot-output-dir=bin`). The double
  binaries live in `bin\double\` with their own `GodotSharp`; the project itself stays single-precision
  (PhysX 5 is float-only, large worlds use origin rebasing instead of LWC).

---

## 4. Custom Branding & Built-in PS3 Theme

- **Engine Name:** `version_info["name"] = "Ad Astra Engine"` in `methods.py`.
- **Startup Splash & Pure Black Background:** `main/splash.png` (`800x600 RGBA`), `boot_splash_bg_color = Color(0.0, 0.0, 0.0)`, and `boot_splash_editor_bg_color = Color(0.0, 0.0, 0.0)` in `main/main_builders.py`.
- **App & Window Icons:** `main/app_icon.png` (`256x256`), `platform/windows/godot.ico`, `platform/windows/godot_console.ico`, and `editor/icons/TitleBarLogo.svg` (`AD ASTRA`).
- **Built-in PS3 XMB Theme & Particle Overlay:**
  - `editor/themes/editor_ps3_overlay.{h,cpp}` (`EditorPs3Overlay` / `ArchPs3ParticlesOverlay`) attached to both `ProjectManager` (`editor/project_manager/project_manager.cpp`) and `EditorNode` (`editor/editor_node.cpp`, excluding `SubViewportContainer`s).
  - Default settings in `editor/settings/editor_settings.cpp`:
    - `interface/theme/base_color` = `Color(0.082, 0.086, 0.102)`
    - `interface/theme/accent_color` = `Color(0.86, 0.90, 0.96)`
    - `interface/editor/ps3_particles_enabled` = `true`
    - `interface/editor/ps3_particles_intensity` = `0.28`
    - `interface/editor/ps3_particles_quality_tier` = `2` (`High`)
- **Desktop Shortcut:** `C:\Users\user\Desktop\Ad Astra Engine.lnk` → `E:\godot-dev\astra-engine\bin\godot.windows.editor.x86_64.mono.exe`
