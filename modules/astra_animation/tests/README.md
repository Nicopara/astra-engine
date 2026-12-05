# Astra animation ABI tests

Build AstraAnimationTests.sln with the .NET SDK, then run this project with the
Astra .NET editor in headless mode. The process exits nonzero if a check fails.

The tests cover symbol loading, version and layout, positions, rotations,
scale, invalid inputs, atomic validation, complete transforms, collapsed and
degenerate bases, threading, object lifetime, and the version 1 entry point.
The same project can be exported with the Astra .NET template to check that the
API is present in the exported executable.

Set ASTRA_RUN_ANIMATION_BENCHMARK=1 when running to measure the narrow 85-bone
pose submission microbenchmark after warmup. Use a release export for timings.
