---
type: Finding
title: Editor open time - what it was spent on, and what was changed
description: On a large C# game project the everyday editor open went from 26.6 to 7.9 s and a cold one from 47.1 to 27.1 s. Theme refreshes per stylebox, dock rebuilds per imported scene and previews for the whole project were the causes.
tags: [editor, startup, performance, import, theme]
status: stable
sources:
  - id: timing
    title: 2026-12-27, RX 6800 (RADV), 32 threads, Forward+, 1280x720 window in a headless Sway, isolated HOME. 3 alternating rounds, load average under 14 before each run. "Before" is the editor in daily use (484ca23080's code plus unreleased module work), "after" is 484ca23080 with these changes.
  - id: profile
    title: Main-thread stacks sampled by a gdb-launched editor, 2026-12-26 and 2026-12-27.
  - id: tests
    title: Full suite 1630 of 1630, headless Linux build with tests=yes. 263 astra_* exports, as before.
generated: { by: claude_code/claude-opus-5-6, at: 2026-12-27T00:00:00Z }
---

# Results

Medians of 3, in seconds.[^timing] "Usable" is the first frame after the first scan; "previews done" is when a
preview queued at that moment comes back.

| Open | Before: usable | After: usable | Before: previews done | After: previews done |
| --- | --- | --- | --- | --- |
| Warm, C# solution built, addons active | 26.6 (25.9-26.8) | 7.9 (7.6-8.5) | 27.3 | 8.1 |
| Cold: no `.godot`, empty caches | 47.1 (32.2-48.3) | 27.1 (22.2-27.1) | 82.7 (67.1 to over 110) | 27.1 |

An incremental `--build-solutions --quit` took 57-60 s on 484ca23080 (3 runs) and 22-40 s with the changes (5 runs,
median 23.5).

One open with the changes paused for 13 s before the addons started. 484ca23080 paused at the same point in some runs. It
did not happen in the timed rounds and was not traced.

# Causes

* **One theme refresh per stylebox.** A project addon sets dozens of styleboxes on the editor theme. Each one made
  every control in the editor update, on open and again on exit: 26 of 34 samples.[^profile] In the editor,
  `ThemeContext` now merges theme changes into one update at the end of the frame. A tool script that changes a theme
  and reads a control's theme item in the same call sees the old item until then. Games are not affected.
* **One FileSystem dock rebuild per imported scene.** `make_scene_preview` announced a file system change each time,
  although the reimport announces one at its end.
* **Previews for every file.** The dock's tree queued a preview, so a full load, for all 3,700 files. Now only files in
  expanded folders, or found by a search, ask for one.
* **A blocking `dotnet build` on every open** (1.5 to 4.7 s) to fill in the export dialog's buttons. It now runs when
  the dialog opens.

# Messages and the exit crash

* "Attempting to parent and popup a dialog" and "`is_visible_in_tree()` can only be accessed from the main thread" are
  gone, 18 in a headless cold open. So is the `EditorSettings` error at exit.
* The missing default `host/fxr` folder only printed with `--verbose`. It is a guess, so its absence is now silent.
* The crash after `--build-solutions` was seen once, before this work. 11 more incremental builds and 5 quits on
  484ca23080 did not crash. They did show the hazard: the script documentation thread kept loading scripts (23 to 67 of
  them) after teardown had begun, and nothing waited for it. It is now stopped and joined first (2 to 4 scripts, 9 of
  14 runs exited with 0).

# Not changed

* The help cache was already kept between opens. It is rebuilt for a different engine version, in about 1 s.
* Sound and texture imports already run on worker threads. Scenes import one at a time on the main thread, because
  each renders its thumbnail there. That is now most of a cold open; making it parallel is a larger change.
* Drawing only the thumbnail's viewport looked faster still, but almost no thumbnails were saved, so it was dropped.
  With the changes kept, all 103 scene thumbnails are pixel-identical.

[^timing]: See sources.
[^profile]: See sources.
