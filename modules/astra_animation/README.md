# Astra animation ABI

Astra Animation exposes a versioned in-process C ABI from the engine executable.
The game can resolve the exported symbols from its own process. Pointers refer to
caller-owned contiguous arrays that stay valid until the call returns. Pose
submission is restricted to Godot's main thread.

Version 2 accepts complete local skeleton poses in either of two forms.

- Position and quaternion arrays preserve each bone's existing scale.
- Transform arrays contain float32 basis columns and origin. They include scale
  and support a fully collapsed zero basis for severed bones.

The entire batch is validated before any bone is changed. Results distinguish
success, wrong thread, invalid arguments, invalid or freed skeleton, bone-count
mismatch, non-finite data and other degenerate bases. Version 1 remains exported
for existing clients.

The engine updates the live Skeleton3D so pose readers such as attachments,
footsteps and gameplay systems see the same result. RenderingServer-only uploads
are a separate path. A caller must supply the skeleton instance ID, an exact bone
count, and buffers with the layout declared in the ABI header.

The game-side AstraAnimationAbi wrapper detects the version and available
functions, returns detailed results and uses the managed fallback only when the
native entry point is unavailable. Set ASTRA_DISABLE_ANIMATION_ABI=1 to test
that fallback.

Build the Windows editor and .NET export templates using the commands in
ASTRA_BUILD.md. The tests directory contains a standalone .NET test project.
Build its solution and run the project with the Astra .NET editor in headless
mode. Export the test project with the Astra Windows release template to verify
the exported executable too.

Native code is compiled into the engine or export template. .NET game scripts
are normally shipped as managed assemblies with the .NET runtime. Startup and
frame-time gains must be measured for the actual game and are not guaranteed by
the presence of this ABI.

## Pose warping

Place `AstraPoseWarping3D` under a `Skeleton3D`. Configure the pelvis and order
the spine bones from pelvis to chest. Add one IK setting per leg with its
thigh, knee, and foot bones. The modifier derives the foot target and knee pole
from the animated pose and uses the existing two-bone IK solver.

Call `set_motion(velocity, animated_direction, animated_speed, grounded)`
before advancing the skeleton. The vectors use world space. Pass the movement
direction represented by the clip and its speed after applying the playback
rate. The modifier uses the horizontal velocity, caps and smooths pelvis yaw,
counter-rotates the spine, and scales foot stride along the warped direction.
Stationary and airborne poses pass through. Set the animated speed to zero to
apply orientation warping alone.

Enable `ground_adaptation` and set `foot_height` to the rig's ankle clearance
in metres. Ground probes use `ground_mask`. Pass the character body's RID to
`set_ground_excluded_body` to exclude it. Pass authored plant curves through
`set_foot_contact(leg, weight)`. A negative weight selects height-based contact
for clips without plant curves.

Planted feet hold a world-space anchor and adjust to the surface normal. Swing
blends the horizontal offset back to the authored trajectory. Takeoff, rig
teleports over 0.75 m and modifier deactivation clear anchors. Call
`clear_foot_locks()` for explicit warps that move the rig a shorter distance.

Run the headless modifier regression test with the rebuilt editor:

```powershell
.\bin\godot.windows.editor.x86_64.mono.console.exe --headless --script modules/astra_animation/tests/test_pose_warping.gd --quit-after 120
```
