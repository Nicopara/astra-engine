# `astra_core` — Native C++ Core Simulation, Gravity, Spatial, & HAL Module

Native Godot 4.8 C++ module providing deterministic core subsystems exposed directly through `ClassDB` / `GodotSharp` (`using Godot;`):

## Exposed Classes & Singletons
- **`AstraGravityServer`** (Engine Singleton): Multi-planet radial gravity (`RegisterPlanet`; every planet in range adds its pull, fading over the outer 20% of its sphere of influence), oriented ship/station gravity boxes (`RegisterGravityBox`), flat-world default `(0, -9.81, 0)`, `GetGravity(pos)`, `GetUp(pos)`, `GetSurfaceBasis(pos, forwardHint)`, and `GetGravityBatch(positions)`.
- **`AstraLocomotionSolver`** (`RefCounted`): Native `PhysicsServer3D::body_test_motion` capsule sweep, step-up, slope/slide, and ground snap with automatic `AstraGravityServer` up-vector support.
- **`AstraBallisticsServer`** (Engine Singleton): Fixed-capacity double-precision sector projectile pool with aerodynamic drag, `AstraGravityServer` gravity, native `PhysicsDirectSpaceState3D` swept raycasts, and direct `RenderingServer` MultiMesh updates.
- **`AstraSpatialHash3D`** (`RefCounted`): 3-scale (4 m / 16 m / 64 m over 128 m sectors) spatial hash with radius/cone queries and spherical trigger Enter/Stay/Exit tracking.
- **`AstraClock`** (`RefCounted`): Fixed-step 60 Hz physics / 20 Hz AI / 5 Hz streaming accumulator (`Advance(delta)` → `Vector3I`).
- **`AstraGpuUniformBus`** (Engine Singleton): Frame-deduplicated `RenderingServer.GlobalShaderParameterSet` batching.
- **`AstraCameraStack`** (`RefCounted`): Double-precision weighted camera mode blend with critically damped spring and Reverse-Z altitude clip output.
- **`AstraRegionStore`** (`RefCounted`): Sparse 32×32 2D region store (`.archreg`) and 3D planet chunk + `last_sim_time` persistence (`planet_<id>.astrachunks`) with Zstd compression.

## Verification
```powershell
.\bin\godot.windows.editor.x86_64.mono.console.exe --headless --script modules\astra_core\tests\test_astra_core_world.gd --quit
```
