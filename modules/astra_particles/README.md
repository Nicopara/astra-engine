# Astra Particles (`modules/astra_particles/`)

Data-oriented Structure-of-Arrays (SoA) ECS Particle Engine for **Ad Astra Engine** (Godot 4.8 + .NET 10).

## Architecture
- **Native C++ ECS Core (`astra_particles_ecs.{h,cpp}`)**: Contiguous `LocalVector` SoA buffers (`pos`, `prev_pos`, `vel`, `accel`, `age`, `lifetime`, `size`, `rot`, `angular_vel`, `color`, `seed`), `O(1)` swap-remove compaction, `WorkerThreadPool` parallel simulation, deterministic PCG32 PRNG, shape sampling (Point, Sphere, Box, Cone, Torus), forces (Gravity, Wind, Turbulence, Vortex, Attractor, Drag), plane collision + event ring buffer, sub-emitters, quality-tier budgets (Low/Medium/High/Epic), and `RenderingServer` `MultiMesh` batching.
- **ClassDB & Scene Node**: `AstraParticlesServer` singleton + `AstraParticleSystem` (`Node3D`).
- **PhysX collision (`ASTRA_BEHAVIOR_COLLIDE_PHYSX`)**: with a physics space set (`set_physics_space_rid`), the simulation stage only moves the particles; `step()` then casts the rays of every such emitter in one `astra_physx_raycast_batch` call from its own thread and applies the hits, the plane and the curves. Rays test static and moving bodies. Call `step()` from the main thread: a query from any other thread blocks until the physics server thread runs it (see `modules/astra_physx_abi/astra_physx_abi.h`).
- **Render sync**: each emitter's `MultiMesh` grows to the most particles it has had (powers of two, up to `max_particles`) and keeps its buffer between frames, so the per-frame upload follows the live count. A hidden emitter (inactive, muted, left out by solo, culled by distance) is set to zero instances once and not synced while hidden; a paused one keeps its last upload until its particles change.
- **Emitter render assets**: The emitter config dictionary accepts optional `render_mesh_path` and `render_material_path` resource paths. The ECS render sync loads them onto the emitter's `MultiMesh` and instance (and swaps them on `update_emitter_config`), so exported effects such as the TsubuNova Astra target can render billboard quads with a shared shader material. Empty paths keep the original bare MultiMesh behavior.
- **In-Process C ABI (`astra_particles_abi.{h,cpp}`)**: Flat `extern "C" __declspec(dllexport)` entry points for `.NET 10` (`NativeLibrary.GetMainProgramHandle()`).
- **Managed SDK & MCP 2.0 (`managed/Astra.Particles.csproj`)**: `AstraParticles` + `AstraParticlesMcp` (6 MCP 2.0 / Code Mode 2.0 tools + 2 telemetry/audit resources).
- **Editor Main-Screen Tab (`editor/astra_particle_audit_editor_plugin.{h,cpp}`)**: `ParticleAudit` main-screen tab modeled after `AssetLibraryEditorPlugin` for live emitter/behavior auditing, Solo/Mute/Pause/Burst controls, quality-tier switching, and Code Mode pipeline export.

## Verification
```powershell
# .NET 10 SDK & MCP 2.0 tests
dotnet run --project "E:\godot-dev\astra-engine\modules\astra_particles\tests\AstraParticlesTests.csproj" -c Release

# C++ Engine tests
cd E:\godot-dev\astra-engine
uvx --from scons --with zstandard scons platform=windows target=editor tests=yes object_prefix=t_ extra_suffix=tests -j 16
.\bin\godot.windows.editor.x86_64.tests.console.exe --test --test-case="*AstraParticles*"
```
