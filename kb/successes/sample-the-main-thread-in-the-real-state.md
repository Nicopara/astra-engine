---
type: Success
title: Sampling the main thread in the project's everyday state found the largest startup cost
description: A gdb sampler on the main thread showed 26 of 34 samples in one theme signal, but only once the project's C# solution was built. Fresh project copies had hidden it.
tags: [success, measuring, editor, startup, gdb]
status: stable
generated: { by: claude_code/claude-opus-5-6, at: 2026-12-27T00:00:00Z }
---

# What worked

`perf` and attaching a debugger were both blocked, so gdb started the
editor itself, interrupted it on a timer and wrote the main thread's
stack each time. One sample per second was enough to see
`Theme::set_stylebox` under `ThemeContext::_emit_changed` in 26 of 34.

It took the right state to see it. The timings had used fresh project
copies, where no C# addon runs because nothing is built. The first run
after a C# build took tens of seconds longer in both the old and the new
build, which looked like a hang.

# Rule

- Measure the state people work in as well as the fresh one: solution
  built, addons active, caches filled.
- When a process looks hung, sample it before calling it a deadlock. This
  one was busy.
