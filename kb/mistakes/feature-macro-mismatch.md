---
type: Mistake
title: A feature macro that the build never defines hides a whole class
description: ffx_context.h was guarded by FFX_ENABLED while SCons defined FSR3_ENABLED, so the class silently did not exist for its own caller.
tags: [build, scons, preprocessor, cpp]
status: verified
generated: { by: hermes/savant, at: 2026-12-04T00:00:00+01:00 }
---

# What happened

`drivers/ffx/ffx_context.h` and `.cpp` were wrapped in `#ifdef FFX_ENABLED`,
but `SConstruct` defines `FSR3_ENABLED` for the `use_fsr3` option. Including
the header from `fsr3.cpp` therefore declared nothing, and the compiler
reported `'FFXContext' is not a class or namespace` at every use, plus a
cascade of `params` errors in unrelated functions.

# Rule

The guard macro in a feature's header must be the exact one the build sets.
When a file's API is suddenly "not a class or namespace" and the include is
present, grep the header's `#ifdef` against the `CPPDEFINES` in `SConstruct`
before looking at the C++.
