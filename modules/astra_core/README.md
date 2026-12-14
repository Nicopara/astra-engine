# `astra_core` — Native C++ Core Simulation, Gravity, Spatial, & HAL Module

Native Godot 4.8 C++ module providing deterministic core subsystems exposed directly through `ClassDB` / `GodotSharp` (`using Godot;`):

## Exposed Classes & Singletons
- **`AstraGravityServer`** (Engine Singleton): Multi-planet radial gravity (`RegisterPlanet`; every planet in range adds its pull, fading over the outer 20% of its sphere of influence), oriented ship/station gravity boxes (`RegisterGravityBox`), flat-world default `(0, -9.81, 0)`, `GetGravity(pos)`, `GetUp(pos)`, `GetSurfaceBasis(pos, forwardHint)`, and `GetGravityBatch(positions)`.
- **`AstraLocomotionSolver`** (`RefCounted`): Native `PhysicsServer3D::body_test_motion` capsule sweep, step-up, slope/slide, and ground snap with automatic `AstraGravityServer` up-vector support.
- **`AstraBallisticsStepResult`** (`RefCounted`): Typed packed-SoA result of `AstraBallisticsServer.StepWithRaycasts` — parallel `PackedInt32Array` / `PackedVector3Array` / `PackedFloat32Array` / `PackedInt64Array` for projectile indices, impact positions, normals, impact speeds, and user data. No per-impact Dictionary or object allocation; consumed directly by the managed `BatchedBallisticsSystem.StepNative`. Step results are pooled: the server keeps a bounded pool (4) of result objects, reuses any result the caller has released (reference count back to 1), and refills its arrays in place — sized once per step to the segment count, trimmed to the actual impact count. A fresh object is allocated only when every pooled result is still caller-held or the pool is exhausted; a caller-held result is never mutated.
- **`AstraBallisticsServer`** (Engine Singleton): Fixed-capacity double-precision sector projectile pool with aerodynamic drag, `AstraGravityServer` gravity, swept raycasts, and direct `RenderingServer` MultiMesh updates. Returns an `AstraBallisticsStepResult`. With `MODULE_ASTRA_PHYSX_ABI_ENABLED` and an active PhysX space, one in-process `astra_physx_raycast_batch` (synchronous) resolves all segments and maps results back in projectile order; otherwise it falls back to `PhysicsDirectSpaceState3D::intersect_ray` per segment (Jolt / generic Godot, inactive PhysX, or non-PhysX builds). `SetForceGenericRaycasts(true)` forces the generic path; `GetLastStepBackend()` reports `"physx"`, `"generic"`, or `"none"` for the last step. Per-step query/result/MultiMesh buffers are reusable (no per-step allocation once warmed); one MultiMesh buffer upload per step.
- **`AstraSpatialHash3D`** (`RefCounted`): 3-scale (4 m / 16 m / 64 m over 128 m sectors) spatial hash with radius/cone queries and spherical trigger Enter/Stay/Exit tracking.
- **`AstraClock`** (`RefCounted`): Fixed-step 60 Hz physics / 20 Hz AI / 5 Hz streaming accumulator (`Advance(delta)` → `Vector3I`).
- **`AstraGpuUniformBus`** (Engine Singleton): Frame-deduplicated `RenderingServer.GlobalShaderParameterSet` batching.
- **`AstraCameraStack`** (`RefCounted`): Double-precision weighted camera mode blend with critically damped spring and Reverse-Z altitude clip output.
- **`AstraRegionStore`** (`RefCounted`): Sparse 32×32 2D region store (`.archreg`) and 3D planet chunk + `last_sim_time` persistence (`planet_<id>.astrachunks`) with Zstd compression.

## Verification
```powershell
.\bin\godot.windows.editor.x86_64.mono.console.exe --headless --script modules\astra_core\tests\test_astra_core_world.gd --quit
```
PhysX batch vs generic swept-ray equivalence (typed SoA result, `SetForceGenericRaycasts` / `GetLastStepBackend`, multimesh uploads, timing):
```powershell
.\bin\godot.windows.editor.x86_64.mono.console.exe --headless --script modules\astra_core\tests\test_astra_ballistics_equivalence.gd --quit
```
The managed side is covered by `frutiger-abi-fix\Tools\Game.Ballistics.Tests` (SoA consumption through `BatchedBallisticsSystem.StepNative`, PhysX-vs-generic equivalence, single multimesh upload, allocation and timing).
