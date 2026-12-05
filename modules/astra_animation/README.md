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
