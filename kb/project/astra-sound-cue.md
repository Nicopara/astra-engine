---
type: Finding
title: Astra SoundCue runtime
description: Reuse the cue compiler and resource behavior through Astra.Audio while preserving saved game cues.
tags: [astra-audio, csharp, resources, export]
status: stable
generated: { by: codex/gpt-6, at: 2026-12-05 }
---

# Astra SoundCue runtime

`Astra.Audio` uses the Godot .NET SDK for its managed resource base types and
references the existing `Astra.Dsp` SDK for procedural cue nodes. The same
compiled `AudioStream` can configure standard Godot audio players or be sent
to the native `AstraAudioServer` for one-shot playback.

Godot stores a `res://` script path in authored `.tres` resources. A consumer
can inherit the engine types with project-local global-class scripts, preserve
their UIDs, and migrate the recorded script paths. A Windows fixture loaded
seven inherited sound classes, compiled 16 saved cues, and started one-shot
playback through a Godot audio player with the authoring addon absent.

Check that a Windows .NET export stages the managed data directory and that
the exported game reaches its cue checks. A fixture with C# files needs its
Godot solution file for export even when `dotnet build` and editor play pass.
