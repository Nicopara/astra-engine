---
type: Mistake
title: Two references ran the Astra Razor generator twice
description: A direct analyzer project reference duplicated generation once the consumer restored the SDK package containing the same generator.
tags: [astra-ui, razor, csharp, nuget]
status: stable
generated: { by: codex/gpt-6, at: 2026-12-05 }
---

# Two references ran the Astra Razor generator twice

A Windows .NET project referenced the local `Astra.UI.Razor` project as an
analyzer. After it restored `Godot.SourceGenerators` with `Astra.UI.Razor.dll`
in the package, Roslyn ran both copies and reported duplicate members in the
generated component classes. The build succeeded with the analyzer supplied by
the package alone. Projects that exercise the generator directly, such as
`AstraUITests`, can use the project reference as their sole analyzer input.

When repacking the same version, refresh that version in the local NuGet cache
and compare the restored analyzer hash with the tested build. Check the
generated source for the expected output. The Razor regression test exercises
single-pass entity decoding and checks encoded quotes, braces, newlines and `@`
alongside a C# binding.
