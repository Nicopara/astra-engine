# Astra Engine Animation System Audit — static pass plus headless probes (branch astra-engine-0.3.0-physx, HEAD 192687146a)

## Amendments

Append-only for corrections: the body is amended only where factually wrong, and each
change is logged here with the prior wording.

| # | Where | Change | Prior wording | Found by |
|---|-------|--------|---------------|----------|
| 1 | Findings, pose warping, swing flattening | First probe moved the foot bone's local offset, which the IK does not model; the numbers were invalid and were re-measured with a posed thigh. | (removed) | self-check, same session |

Static read of the engine source plus four headless probe scripts. No code changes, no
build, no frame-time measurement. Each claim quotes the file at the stated line or
reports the output of a probe listed under "Probes run".

---

## 1. How the animation system works

### 1.1 Stock pipeline (unmodified upstream code)

`git diff diginaat-upstream/module/osc-gi HEAD` is empty for `scene/animation`,
`scene/3d`, `scene/resources` and `servers/physics_3d`. The fork's renderer changes are
upscalers and viewports (`fsr3`, `xess`, `render_forward_clustered`, `renderer_viewport`);
no skeleton, skin or animation function differs from the base. One idle frame:

1. **Evaluate.** `SceneTree::process` runs `_process(false)` (`scene/main/scene_tree.cpp:808`).
   Every active `AnimationMixer` gets `NOTIFICATION_INTERNAL_PROCESS`
   (`scene/animation/animation_mixer.cpp:2418-2422`) and calls `_process_animation`
   (`:1026-1039`):
   - `_blend_init` (`:1071-1126`) builds the track caches once per binding change
     (`_update_caches`, `:662`; bone tracks at `:797-866`) and resets the accumulators.
   - `_blend_pre_process` is virtual. `AnimationPlayer` advances its playback list
     (`scene/animation/animation_player.cpp:307-333`). `AnimationTree` walks the node
     graph from the root (`animation_tree.cpp:663-729`); each leaf emits an
     `AnimationInstance` with time, delta, weight and per-track filter weights.
   - `_blend_process` (`:1234`) samples each track of each instance
     (`Animation::try_position_track_interpolate`, `scene/resources/animation.cpp:1183`,
     `:1263`, `:1343`) and accumulates into the track caches. Method, audio and
     animation-playback tracks run here too.
   - `_blend_apply` (`:1913-2086`) writes the caches to their targets: bones through
     `Skeleton3D::set_bone_pose_position/rotation/scale` (`:1942-1950`), node transforms,
     blend shapes and indexed properties.
2. **Pose storage.** Each `set_bone_pose_*` (`scene/3d/skeleton_3d.cpp:887-941`) stores
   the local pose and marks the bone's subtree dirty in nested-set order (`:545-562`).
   The first write in a frame queues one deferred `NOTIFICATION_UPDATE_SKELETON`
   (`:1002-1024`).
3. **Modifiers.** The deferred update is flushed right after the process pass
   (`scene_tree.cpp:811`). `NOTIFICATION_UPDATE_SKELETON` (`skeleton_3d.cpp:352-462`)
   recomputes dirty global poses (`:1157-1223`), backs up every bone pose, runs child
   `SkeletonModifier3D`s in order with a full dirty pass after each (`:1239-1277`), emits
   `skeleton_updated` (`:388`), uploads each bound skin to its RenderingServer skeleton as
   `global_pose * bind_pose` (`:390-449`), then restores the backed-up poses
   (`:451-458`).
4. **Rendering.** `MeshStorage::skeleton_bone_set_transform` writes 12 floats per bone
   (`servers/rendering/renderer_rd/storage_rd/mesh_storage.cpp:2618-2641`). Dirty
   skeleton buffers are uploaded once per frame (`:2720-2724`). `update_mesh_instances`
   (`:1326`) dispatches the skinning compute for instances culled into view
   (`:1382-1400`).

Everything in steps 1 to 3 runs on the main thread. `scene/animation/*.cpp` and
`skeleton_3d.cpp` contain no `Thread::`, `Mutex` or `WorkerThreadPool` use; the
thread-local `ProcessState` in `animation_tree.h:142-147` exists only for callers that
evaluate trees on their own threads.

### 1.2 Fork additions

| Piece | File | Where it joins the pipeline |
| --- | --- | --- |
| Pose batch ABI v1/v2 | `modules/astra_animation/astra_animation_abi.cpp` | Step 2: validates a whole batch, then calls the per-bone setters |
| `AstraPoseWarping3D` | `modules/astra_animation/astra_pose_warping_3d.cpp` | Step 3: a `TwoBoneIK3D` modifier (pelvis yaw, stride scale, foot locks, ground probes) |
| Kinematics solvers (v3) | `modules/astra_animation/astra_animation_kinematics.cpp` | None: pure math plus a global actor-id pose buffer |
| Blend helpers (v4) | `modules/astra_animation/astra_animation_abp.cpp` | None: nlerp blend, per-bone blend, 2D weights |
| ABP schema and stepper | `managed/Abp/AstraAnimBlueprint.cs` | None: data model plus state switching |
| Ragdoll to skeleton bridge | `managed/Rig/CustomBoneRigInstance.cs` | Step 2 (local poses) or step 4 (direct RenderingServer writes) |
| Managed wrappers | `managed/Native/AstraAnimationAbi.cs`, `AstraAnimationKinematics.cs` | Resolve exports with `NativeLibrary.GetMainProgramHandle` |

The legacy joint-drive module that existed at that commit (removed afterwards by the
active ragdoll plan) was only skimmed: its header and the tail of its ABI source.

### 1.3 How the game project uses it

- Player poses are authored by the game's ECS and submitted as one batch:
  `Packages/GameProject.ProceduralAnim/Bridge/AnimSubsystemBridge.cs:266`, with a
  per-bone managed fallback at `:291-292`. The `AnimationTree` on the player rig is
  disabled on purpose (`PureEcsPlayerAnimDriver.cs`).
- `AstraPoseWarping3D` is created by name through `ClassDB`
  (`PureEcsPlayerAnimDriver.cs:508-541`) with `ground_adaptation` on and foot-contact
  curves passed every frame.
- Ragdolls go through `CustomBoneRigInstance`.
- The ABP types are used only by the editor studio panel
  (`addons/AstraAnimBlueprintStudio/AstraAbpStudioPanel.cs:28-41`).

---

## 2. Findings

Severity reflects impact on the engine and on how the game project uses it.

### [MEDIUM] Pose warping: yaw snaps back in one frame when motion stops

`astra_pose_warping_3d.cpp:194-196` sets `yaw = 0` when planar speed drops below
0.05 m/s, and `:163-167` does the same when airborne. The ramp at `turn_speed`
(`:190`) is only used while moving. Probe B2: with `turn_speed = 3 rad/s` the pelvis
was at -1.0472 rad while turning and at 0.0000 rad one frame after stopping; the ramp
would need 0.35 s. The chest stays facing forward (counter-rotated spine), so the pop is
in the pelvis and hips. A fix is to move `yaw` toward 0 with `turn_speed` in both
branches.

### [MEDIUM] Pose warping: the ground stage pulls swing feet toward the floor

`astra_pose_warping_3d.cpp:281-283` blends the foot height toward the floor by
`clamp(1 - clearance / 0.08)` whenever a floor is found, including when the foot is not
in contact. Probe B1 (flat floor, foot locking off):

| Plant curve | Thigh pitch | Authored foot lift | Result |
| --- | --- | --- | --- |
| 0.0 (swing) | -0.05 to -0.20 rad | 0.9 / 2.0 / 3.3 / 4.8 cm | pulled 0.8 / 1.5 / 1.9 / 1.9 cm down |
| 0.0 (swing) | -0.30, -0.50 rad | 8.3 / 17.5 cm | unchanged |
| none (geometric) | -0.05 to -0.15 rad | 0.9 / 2.0 / 3.3 cm | fully on the floor |
| none (geometric) | -0.20 rad | 4.8 cm | pulled 1.9 cm down |

A clip can say "not planted" and still have its foot lowered inside 8 cm of the ground.
This matters for clips with low foot clearance, such as the crouch walks the game routes
through this modifier. A fix is to scale the height blend by the plant weight when a
curve is supplied and to keep the geometric rule only for clips without one.

### [MEDIUM] Modifier results are not in the pose that scripts read afterwards

Upstream behavior, relevant because the game reads bone positions for gameplay.
`skeleton_3d.cpp:451-458` restores the pre-modifier local and global poses after the
skins are uploaded. Probe B3: the pelvis yaw was -1.0472 rad during the update and
0.0000 rad from `get_bone_global_pose` afterwards. The game reads bone positions for
footsteps (`ArchFootstepAdapter.cs:188`, `CombatFootstepComponentAdapter.cs:251`), aim
assist, dialogue and AI perception through `GetBoneGlobalPose`, and nothing in the game
subscribes to `skeleton_updated` or `modification_processed`. With warping active those
positions are the un-warped ones, which differ from the rendered foot by the foot-lock
offset (about 0.10 m in the `kb/project/astra-pose-warping.md` pilot).

Related: a bone pose written from inside a `skeleton_updated` handler is also discarded by
that restore. Probe B4 wrote a thigh rotation from the handler; the stored rotation was
identity on the next frame.

### [MEDIUM] The "ABP runtime" evaluates state switches only

`AstraAnimBlueprint.cs` defines 17 node kinds (`:16-35`), but `AstraAbpRuntimeInstance.Step`
(`:349-369`) only decays a montage timer and picks the first matching transition.
No code samples clips, blends node outputs or fires notifies:

- `CrossfadeSec` (`:66`) is stored and set by the MCP tool (`AstraAbpMcp.cs:287`) and never read.
- `ClipPlayer`, `BlendSpace1D`, `SequenceEvaluator`, `BlendByBool`, cached poses,
  `MontageSlot`, `TwoBoneIK`, `SpringBoneChain`, `TwistBone` and the rest have no evaluator.
- `Notifies` (`:118`) is never fired.
- The only pose math is `BlendPoses`, `EvalBlendSpace2D` and `EvalCondition`
  (`:225-321`).

The commit title and the MCP tool description call this a "UE5-style ABP runtime". It is
an authoring schema. Either describe it as such or build the evaluation on the stock
`AnimationNode` types, which already implement these nodes.

### [MEDIUM] ABP condition numbers are parsed with the current culture

`AstraAnimBlueprint.cs:305` uses `double.TryParse(lr[1], out double rhs)`, which reads the
machine culture. Measured with the .NET API: on `de-DE` and `ro-RO` `"0.25"` parses as 25,
so the default condition `speed > 0.25` becomes `speed > 25`; on `fr-FR` the parse fails and
the fallback is 0. This machine is `en-US`, so the default template works here. The parse
needs `CultureInfo.InvariantCulture`.

### [MEDIUM] Three animation files exist twice and the game references the engine by absolute path

`CustomBoneRigInstance.cs`, `CustomSkeletonAsset.cs` and `AstraAnimationAbi.cs` live in
`modules/astra_animation/managed/` and again under a different namespace in
`Packages/GameProject.EngineCore/Rig/`. The copies have diverged: the
engine wrapper has `SlerpPoses`, `version >= 2` and diagnostic counters, the game wrapper
has none of them and tests `version == 2` (`AstraAnimationAbi.cs:69`). The game's pose path
uses its own copy (`AnimSubsystemBridge.cs:4`), while two game projects also compile the
engine's source project through a hard-coded path
(`GameProject.ProceduralAnim.csproj:18`, `TacticalCombatAndTraversal.csproj:20`).
The build breaks on any other checkout path, and a future ABI version bump would silently
move the game to the per-bone managed fallback. One source should be kept and referenced
through a property, as `GameProject.GodotAiMcp.csproj:14` already does.

### [LOW-MEDIUM] Ragdoll bridge interpolates the root position but not the child positions

`CustomBoneRigInstance.cs:297-300` lerps the origin for root bodies and takes
`current.Origin` for all others, while every rotation is interpolated. Read, not
measured in motion: a ragdoll moving at speed v gives each child bone a local offset of
up to v·dt against its parent at the start of a physics tick. That is 8.3 cm at 5 m/s and
60 Hz, 16.7 cm at 30 Hz, against a thigh length of about 0.43 m. It would show as bones
stretching and relaxing once per physics tick. It needs a visual check at the game's
physics rate.

### [LOW] ABI version does not describe the exported surface

The header declares version 3 and version 4 sections (`astra_animation_abi.h:68`,
`:151`), but `astra_animation_abi_version()` returns 2 (`astra_animation_abi.cpp:33-35`),
registration asserts 2 (`register_types.cpp:11`) and the contract test pins 2
(`tests/AstraAnimationTests.cs:61`). The managed wrappers probe symbols instead. A bump
to 3 or 4 is therefore safe in the engine and would break the game's copy (previous finding).

### [LOW] `astra_animation_slerp_poses` cannot carry scale or collapsed bones

The output basis is rebuilt from a quaternion (`astra_animation_abi.cpp:126`), so scale is
always 1. Sending that output through `apply_skeleton_transforms_v2` resets bone scale,
including the collapsed bases that the transform path exists to support. At that commit its only caller was the test program of the legacy joint-drive module,
which has since been removed, so it now has none.

### [LOW] The native pose buffer can only grow

`astra_animation_kinematics.cpp:16-17` keeps a global map keyed by actor id with no
per-actor removal. `astra_animation_clear_pose_buffers` has no caller in the engine or the
game. The game does not use `AstraAnimationKinematics` at runtime, so this is latent.

### [LOW] Native and managed fallbacks behave differently

- Rotation blend: nlerp in native (`astra_animation_abp.cpp:15-28`), slerp in the
  fallback (`AstraAnimBlueprint.cs:246`).
- Two-bone IK with degenerate input: with a zero root-to-target vector the native code falls
  back to Y (`astra_animation_kinematics.cpp:41`) and to the X then Y cross products for the
  bend direction (`:235-236`); the managed fallback uses Z and Y
  (`AstraAnimationKinematics.cs:252`, `:258`).
- `ASTRA_DISABLE_ANIMATION_ABI=1` is honored by `AstraAnimationAbi.cs:65` only. The ABP
  evaluator (`AstraAnimBlueprint.cs:209-223`) and the kinematics wrapper
  (`AstraAnimationKinematics.cs:69-93`) ignore it, so their fallbacks cannot be forced.

### [LOW] `eval_blendspace_2d` is inverse-distance weighting, not a blend space

`astra_animation_abp.cpp:83-100` weights every sample by `1 / (d² + 1e-4)`. All samples
contribute at every point and there are no axis extents or triangulation, so results
differ from `AnimationNodeBlendSpace2D`.

### [LOW] `AstraAnimBlueprintAsset` hides configuration errors

`LoadBlueprint()` (`AstraAnimBlueprint.cs:184-191`) returns the default template when the
JSON is empty and the file is missing, and `JsonFilePath` is read with `File.*` from an OS
path (`:132-133`), which does not open `res://` files inside an exported pack.

### [LOW] State machine stepper does not validate state ids

`AstraAbpRuntimeInstance` assigns `EntryStateId` (`:338`) and `ToStateId` (`:364`) without
checking that the state exists. A typo leaves the machine in an unknown state that no
transition can match. Transitions are first-match in list order.

### [LOW] Kinematics solver limits

- `solve_twist_bones` assumes a local Y twist axis (`astra_animation_kinematics.cpp:166-167`) and flips sign at `w < 0` (`:171-173`), which can flicker near a 180° twist.
- `solve_traversal_kinematics` (`:244-304`) ignores the forward vector, ground normal and `dt` inputs and returns fixed constants per mode.
- `solve_spring_chain` (`:121-156`) has no check for non-finite input.
- `retarget_fk` (`:183-205`) retargets rotations only; positions are not mapped.

### [LOW] Pose warping uses the non-interpolated skeleton transform

`astra_pose_warping_3d.cpp:169` reads `get_global_transform()` for world-space foot
anchors. The stock IK uses `get_global_transform_interpolated()`
(`scene/3d/two_bone_ik_3d.cpp:586`). With physics interpolation enabled, anchors would lag
the rendered skeleton by up to one physics step. The game has physics interpolation off.

### [LOW] Pose warping looks up bones by name every frame

`find_bone` runs each frame for the pelvis and each spine bone
(`astra_pose_warping_3d.cpp:203`, `:213`). Each is a linear scan. Fine for one player,
avoid for crowds.

### [INFO] Working tree

`modules/astra_animation/astra_animation_abi.cpp:134-140` has an uncommitted change that
adds explicit `float` casts in `astra_animation_slerp_poses`. Compiled in isolation with
MSVC 14.44: the committed form produces warning C4838 (narrowing), not an error. The
change is a cleanup; commit it or drop it.

### [INFO] What is solid

- The batch ABI validates object, bone count and every value before writing
  (`astra_animation_abi.cpp:12-27`, `:48-54`, `:71-85`) and enforces the main thread.
- The stock pipeline is untouched, so upstream fixes apply cleanly.
- `AstraPoseWarping3D` rejects non-finite input in every setter and clears anchors on
  takeoff, teleport and deactivation. Its regression test passes on the HEAD binary.

---

## 3. Probes run

All ran with `bin/godot.windows.editor.x86_64.mono.console.exe` (reported as
`v4.8.beta.mono.custom_build.192687146`) in headless mode from a scratch project outside
the repository, so no import cache was created in the checkout. Probes B1 to B4 are one
script, kept at `modules/astra_animation/tests/audit_probe_pose_warping.gd`; it prints
measurements and has no pass or fail exit code.

| Probe | Result |
| --- | --- |
| `modules/astra_animation/tests/test_pose_warping.gd` (upstream command) | `AstraPoseWarping3D tests passed`, exit 0 |
| B1: foot height with ground adaptation, posed thigh, flat floor | Table in the swing-feet finding |
| B2: pelvis yaw before and one frame after stopping, `turn_speed = 3` | -1.0472 rad, then 0.0000 rad |
| B3: pelvis yaw during the update versus stored afterwards | -1.0472 rad, then 0.0000 rad |
| B4: thigh rotation written in a `skeleton_updated` handler | stored as identity on the next frame |
| C1: `double.TryParse("0.25")` under `de-DE`, `ro-RO`, `fr-FR`, `en-US` | 25, 25, parse failed, 0.25 |
| C2: brace initialization of `float` from `double`, MSVC 14.44 | warning C4838 ×3, exit 0 |

Not run: the C# contract tests (`modules/astra_animation/tests/AstraAnimationTests.cs`),
the double-precision binary, and any frame-time measurement. The ragdoll interpolation
finding is from reading the code.

---

## 4. Suggested order of work

1. Ramp the pose-warping yaw to zero with `turn_speed` instead of resetting it.
2. Gate the ground height blend by the plant curve.
3. Parse ABP condition numbers with the invariant culture.
4. Read gameplay bone positions during `modification_processed`, or accept the offset knowingly.
5. Keep one copy of the rig bridge and reference it through a build property.
6. Decide whether the ABP is an authoring schema or gets a real evaluator.
