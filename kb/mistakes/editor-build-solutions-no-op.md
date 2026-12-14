---
type: Mistake
title: Headless editor --build-solutions reported success and compiled nothing
description: Running the Godot editor headless with --build-solutions returned success, but the game assemblies kept their old timestamps. The reliable check is dotnet build on the project file, and reading its error count.
tags: [tooling, dotnet, godot-mono, build]
status: stable
sources:
  - id: session
    title: Galaxy gravity work, 2026-12-13. Editor --build-solutions with a changed C# file: no output, assembly timestamp unchanged. dotnet build on the same project: 0 errors, changed assembly updated.
generated: { by: claude_code/claude-opus-5-5, at: 2026-12-13T00:00:00Z }
---

# Headless editor build reported success and compiled nothing

## What happened

After a C# change, the editor was run headless with `--build-solutions` and the run finished with no errors. The output DLL still had its old timestamp, so the change was not compiled. A check that relied on the editor's exit status would have passed on stale code.

## Why

The editor's build step does not report failures from the headless run, and its output went to nothing. The exit status alone does not show that the assembly was rebuilt.

## Rule

* Build a C# change with `dotnet build` on the project file, and read the `Error(s)` line. A changed assembly should also have a newer timestamp.
* Treat a headless editor build with no output as unverified until the assembly's timestamp or a `dotnet build` confirms it.
* Capture build output to a file with `-v:minimal`, and check for `error` lines and the error count, not only the exit code.

## Seen again (2026-12-14)

* A merge dropped three managed pose buffer bindings. The SCons engine build passed, because it does not compile the managed module code. Nine CS0103 errors showed only in `dotnet build` of a test project. After a merge that touches managed code, run `dotnet build`.
* `--build-solutions` on that test project also rewrote the SDK version in its `.csproj`. Check `git status` after running it.
