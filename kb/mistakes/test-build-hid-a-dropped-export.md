---
type: Mistake
title: A test build hid that a new ABI export was dropped by the linker
description: A new astra_voxel export passed every test, but the build without tests did not export it, because nothing in the engine referenced its object file.
tags: [abi, linker, testing, linux]
status: stable
generated: { by: claude_code/claude-opus-5-5, at: 2026-12-23T02:15:00+01:00 }
---

# What happened

A new export lived in its own `.cpp` in a module that is linked as a static
library. The engine was built with `tests=yes`, the doctest cases called the
export, and they all passed. The game binary is built without tests. There,
nothing referenced that object file, the linker left it out of the archive pull,
and `nm -D` showed 261 `astra_*` symbols with the new one missing. The game
would have quietly taken its managed fallback.

# Rule

* Check the exports on the binary that ships (built without tests):
  `nm -D --defined-only <binary> | awk '{print $3}' | sort`, diffed against the
  installed binary's list.
* A new ABI translation unit needs a link anchor in the module's
  `register_types.cpp` (as `astra_net`, `astra_pcg` and `astra_world` have), and the
  anchor's own name must not match the export pattern (`astra_*`), or it is exported too.
