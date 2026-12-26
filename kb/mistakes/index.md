# Mistakes

* [A log timestamper that started a process per line inflated a startup timing](/mistakes/per-line-subprocess-inflated-the-timing.md) - timestamp in one process; compare with a run that logs to a file

* [Raising the priority of the import tasks came with a stalled editor open](/mistakes/import-group-priority-stalled-the-open.md) - the low-priority limit keeps workers free; check what a group's tasks wait for, repeat the run

* [A test run that ran nothing exited with 0](/mistakes/test-run-exit-zero-without-running.md) - require doctest's summary; for split runs compare assertion counts with one full run

* [A filter on build output hid that the build had failed](/mistakes/filtered-build-output-hid-the-failure.md) - print the exit code first, check the output file exists; run engine tests from bin/

* [A test build hid that a new ABI export was dropped by the linker](/mistakes/test-build-hid-a-dropped-export.md) - check nm -D on the build without tests; give a new ABI .cpp a link anchor named outside the export pattern

* [A GPU-buffer change was checked only against the headless renderer](/mistakes/headless-renderer-hid-draw-validation.md) - the dummy RenderingServer skips draw validation; assert its invariants in tests and draw on a real GPU before installing

* [A test compared one bundle's revision counter with another bundle's](/mistakes/revision-compared-across-objects.md) - compare a counter only with the same object's earlier value; run a failing test on the base commit before blaming a merge

* [A static review reported p_wait = false; the argument was on the line after the lambda](/mistakes/review-missed-trailing-argument.md) - read a call to its closing parenthesis; show memory corruption with a test before ranking it critical

* [Linux ABI builds assumed implicit headers and exception support](/mistakes/linux-abi-compiler-assumptions.md) - include `<cerrno>` directly and guard C++ exception handlers

* [Headless editor build reported success and compiled nothing](/mistakes/editor-build-solutions-no-op.md) - build C# changes with dotnet build and read the error count; check the assembly timestamp

* [Headless SceneTree._initialize runs before the root is in the tree](/mistakes/headless-scenetree-initialize-not-in-tree.md) - set global transforms from the first physics frame, not in _initialize

* [Ground snap sent an idle capsule downhill](/mistakes/ground-snap-velocity.md) - use the first downward contact and exclude placement corrections from movement velocity

* [A Worker rejected a Fetch redirect mode at runtime](/mistakes/worker-fetch-redirect-mode.md) - test the pinned Worker runtime and use manual redirects for credentialed loopback calls

* [Two references ran the Astra Razor generator twice](/mistakes/duplicate-razor-generator.md) - use one analyzer input and verify the restored package

* [Decomposing a zero-scale bone emitted an error](/mistakes/singular-bone-pose-decomposition.md) - explicitly collapse or reject degenerate transforms

* [A DLL export in an unreferenced static-library object was omitted](/mistakes/unreferenced-static-module-export.md) - reference the export from module registration and check runtime lookup

* [Ruled out scrolling with a jump smaller than the probe grid](/mistakes/jump-smaller-than-the-grid.md) - a short teleport scrolls the volume; move farther than the grid to reset it

* [Copy benchmark retained-byte omission](/mistakes/copy-benchmark-retained-bytes.md) - populate memory metrics per workload in untimed passes; zero defaults are not measured zero

* [Benchmark snapshot dependencies](/mistakes/benchmark-snapshot-dependencies.md) - validate infrastructure against original sources; declare generated prerequisites and optional dependency fingerprints

* [Bundled xxHash without XXH3](/mistakes/bundled-xxhash-without-xxh3.md) - inspect local feature defines; compare constexpr mixers against upstream references

Mistakes agents made in this project: what went wrong, why, and the rule
that prevents it. Read these before testing or measuring. Add one whenever
something goes wrong: a false claim, a wasted rebuild, a test that
measured the wrong thing, a correction from the user.
What worked is in [successes](/successes/).

* [A case run alone hid a per-frame cost](/mistakes/case-alone-hid-the-leak.md) - rerun the regressing sequence before calling it an artifact; print a new table's live count and span once

* [Bisected before reading the KB](/mistakes/bisected-before-reading-the-kb.md) - search kb/ for the symptom before any rebuild; GPU regressions: render graph switches first

* [GUI clicks on a shared desktop](/mistakes/gui-clicks-on-a-shared-desktop.md) - only drive and capture the test window; stop when other apps are on screen

* [Editor theme validation](/mistakes/editor-theme-validation.md) - query the generated editor theme, not a Control's possibly null local theme

* [Build interpreter mismatch](/mistakes/python-build-interpreter.md) - check existing Python installations before installing SCons or rebuilding SDKs
* [Popup alpha without native composition](/mistakes/popup-alpha-without-native-composition.md) - compare desktop pixels as well as viewport alpha; account for screen origins
* [New translation-unit assumptions](/mistakes/new-translation-unit-assumptions.md) - check explicit includes, namespaces and container signatures in this fork
* [Native doc self-closing section](/mistakes/native-doc-self-closing-section.md) - validate embedded class help in editor startup as well as RST
* [Shared texture mip readback](/mistakes/shared-texture-mip-readback.md) - inspect owner mip chains, not assumed shared-view copy offsets
* [Deferred help after editor teardown](/mistakes/deferred-help-after-editor-teardown.md) - static worker callbacks need editor lifetime guards

* [Ran doctool with --gdscript-docs from the repository root](/mistakes/doctool-gdscript-docs-flag.md) - 567 stray XMLs and unrelated doc rewrites; use `--doctool .` alone and keep only the change's hunks

* [Reported a bug from runs that hadn't converged](/mistakes/conclusions-from-unconverged-runs.md) - repeat and converge before claiming a difference
* [Metrics that measured noise](/mistakes/metric-measured-noise.md) - measure the noise floor first, then pick thresholds
* [Ran a GI test with auto exposure and real-time timing](/mistakes/uncontrolled-test-conditions.md) - pin everything that adapts or animates over time
* [Assumed shader cost scales with work](/mistakes/assumed-cost-scales-with-work.md) - measure the code compiled out first
* [Tuned for speed before checking flicker](/mistakes/tuned-speed-before-stability.md) - run the whole suite per variant
* [Test script bugs looked like engine bugs](/mistakes/script-bugs-taken-for-engine-bugs.md) - fail fast on script errors, check tests on known answers
* [Credited a fix on 3 runs of a noisy test](/mistakes/three-runs-of-a-noisy-test.md) - know the test's spread on the baseline first
* [Mixed up an encoding convention](/mistakes/encoding-convention-mismatch.md) - check the value range of shared helpers before pairing them
* [Quoting broke generated scripts](/mistakes/generated-code-quoting.md) - put code in files, make edits all-or-nothing
* [A test setting lived in the animation callback](/mistakes/test-setting-in-animation-callback.md) - still tests ran with the wrong sun; check one final image of a new scene
* [Single-flag benchmark runs measured the defaults](/mistakes/powershell-single-arg-splat.md) - cast splatted arguments to [string[]], call array-taking scripts in-process, check each flag took effect
* [A restored shader source didn't rebuild its generated header](/mistakes/stale-generated-shader-header.md) - touch restored files; check the .gen.h when a shader change doesn't show
* [Recorded a long run of a scene that couldn't show the problem](/mistakes/long-run-of-an-unfit-scene.md) - check one frame shows the effect before a long run
* [A per-frame readback callback outlived the renderer](/mistakes/readback-callback-after-renderer-teardown.md) - guard static async callbacks with a lifetime flag; resolve quit crashes with the event log and a map file
* [A walking test that didn't walk](/mistakes/motion-test-that-did-not-move.md) - check the first and last frames of a motion test differ as intended
* [A flicker metric that could not see the flicker](/mistakes/metric-blind-to-the-artifact.md) - check crops around each event; measure the artifact, not a proxy; reproduce the user's exact motion
* [Judged a scene-side change on renderer-bound frame time](/mistakes/renderer-bound-frame-for-scene-changes.md) - code layout moves windowed MeshInstance3D frames 2-11%; judge on `op` and headless runs with a layout control
* [Built and benched five variants of one milestone](/mistakes/iterated-builds-instead-of-design.md) - profile and estimate hot-path cost first, one design, one build, one control
* [An interrupted .NET build left its objects for the standard build](/mistakes/interrupted-mono-build-shared-objects.md) - standard and .NET builds share objects; after stopping a .NET build, delete outputs written since, then rebuild
* [A test scene that could not quit](/mistakes/test-scene-without-hard-quit.md) - give every automated run `--quit-after`, check for `SCRIPT ERROR` before looping
* [Static test expected a spot shadow pass every frame](/mistakes/cached-positional-shadows-in-tests.md) - positional shadows are cached; make the shadow dirty in frames that must render it
* [Camera-facing splats were wound as back faces](/mistakes/billboard-winding-under-cull-disabled.md) - wind generated billboards clockwise from the camera; `cull_disabled` flips NORMAL on back faces
* [Streaming pressure budget sized from the total data](/mistakes/pressure-budget-from-total-size.md) - measure per-view working sets before choosing a pressure budget
* [GPU stage check read timestamps after a texture readback](/mistakes/timestamps-after-texture-readback.md) - read RD timestamps before get_image(); a readback stalls and begins a new frame
* [Averaged noisy frames after the tonemapper](/mistakes/tonemapped-noise-averages-darker.md) - compare brightness in linear HDR at a fixed exposure; a reference must not depend on spp
* [GPU buffer copy followed by compute writes broke D3D12](/mistakes/d3d12-buffer-copy-then-compute-write.md) - seed a buffer that compute writes with buffer_update, not buffer_copy; run new GPU paths on D3D12 too
* [Built the fix before timing the stages](/mistakes/fix-before-locating-the-cost.md) - time the suspect with start and end timestamps before building a fix for it
* [A single-frame render info comparison passed by timing luck](/mistakes/single-frame-render-info-comparison.md) - compare late or cyclic counters as sums over whole cycles; isolate parts with switches in one build
* [The viewport's GPU time missed work recorded before the viewport](/mistakes/viewport-time-misses-pre-viewport-work.md) - measure whole-frame GPU time for features that record work outside the viewport; never one GPU timestamp per object
* [A benchmark ran with the feature it measures inactive](/mistakes/bench-without-the-feature-active.md) - check counters and timings are nonzero before printing numbers; shared mesh+material batches CLOD objects out of CLOD
* [Separate runs had an order bias; a draw count was taken for the cost](/mistakes/separate-runs-order-bias.md) - alternate A/B settings inside one process with an A/A floor; remove the suspected counter and measure again before naming a cause
* [Warm A/B runs on a new exe measured the driver cache](/mistakes/warm-runs-on-a-new-exe.md) - cold run first for every build; NVIDIA's driver cache is per exe
* [The export template was built before the new module](/mistakes/template-older-than-the-module.md) - build the template after the module's last config change; check the class is in the template before an exported run
* [An engine limit capped the benchmark workload](/mistakes/engine-limit-capped-the-workload.md) - check ERROR lines and a workload sanity value before reading numbers; one CSV per row shape
* [SDK build outside the developer shell](/mistakes/sdk-build-outside-the-dev-shell.md) - build PhysX/Blast/Flow inside vcvars64 -vcvars_ver=14.44; CUDA 12.8 rejects v145
* [The path traced reference was the mean of tonemapped noisy frames](/mistakes/averaged-tonemapped-noisy-reference.md) - 16 spp frames averaged after tonemapping were ~6% too dark; make references at 128 spp and check that more spp does not brighten them
* [Flat-colored test scenes hid that OSC-GI's rays ignored textures and alpha](/mistakes/flat-test-scenes-hid-texture-gap.md) - all views used plain colors; a textured, alpha-scissor view went from 24.9 to 31.3 dB once hits read textures and alpha test
* [Temporal decisions that depend on the sample they weight bias the result](/mistakes/noise-correlated-history-decisions.md) - resets, history length or guiding driven by noisy values made dark entries drift 15 to 36% bright or dip 14% dark
* [A low-discrepancy sequence indexed by frame number for items updated every 4th frame](/mistakes/low-discrepancy-index-by-frame.md) - strided R2 creeps; index by the item's own update count
* [Physics checks left their bodies in the world](/mistakes/physics-checks-shared-one-world.md) - free earlier bodies before each spawn; a second body looks like solver weakness
* [A PhysX header note was recorded as measured behaviour](/mistakes/impulse-on-articulation-link.md) - 5.10 does apply eIMPULSE to links; measure the old path before naming a cause
* [The joint limit brake was applied as an outside torque](/mistakes/limit-brake-applied-as-outside-torque.md) - put damping-like terms in the drive, not addTorque
* [Claimed raycasts reported links after testing one path](/mistakes/claimed-both-raycasts-after-testing-one.md) - test the query path the caller uses

* [A real fix was dropped with the bug it had masked](/mistakes/rejected-armature-with-the-bug-it-masked.md) - after fixing the contaminating bug, measure the rejected change again
* [A drift fix was judged over three seconds](/mistakes/drift-judged-over-three-seconds.md) - run past the check window and see that the value stopped growing
* [Builds were only checked in folders that had built before](/mistakes/checked-only-on-a-used-machine.md) - fresh clone, empty package cache, read the CI result

* [A new native ABI was merged without running the ABI harness](/mistakes/new-abi-merged-without-the-abi-harness.md) - run the harness after any ABI change, with the changed assembly built in Release
* [A test meant to crash the engine took the machine down](/mistakes/crash-test-without-a-memory-limit.md) - run such tests under a memory limit, just past the edge
