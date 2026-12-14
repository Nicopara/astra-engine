# Astra animation stress test

A small Godot project that measures what the animation module costs per frame and per
physics tick. It builds a grid of skeletons with a skinned mesh each and drives them
through the pose path the game uses (one native batch per skeleton per physics tick).
Later phases of the active ragdoll plan add the ragdoll and its passes to this scene.

## Run

Build the editor first, then:

```powershell
.\bin\godot.windows.editor.x86_64.mono.console.exe --headless --build-solutions --path modules\astra_animation\tests\stress
.\bin\godot.windows.editor.x86_64.mono.console.exe --headless --path modules\astra_animation\tests\stress -- --count=1 --seconds=5 --out=report.json
```

Leave out `--headless` to get GPU frame times. Options after `--`:

| Option | Default | Meaning |
| --- | --- | --- |
| `--count` | 1 | number of skeletons |
| `--seconds` | 5 | measured run length after a one second warm-up |
| `--bones` | 85 | bones per skeleton |
| `--out` | `user://stress_report_<count>.json` | report file |
| `--budget-main-ms` | off | fails the run when the 95th percentile of `pose_write_ms` is above this |
| `--budget-gpu-ms` | off | fails the run when the 95th percentile of `render_gpu_ms` is above this |

The exit code is 0 when the run passes, 1 when a budget is exceeded and 2 for bad
arguments or a failed pose submission.

## Counters

Each counter is reported as minimum, median, 95th percentile, 99th percentile and maximum.

| Counter | What it measures |
| --- | --- |
| `frame_ms` | wall time between frames |
| `engine_process_ms` | engine idle process time per frame, which includes the skeleton update pass |
| `engine_physics_ms` | engine physics process time per frame |
| `pose_write_ms` | time spent submitting the pose batches in one physics tick |
| `render_setup_cpu_ms` | render setup time on the CPU per frame |
| `render_gpu_ms` | GPU frame time; zero when run headless |

## Baseline before the active ragdoll work

One skeleton with 85 bones, headless, editor built from commit 192687146a:

| Counter | Median | 95th percentile |
| --- | --- | --- |
| `pose_write_ms` | 0.006 | 0.008 |
| `engine_process_ms` | 0.040 | 23.5 (first measured frame) |
| `engine_physics_ms` | 0.047 | 1.25 |

The raw report is `docs/active-ragdoll-reports/phase0_pose_pipeline_1x85_headless.json`.

The same run on the editor built from the active ragdoll branch (commit d07b674b05)
gave a pose batch of 0.005 ms median and 0.008 ms at the 95th percentile, with an
engine process pass of 0.715 ms median. The process difference between the two
builds is not yet explained, so later phases compare against the branch build only.
Its report is `phase0_pose_pipeline_1x85_headless_worktree_build.json`.
