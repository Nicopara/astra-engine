---
type: Mistake
title: A log timestamper that started a process per line inflated a startup timing
description: A shell loop ran date for every output line of an editor cold open. At about 12 ms per line and 19,165 lines the harness itself held the editor back, and the stage times read from it were several times too long.
tags: [mistake, measuring, editor, startup]
status: stable
generated: { by: claude_code/claude-opus-5-6, at: 2026-12-26T00:00:00Z }
---

# What happened

A first look at the editor's cold open piped its output through a
`while read` loop that called `date` per line, to see when each stage
ran. With `--verbose` a cold open prints 19,165 lines. The pipe filled,
and the editor waited on its own `print` calls. The stage times from
that log (50 s of imports, 60 to 80 s of shader compiles, 6.5 s for the
help cache) set the plan for the work. Timed with an in-process reader,
the first scan took 17 s and the help cache 1 s.

# Rule

- Timestamp output inside one process (a small Python reader, or
  `ts` from moreutils), never with a command per line.
- Time one run with the output sent to a file. If that is faster than the
  timestamped run, the harness is part of the result.
- Don't time with `--verbose` unless the log itself is the subject.
