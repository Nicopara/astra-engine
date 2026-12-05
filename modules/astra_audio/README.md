# Astra Audio (`Astra.Audio`)

Managed runtime raytraced audio engine module for Astra Engine, powered by:
- **Vercidium Audio v1.11.3** (`vaudio.dll`, 3D C# SDK) for zero-baking CPU raytraced occlusion, permeation, indoor/outdoor transitions, and EAX reverb estimation.
- **OpenAL Soft 1.25.2** (`soft_oal.dll` + `openal_soft_bindings` 1.0.10) for HRTF spatialization, real-time low-pass muffling filters, and EAX reverb playback.

## Layout

- `managed/Astra.Audio.csproj`: Net 10 managed engine library (`Astra.Audio`), exposed to the game via `<ProjectReference>`.
  - Defaults to `thirdparty/vaudio/production/x64/vaudio.dll` (269 KB, maximum performance, no debug window).
  - Pass `-p:AstraAudioUseDevSdk=true` to use `thirdparty/vaudio/dev/vaudio.dll` (includes Vercidium's live visualization debug window).
- `managed/thirdparty/vaudio/`: Staged Vercidium Audio v1.11.3 binaries and `LICENCE.txt`.
- `managed/thirdparty/openal/`: Staged OpenAL Soft 1.25.2 native libraries (`soft_oal.dll` for Windows).
- `tests/AstraAudioTests.csproj`: Standalone test and voxel raytracing microbenchmark suite.

## Public API (`Astra.Audio`)

- `AstraAudioRuntime`: Process-wide runtime lifecycle (`EnsureInitialized`, `Shutdown`, `IsPlaybackAvailable`). Set `ASTRA_DISABLE_VERCIDIUM_AUDIO=1` to force fallback to Godot's `AudioStreamPlayer3D`.
- `AstraAudioEngine`:
  - `Initialize(AstraAudioWorldConfig)` / `UpdateListener(pos, forward, up)` / `Step()`
  - Runtime geometry (no baking): `AddBox`, `AddVoxelGrid` + `SetVoxel`, `AddVoxelChunkMesh`, `AddGodotCollider`, `UpdateGeometryTransform`, `RemoveGeometry`
  - Playback & diagnostics: `PlayOneShot`, `PlayOneShotPcm`, `QueryMuffling`, `GetStats`

## Licensing Notes

- **Vercidium Audio SDK v1.11.3**: Proprietary SDK (`thirdparty/vaudio/LICENCE.txt`). Free for non-commercial use; a commercial licence is required before shipping revenue-generating products.
- **OpenAL Soft 1.25.2**: Licensed under **LGPL v2.1** and shipped as a separate dynamic library (`soft_oal.dll`) alongside the application.
