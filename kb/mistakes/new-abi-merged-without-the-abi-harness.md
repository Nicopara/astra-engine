---
type: Mistake
title: A new native ABI was merged without running the ABI harness
description: The active ragdoll added three exports and seven structs. The harness failed from that merge on and nobody ran it.
tags: [testing, abi, active-ragdoll]
status: stable
sources:
  - id: session
    title: Unifying the engine branch, 2026-12-14. Windows editor build, headless.
generated: { by: claude_code/claude-sonnet-5-5, at: 2026-12-14T00:00:00Z }
---

# A new native ABI was merged without running the ABI harness

## What happened

The active ragdoll ABI went in with its own `static_assert` lines and a passing
ragdoll suite. `devtools/test/astra_abi_runtime.ps1` was not run. It was failing
in four places: the export pattern did not match the header's `_EXPORT` macro,
a module's second header replaced its first, the central layout guards and both
size manifests had no ragdoll entries, and the runtime probe assumed one version
export per module. Three test counts were also stale from removing a module.

## Why it was hard to see

The module's own suite and the editor build both pass without any of this.

## Rule

After adding or removing an ABI header, struct or export, run the ABI harness
before committing. Build the changed managed project in Release first: the
managed layout probe prefers a Release assembly, even a stale one.
