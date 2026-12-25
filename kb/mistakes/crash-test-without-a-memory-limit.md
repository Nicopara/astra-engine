---
type: Mistake
title: A test meant to crash the engine took the machine down
description: A failing test parsed a value nested 100,000 deep before the depth limit existed. Memory use grew with the square of the depth, and the machine went down twice.
tags: [testing, memory, parser]
status: stable
generated: { by: claude_code/claude-opus-5-6, at: 2026-12-25T00:00:00Z }
---

# What happened

A review found that thousands of nested `min()` in a font size overflow the stack. The new test used 100,000 levels and
was run first without the fix, to see it fail. The parser copies the rest of the value at every level, 32 bits per
character, so by calculation the test needs tens of GB before the stack runs out. The machine has 30 GB. It went down
twice within about a minute of the test starting; the system log just stops, so the cause is inferred from the timing
and the calculation, not from an out-of-memory message.

After the first time the same command was run again without asking why the session had ended.

# Rule

* Run a test that is expected to crash, hang or use a lot of memory under a limit:
  `systemd-run --user --scope -p MemoryMax=4G -p MemorySwapMax=0 <command>`.
* Test a limit just past its edge (33 levels for a limit of 32) and at a moderate size. It fails as clearly.
* If a command ends the session, find out why before running it again.
