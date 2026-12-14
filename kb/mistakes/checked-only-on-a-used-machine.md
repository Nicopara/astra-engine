---
type: Mistake
title: Builds were only checked in folders that had built before
description: Old packages hid version pins that fail on a clean machine, and committed conflict markers and an always-failing CI job went unread.
tags: [build, testing, git, ci]
status: stable
sources:
  - id: session
    title: Fresh clone verification, 2026-12-14. Windows, empty package cache.
generated: { by: claude_code/claude-sonnet-5-5, at: 2026-12-14T00:00:00Z }
---

# Builds were only checked in folders that had built before

## What happened

A branch was reported as good after building in the working folder. A fresh
clone with an empty package cache showed otherwise:

- Managed libraries pinned `GodotSharp` `4.8.0-beta` while the engine builds
  `4.8.0-rc`. A leftover fork-built beta package satisfied the pin locally. On a
  clean machine NuGet takes the stock beta, which lacks the fork's classes, and
  a game project built against the engine fails to compile.
- A merge had committed conflict markers into the docs and their generator.
- The CI job had never passed. It compiled projects that need the fork's own
  `GodotSharp`, which a fresh checkout does not have.

## Why it was hard to see

Every local build and test passed. The package cache and the old `.nupkg` files
kept supplying what the sources no longer produce.

## Rule

- Before calling a branch good, clone it into an empty folder and build with an
  empty `NUGET_PACKAGES` and only the package sources a new machine would have.
- Change the `GodotSharp` pins when the version status in `version.py` changes.
- After a merge: `git grep -nE "^(<<<<<<< |>>>>>>> )"`. One GDScript parser
  test holds markers on purpose.
- Read the CI result after a push.
