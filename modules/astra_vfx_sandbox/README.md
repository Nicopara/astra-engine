# Astra VFX Sandbox (`modules/astra_vfx_sandbox/`)

Split-Hybrid headless C++ VFX sandbox and live `RenderingDevice` `CompositorEffect` runtime for **Ad Astra Engine** (Godot 4.8 `.NET 10` / Mono).

## Architecture

1. **Zero-Dependency Headless C++ SDK (`sdk/astra_vfx_sdk.h`)**:
   - Standalone C++20 header (`AstraVfxParticlePod`, `AstraVfxFrameUniformsPod`, `AstraVfxSoftCanvas`, `AstraVfxCliArgs`) with zero Godot includes.
   - AI agents or developers compile & iterate out-of-process in ~1s without risking editor crashes or ABI issues (`sdk/examples/arc_slash/`).
2. **Engine-Agnostic Bundles (`.astravfx.json` / `AstraVfxBundle`)**:
   - Stores GLSL compute, vertex, and fragment stages, optional precompiled SPIR-V bytecode, pipeline metadata (`blend_mode`, `max_particles`, `soft_depth_fade`, `scratch_buffer_bytes`), and 4× `Vector4` custom uniforms.
3. **Live Cross-Platform RD Runtime (`AstraVfxCompositorEffect` + `AstraVfxRdRunner`)**:
   - Overrides `CompositorEffect::_call_render_callback` (running on Forward+ and Forward Mobile, stereo/multiview-aware) and dispatches compute + `draw_list_draw_indirect` onto the resolved color buffer while sampling scene Reverse-Z depth as a read-only `sampler2D`.
   - `AstraVfxInstance3D` publishes thread-safe POD snapshots to `AstraVfxSandboxServer` and falls back to an internal flipbook `MeshInstance3D` when `fallback_mode = Baked Flipbook` or `Auto Tier` on low-tier / RD-less targets.
4. **Headless Baker (`AstraVfxBaker`)**:
   - `bake_bundle_flipbook`: steps `AstraVfxRdRunner` on an isolated `RenderingDevice::create_local_device()` offscreen target and outputs PNG/EXR/WebP atlases + sibling `.gdshader`.
   - `bake_bundle_spirv_cache`: precompiles GLSL → SPIR-V for zero-runtime-compiler Android/release shipping.
   - `compile_and_run_cpp_sandbox` (`#ifdef TOOLS_ENABLED`): compiles & executes out-of-process C++ sandboxes.
5. **Editor Dock, C ABI & `.NET 10` / MCP 2.0**:
   - `VfxSandbox` main-screen editor plugin, 5 `extern "C"` ABI symbols (`astra_vfx_sandbox_*`), and `Astra.VfxSandbox` with 6 MCP 2.0 tools + `astra://vfx_sandbox/telemetry`.

## Shader Descriptor Set Contract

| Set | Binding | Compute Stage (`sim.comp.glsl`) | Vertex/Fragment Stages (`draw.{vert,frag}.glsl`) |
| --- | --- | --- | --- |
| `0` | `0` | `uniform FrameUniforms` (320B `std140`) | `uniform FrameUniforms` (320B `std140`) |
| `0` | `1` | — | `uniform sampler2D u_scene_depth` (Reverse-Z) |
| `1` | `0` | `buffer ParticleBuffer` (`AstraVfxParticlePod[]`) | `readonly buffer ParticleBuffer` |
| `1` | `1` | `buffer IndirectBuffer` (`VkDrawIndirectCommand`) | — |
| `1` | `2` | Optional `CustomScratchBuffer` (if `scratch_buffer_bytes > 0`) | Optional `CustomScratchBuffer` |

## Verification

```bash
# 1. Standalone C++ SDK compile & render
g++ -std=c++20 -O2 -fno-exceptions -Wall -Wextra \
  -Imodules/astra_vfx_sandbox/sdk \
  modules/astra_vfx_sandbox/sdk/examples/arc_slash/main.cpp \
  -o /tmp/arc_slash_sandbox && /tmp/arc_slash_sandbox --frames 8 --size 128 --out /tmp/arc_slash_out

# 2. ABI layout & mirror audit
python3 devtools/test/astra_abi_layout_audit.py

# 3. C++ unit tests (editor build with tests=yes)
./bin/godot.linuxbsd.editor.x86_64.mono --headless --test --test-case="*AstraVfxSandbox*"

# 4. .NET 10 SDK & MCP 2.0 tests
dotnet run --project modules/astra_vfx_sandbox/tests/AstraVfxSandboxTests.csproj -c Release
```
