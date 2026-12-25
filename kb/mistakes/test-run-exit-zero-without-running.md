---
type: Mistake
title: A test run that ran nothing exited with 0
description: The engine's test runner returns 0 when it can't open its temp folder, and doctest's totals count cases outside a --first/--last range. Check for a summary and compare assertion counts.
tags: [testing, doctest]
status: stable
generated: { by: claude_code/claude-opus-5-6, at: 2026-12-25T00:00:00Z }
---

# What happened

The full suite was split into four processes with `--first` and `--last`, each with its own cache folder. The folders
didn't exist yet. `test_main` failed to open its temp folder and returned 0, so all four "passed" in 0 seconds.

With the folders in place, each part reported 1627 of 1627 passed: doctest's total includes the cases outside the range.

# Rule

* A test run counts only if it prints doctest's summary. Don't rely on the exit code.
* Give each parallel run its own existing `XDG_CACHE_HOME`: the runner erases its temp folder when it starts.
* For split runs, compare the sum of the assertion counts with one full run. The full suite takes about 15 seconds
  headless, so splitting it saves little.
