# Active ragdoll, reflex stack and motion matching: integration plan

Status: agreed and in progress. Phase 0 and the first milestone of phase 1 (articulation, actuator, balance, standing test) are complete and verified on the feature branch (2026-12-10). Next in phase 1: the real character rig, several ragdolls at once and a windowed cost measurement.

Source specification: the active ragdoll and motion matching handoff spec, which is not kept in the repository.
The decisions in section 1 were answered by the project owner on 2026-12-10.

## 1. Decisions

| # | Decision | Answer |
| --- | --- | --- |
| 1 | Legacy brand references | Delete the old active-ragdoll joint-drive module and every reference to its former brand. New solvers are written fresh in `modules/astra_animation` under neutral names. Breaking the animation ABI struct is accepted. |
| 2 | Ragdoll physics | One PhysX articulation per character. |
| 3 | Who is always-on | The player only in the first milestone. NPCs and crowds keep the current animation path. |
| 4 | What moves the player | The ragdoll's pelvis is the player body. Movement, collision and camera follow it. |
| 5 | Base pose source | Motion matching from the start. First database: the existing clips. Falls and get-ups use static poses until more clips exist. |
| 6 | New clips | They come later. The import and database tools are built now so clips can be added without code changes. |
| 7 | Networking | Out of the first milestone. Ragdoll state is not replicated. |
| 8 | Physics rate | 60 Hz for the whole scene. Stability comes from more solver iterations on the player's articulation. The physics engine steps one scene at one rate, so a single ragdoll cannot be sub-stepped. |
| 9 | Traversal | Wall kick, mantle and flight return in a later phase. The first milestone is flat ground, falls and getting up. |
| 10 | Code location | Native C++ in `modules/astra_animation` for search, actuation and reflex math, with a C# API in `Astra.Animation`. Gameplay decisions stay in the game's ECS. |
| 11 | Where changes are made | A separate branch and worktree in each repository. |
| 12 | Engine builds | The agent runs them with the options in `ASTRA_BUILD.md`. |
| 13 | Budget | 0.5 ms of main-thread time and 0.3 ms of GPU time per frame for the player ragdoll. |

## 2. What exists and what is reused

- **Articulation ABI** (`modules/astra_physx_abi/astra_physx_abi.h:147-188`): create, add capsule links, add to scene, destroy, `sync_and_drive` (reads link states and applies joint drive commands in one call), apply force or impulse, teleport root, sever a link. It already creates reduced-coordinate articulations with per-axis limits and force-limited drives, and sets solver iterations at creation (`astra_physx_abi.cpp:514`, currently 8 position and 2 velocity).
- **Game:** `FeatherstoneArticulationBackend.cs` wraps that ABI. `AnimationBaker.cs` bakes the 34 locomotion clips into the pose store the player driver reads today. The hero rig has a humanoid bone profile, and the hit-reaction system already tracks hit zones.
- **Replaced for the player only:** character-body movement, the pose writes from `PureEcsPlayerAnimDriver` and `AnimSubsystemBridge`, and the pose-warping node on the player. All of them stay in place for NPCs.

## 3. Target architecture

One physics tick at 60 Hz, in this order. Passes 0 to 3 only write into a command buffer. Pass 4 is the single point that touches physics.

| Pass | Name | Engine (native) | Game (C#) |
| --- | --- | --- | --- |
| 0 | Base pose | Motion matching search, static pose blending, inertialization, per-tick target clamping | Chooser inputs: muscle tone, grounded, disturbance, gameplay state; which database |
| 1 | Balance stepping | Capture point, two-bone leg IK, step arc | Step trigger tuning data |
| 2 | Protective reflex | Hand-stepping state machine, protective curl blend | None |
| 3 | Hit tone and trauma | Tone propagation, damping scaling, limit shift | Hit events from the combat system |
| 4 | Actuation | Drive targets and gains, soft-limit braking, upright and height stabilizers | None: one call into the articulation ABI |

- **Command buffer:** one entry per joint with target local rotation, stiffness scale and damping scale, as in the specification. It is a native struct array owned by the engine and filled through the C ABI.
- **Drives:** each entry becomes per-axis articulation drive targets with stiffness `k_p·s`, damping `k_d·√s` and a finite maximum force.
- **Soft limits:** braking torque grows quadratically in the outer band of each limit, on top of the joint's hard limit.
- **Stabilizers:** upright torque and a height spring on pelvis and chest, both scaled by leg and core tone and cut when airborne.
- **Motion matching:** features are the real pelvis velocity and angular velocity, foot positions and velocities relative to the pelvis, and the future trajectory. The near trajectory comes from the ragdoll's velocity, the far trajectory from stick input. The first search is a plain scan over the database; it is only replaced by an index if measurement requires it.
- **Database:** a binary resource built offline by a tool from the baked clip store. It stores one local pose per bone per frame, the root motion per frame and tags such as foot plant phases. Adding clips means rebuilding the file.
- **Static poses:** neutral body posture and protective curl are authored in Blender and exported by a script, as the specification requires.

## 4. Phases

Each phase ends with a running check before the next one starts.

0. **Setup and cleanup.** Create the branch and worktree in each repository. Delete the old active-ragdoll joint-drive module and its references. Build the editor in the engine worktree. Run the existing animation tests. Record the current player frame cost as the baseline.
   Check: tests pass in the worktree build; baseline numbers written down.
1. **Articulation and actuation** (specification steps 1 and 2). Build the humanoid articulation, raise its solver iterations, implement the command buffer, the bind-pose conversion, the drives, soft-limit braking and the two stabilizers.
   Check: headless scene where the ragdoll stands, survives pushes and stays inside the budget, measured by the stress test scene (section 6).
2. **Base pose** (step 3). Database builder, native search, inertialization, the chooser and the two static poses.
   Check: the ragdoll walks a flat course following a direction input with measurable foot sliding.
3. **The player becomes the ragdoll** (decision 4). Input becomes the desired trajectory, the camera follows the chest, the character body is removed for the player, and every system that read the player's old body is redirected.
   Check: in the game, the player walks, jogs, sprints, turns, stops, falls and gets up.
4. **Hits, tone and trauma** (step 4). Collision impulses, tone propagation across the bone graph, rotational impulses on heavy hits, shifted limits for dislocations.
   Check: a hit weakens the right limb, the ragdoll buckles, a heavy hit turns it in the air.
5. **Reflexes** (step 5). Capture point stepping, hand-stepping and the protective curl.
   Check: the ragdoll recovers from a shove with a step and braces or curls when thrown.
6. **Handoff and performance** (step 6). Disturbance scoring, airborne to settled transitions, face-up and face-down get-up routing, then a pass to bring the cost to budget.
   Check: milestone acceptance in section 5.

Phases 3 comes before 4 and 5 on purpose. Replacing the player body is the riskiest integration, so its problems surface before reflexes are built on top of it.

Later, outside this milestone: traversal moves, new clips, NPCs and networking.

## 5. Milestone acceptance

- On flat ground the player stands, walks, jogs, sprints, turns and stops through motion matching that queries the real ragdoll.
- The player falls when hit hard enough, settles into the neutral posture and gets up face-up and face-down.
- Player ragdoll cost is within 0.5 ms main thread and 0.3 ms GPU per frame.
- NPCs animate as before, and the existing engine and game tests still pass.

## 6. Stress test scene

A stress test project lives in `modules/astra_animation/tests/stress/`. It is its own small Godot project, so it runs headless on the worktree build without the game.

- **Scene:** flat ground with ragdolls in a grid, an optional moving pusher, and a camera.
- **Inputs on the command line:** ragdoll count, run length in seconds, push strength, database file.
- **Measured per physics tick:** time in each of passes 0 to 3, the actuation call, and the motion matching search.
- **Measured per frame:** physics step, idle process, render setup on the CPU, and GPU frame time.
- **Output:** minimum, median, 95th percentile, 99th percentile and maximum for every counter, written to a JSON report.
- **Pass or fail:** the run exits with an error when a counter is over the budget given on the command line.
- **Runs:** 1 ragdoll against the player budget, then 4, 16 and 64 ragdolls to see how the cost scales for NPCs, plus a control run with no ragdoll.

It is built in phase 1 and is the measurement for every later phase. Each phase stores its report next to this plan.

## 7. Risks

- **Contact impulses:** the articulation ABI has no contact reporting. Whether articulation links report contacts through the physics module is unverified. Fallback: derive impacts from velocity changes per tick.
- **Torque for soft limits:** braking needs a torque on a single link. The ABI applies forces and impulses; whether it has a torque operation is unverified.
- **Missing clips:** stumble, limp, get-up and flail do not exist, so those behaviours are pose blends and procedural ramps until clips are captured.
- **Player body swap:** camera, doorways, steps, spawning and every reader of the player's transform and velocity are affected. Phase 3 starts with an inventory of those readers.
- **Foot sliding:** a physics puppet will not follow the matched frames exactly. Mitigation: per-phase leg stiffness and foot friction from the specification.
- **Ground friction:** the ragdoll's feet against the voxel terrain collider is untested.
- **Worktree build:** most XeSS files and possibly the FSR 3 libraries are not tracked in git. The worktree needs the setup script or a copy of those folders before it can build.

## 8. Assumptions to confirm

- Historical notes in the game's `Documentation` folder that use the old brand name stay as records. Code, living docs and the engine are cleaned.
- The pose-warping node and the pose batch ABI stay in the engine until the milestone is done. Their two known issues stay open unless something still uses them afterwards.

## Decisions on falling and balance (10 December 2026)

- The player falls only when the game decides. Ordinary bumps never knock the
  character down; falls come from strong hits or scripted moments. The balance
  assist therefore has to hold a standing character through any ordinary shove,
  and falling is a state the game switches into, not an outcome of raw physics.
- Consistent means reliable: no random trips, and the character falls only in
  clear, repeatable situations.
- Off balance but not falling, the character catches itself with real steps
  chosen from the locomotion clips, not by leaning in place.
- After a fall it gets up by blending into a get-up animation from where it
  lies. Those clips do not exist yet and are added later.
