# `astra_world` — Native C++ World Partition, Significance, VFX Pooling, & Offline Sim Module

Native Godot 4.8 C++ module providing world-level culling, 3D chunk streaming, VFX pooling, shader prewarming, and offline planet/farm simulation exposed through `ClassDB` / `GodotSharp` (`using Godot;`):

## Exposed Classes & Singletons
- **`AstraWorldServer`** (Engine Singleton):
  - `EvaluateSignificanceBatch(...)`: single-pass C++ 6-plane frustum culling + 5-tier significance classification (`Critical`, `High`, `Medium`, `UltraFarImpostor`, `LowCulled`).
  - `ComputeStreamingCells(...)` (2D) & `ComputeStreamingChunks3D(...)` (3D planet-scoped Chebyshev hysteresis + predictive lookahead).
  - `SelectEvictedRagdolls(...)`: priority-scored ragdoll pool eviction.
- **`AstraVirtualSimServer`** (Engine Singleton):
  - **Layer 1 (O(1) Timestamp Catch-Up)**: `EvaluateCropCatchup(...)`, `EvaluateProcessorCatchup(...)`, `EvaluatePowerCatchup(...)`.
  - **Layer 2 (Headless Virtual Graph & Chunk Anchors)**: `RegisterVirtualNode(...)`, `LinkVirtualNodes(...)`, `StepVirtual(delta)`, `GetVirtualNodeState(id)`, `RegisterChunkAnchor(...)`, `GetAnchoredChunks(planetId)`.
- **`AstraVfxPool3D`** (`Node3D`): Pre-allocated ring-buffer pools for bullet decals, blood decals, and impact VFX.
- **`AstraShaderPrewarmer3D`** (`Node3D`): Off-camera PSO warmup quad node.

## Verification
```powershell
.\bin\godot.windows.editor.x86_64.mono.console.exe --headless --script modules\astra_world\tests\test_offline_sim.gd --quit
```
