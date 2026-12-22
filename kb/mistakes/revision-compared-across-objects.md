---
type: Mistake
title: A test compared one bundle's revision counter with another bundle's
description: The AstraVfxSandbox test checked that a reloaded bundle's revision was above the original bundle's. Revision is a per-object counter, so the check failed on every run (3 > 6), long before the particle work it was blamed on.
tags: [testing, vfx, astra_vfx_sandbox]
status: stable
sources:
  - id: base
    title: Linux editor build with tests=yes of the c3f7b70311 module state, 2026-12-22. "[AstraVfxSandbox]" run alone fails with CHECK( 3 > 6 ), the same as after the particle merge.
  - id: fix
    title: modules/astra_vfx_sandbox/tests/test_astra_vfx_sandbox.h after the fix, 2026-12-22. The case passes 39 of 39 assertions; the full suite passes 1545 of 1545 cases.
generated: { by: claude_code/claude-opus-5-5, at: 2026-12-22T00:00:00Z }
---

# What happened

- `AstraVfxBundle::revision` starts at 1 in every object and goes up by one on each change
  that alters the content hash. The RD runner caches compiled shaders by the bundle's
  instance id, plus revision and hash, so a per-object counter is correct.
- The test built `bundle` with five changing setters (revision 6), saved it, loaded it into
  a new `reloaded` (1, then 2 from the load), edited one shader (3) and checked
  `reloaded->get_revision() > bundle's revision before`. That compares two objects and is
  false on every run. It was never order-dependent or flaky.
- The full-suite failure first showed up during the particle merge and was blamed on it.
  It fails the same way on the base commit, with the case run on its own.

# Rule

- Compare a change counter only with the same object's earlier value.
- Before blaming a merge for a failing test, run that test on the base commit.
