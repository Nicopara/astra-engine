# `astra_audio` — Native C++ Acoustic Raytracing & Spatial Audio Module

Native Godot 4.8 engine module for spatial audio, exposing a strongly-typed Unity-like API to C# (`GodotSharp`) and GDScript with **zero external `.csproj` references** and **zero baking**.

The module always builds and registers its classes. `OpenALBackend` dynamically loads **OpenAL Soft** (`soft_oal.dll` / `libopenal.so.1` / `libopenal.1.dylib`, HRTF + EAX Reverb + Low-Pass Occlusion) for spatial playback. **Vercidium Audio** (`vaudionative.dll` / `libvaudionative.so`) provides the CPU acoustic raytracing, and is **optional and not shipped**.

## Vercidium Audio is optional (not shipped)

Vercidium Audio is a separately licensed third-party library. Its SDK header (`vaudio.h`) and EULA are **not included in this repository**, so the Vercidium integration is **off by default** (`vercidium_audio=no`).

In the default build the module compiles and links against an SDK-free stub that keeps the same classes and GDCLASS/C# API: `AstraAudioServer.initialize()` returns `false`, geometry adders return `0`/`false`, play/voice calls return `false`/`0`, `query_muffling()` reports `raytraced = false` with neutral gains (`gain_lf = gain_hf = 1.0`), `get_stats()` returns an empty dict, and `step()` / `wait_for_raytracing()` / `shutdown()` / `update_listener()` are no-ops.

To build with the Vercidium Audio integration:

1. Obtain the Vercidium Audio SDK from Vercidium and accept its EULA. Do not commit its files.
2. Either point SCons at the SDK include directory:

   ```bash
   scons ... vercidium_audio=yes vercidium_sdk=/path/to/vaudio/include
   ```

   or drop `vaudio.h` into the default gitignored location:

   ```
   modules/astra_audio/thirdparty/vaudio/include/vaudio.h
   ```

   (`modules/astra_audio/thirdparty/vaudio/` is gitignored, so the SDK files stay local.)

3. The Vercidium runtime library (`vaudionative.dll` / `libvaudionative.so`) is loaded at runtime from next to the executable; it is not shipped either. Without it, `AstraAudioServer.initialize()` returns `false`. OpenAL Soft (`soft_oal.dll` / `libopenal.so.1`) is likewise loaded at runtime.

The module's own source stays under the repository's MIT license; the separately licensed Vercidium SDK and runtime are not part of it — see the repository's [THIRD_PARTY_LICENSES.md](../../THIRD_PARTY_LICENSES.md).

## Exposed Built-in API (`using Godot;`)

### `AstraAudioServer` (Engine Singleton)
- **Lifecycle**: `Initialize(...)`, `Shutdown()`, `IsInitialized()`, `IsPlaybackActive()`, `IsHrtfEnabled()`, `MasterVolume`
- **Simulation**: `UpdateListener(position, forward, up)`, `Step()`, `WaitForRaytracing()`
- **Runtime Geometry** (zero baking, voxel & dynamic):
  - `AddBox(center, size, rotation, material)`
  - `AddVoxelChunkMesh(triangleVertices, transform, material)`
  - `AddVoxelGrid(width, height, depth, voxelScale, transform)` + `SetVoxel(...)` / `SetVoxelsBulk(...)`
  - `AddCollider(rootNode, material, recursive)`
  - `UpdateGeometryTransform(handle, transform)` / `RemoveGeometry(handle)`
- **Playback & Voices**:
  - `PlayOneShot(stream, position, volumeDb, pitchScale, minDistance, maxDistance)`
  - `PlayOneShotPcm(pcm16Bytes, channels, sampleRate, position, ...)`
  - `CreateVoice(...)`, `SetVoiceStream(...)`, `UpdateVoice(...)`, `PlayVoice(...)`, `StopVoice(...)`, `IsVoicePlaying(...)`, `DestroyVoice(...)`
  - `PrewarmStream(stream)`, `IsStreamReady(stream)`, `GetPendingDecodeCount()`
  - A stream is decoded to PCM once, on a `WorkerThreadPool` thread, never on the caller or under the server lock. The first `PlayOneShot` of a stream that isn't decoded yet returns `true` and starts the sound from `Step()` when the decode is done (dropped if that took over 0.5 s; at most 4 waiting per stream). A voice whose stream is decoding plays as soon as it is ready, and `IsVoicePlaying` is `true` meanwhile. Call `PrewarmStream` at load time so that first plays start at once. Buffers are cached by resource path (by instance for built-in streams).
- **Queries & Diagnostics**: `QueryMuffling(sourcePosition, waitForRaytrace)`, `GetStats()`

### Unity-like `Node3D` Components
- **`AstraAudioSource3D`**: Mirrors Unity's `AudioSource` (`Stream`, `VolumeDb`, `PitchScale`, `Loop`, `PlayOnAwake`, `MinDistance`, `MaxDistance`, `Play()`, `PlayOneShot(clip, volumeScale)`, `Stop()`, `IsPlaying()`, `GetMuffling()`).
- **`AstraAudioListener3D`**: Mirrors Unity's `AudioListener` (auto-syncs listener transform & calls `Step()` per frame).
- **`AstraAudioGeometry3D`**: Auto-registers child `CollisionShape3D` / `MeshInstance3D` geometry with a chosen `AstraAudioServer.Material`.

## Verification
```powershell
.\bin\godot.windows.editor.x86_64.mono.console.exe --headless --script modules\astra_audio\tests\test_astra_audio.gd --quit
```

## Managed SoundCue runtime

Reference `managed/Astra.Audio.csproj` from a .NET game to use `AstraSoundCue`,
`AstraSoundClass`, and `AstraSoundCueCompiler`. The compiler turns saved cue
graphs into Godot `AudioStream`s and uses `Astra.Dsp` for procedural synth nodes.
`AstraSoundCue` can configure standard Godot audio players or submit a spatial
one-shot to `AstraAudioServer`.

For project-authored `.tres` resources, use a project-local `[Tool, GlobalClass]`
script that inherits from the matching Astra resource type. Keep the script UID
when relocating an existing resource script and update its saved `res://` paths.
