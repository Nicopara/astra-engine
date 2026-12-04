# Agent instructions

This is **Ad Astra Engine** (`astra-engine-0.3.0-physx`), a private custom Godot 4.8
`.NET`/Mono engine fork combining `Diginaat/godot` (OSC-GI, XeSS, FSR3, NVIDIA PT/DLSS)
and `uno1982/godot`'s `modules/godot_physx/` (PhysX 5), plus `arch_physx_abi`,
Ad Astra branding, and the built-in PS3 XMB overlay.

Before updating, merging, building, or debugging it, read
[ASTRA_BUILD.md](ASTRA_BUILD.md) first (and [CUSTOM_BUILD.md](CUSTOM_BUILD.md) for
upstream Diginaat context).

## Ad Astra workflow improvements

- **3-folder fork separation:** Keep `E:\godot-dev\diginaat` (stock Diginaat) and
  `E:\godot-dev\uno` (stock `uno1982`) clean; perform all custom work, builds, and
  pushes in `E:\godot-dev\astra-engine` (`origin` → `Nicopara/astra-engine`,
  `diginaat-upstream` locked with `no_push`).
- **Safe upstream syncs:** Merge `diginaat-upstream/module/osc-gi` for engine/OSC-GI/upscaler
  updates, and vendor only `modules/godot_physx/` from `uno-local/master` (never
  whole-tree merge 4.7 `uno` into 4.8). Re-verify `PS3DE::` / `PS3DT::` 4.8 deltas.
- **Reproducible Windows `.NET` builds:** Run SCons via
  `uvx --from scons --with zstandard scons ...`, regenerate Mono glue and rebuild
  `GodotSharp` via `uv run --python 3.12 modules\mono\build_scripts\build_assemblies.py --godot-output-dir=bin`,
  and delete stale `bin\obj\` files for `version.h` dependents if `methods.py` changes.
- **Built-in branding & PS3 overlay:** Keep `EditorPs3Overlay` (`editor/themes/editor_ps3_overlay.{h,cpp}`)
  non-blocking (`call_deferred("move_child", ...)`), pure-black splash (`main/main_builders.py`),
  and Ad Astra icons/name (`methods.py`, `TitleBarLogo.svg`, `main/app_icon.png`, `platform/windows/godot*.ico`).
- **Centralized project docs archive:** `Frutiger World` documentation snapshots are
  archived under [docs/frutiger-world-archive/](docs/frutiger-world-archive/) to keep
  upstream `docs/` conflict-free.

After every sync, update the "Sync state log" table in `CUSTOM_BUILD.md`.

Path tracer work (test scene, supported features, step plan, findings) is tracked in
[PATHTRACER_TESTING.md](PATHTRACER_TESTING.md). Read it before touching the path
tracer, and update its step table and findings log as you go.

Scene runtime work (data-oriented Node / SceneTree / Node3D optimization) is
tracked in [docs/scene-runtime/MEMORY.md](docs/scene-runtime/MEMORY.md):
architecture, roadmap, benchmarks. Read it before working on it.

Weather and wind (`modules/weather/`) are tracked in [WEATHER.md](WEATHER.md):
design, step table, tests and findings. Keep it current with each step.

The built-in level streamer (`modules/level_streaming/`) is described in
[docs/level-streaming.md](docs/level-streaming.md), with its acceptance
test. Run that test after changing the module or the export hook.

OSC-GI, the on-surface radiance cache GI (`modules/osc_gi/`, in
development), has its own rules in
[modules/osc_gi/AGENTS.md](modules/osc_gi/AGENTS.md) and docs in
[modules/osc_gi/docs](modules/osc_gi/docs/README.md). Read both first.

GPU-driven renderer work (Forward+ modernization) is tracked in
[docs/renderer/MEMORY.md](docs/renderer/MEMORY.md): current phase, next step,
links to the architecture audit, roadmap and benchmarks. Read it before
working on it and update it at the end of each session.

Everything the project learns (research, findings, decisions, improvement
ideas, measurements) goes into the knowledge base in [kb/](kb/index.md), an
Open Knowledge Format (OKF) v0.2 bundle. Read [kb/kb-howto.md](kb/kb-howto.md),
and update the bundle and its log in the same commit as the work. Read
[kb/mistakes/](kb/mistakes/index.md) and [kb/successes/](kb/successes/index.md)
before testing or measuring, and add to them whenever something goes wrong
or clearly works.

Shared lessons and working rules for agents are in [AGENT_MEMORY.md](AGENT_MEMORY.md).
Keep it current and public-safe (no personal names, paths or private projects).
