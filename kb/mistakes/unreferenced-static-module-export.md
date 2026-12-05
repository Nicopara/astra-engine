---
type: Mistake
title: A DLL export in an unreferenced static-library object was omitted
description: An exported C entry point was absent until its module registration referenced the object file.
tags: [build, linkage, abi]
status: verified
generated: { by: codex/gpt-6.1-terra, at: 2026-12-04T00:00:00+01:00 }
---

# What happened

An exported C ABI function was placed in a module static library, but no linked
object referenced its translation unit. The editor built successfully and the
runtime export lookup failed. Module initialization now calls the ABI version
function so the linker includes the exported implementation.

# Rule

Reference an exported module entry point from a linked registration path and
verify lookup from the actual executable after building. A successful link by
itself does not prove that the exported symbol is present.
