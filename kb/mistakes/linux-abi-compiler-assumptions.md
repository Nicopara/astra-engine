---
type: Mistake
title: Linux ABI builds assumed implicit headers and exception support
description: Include cerrno for the world seed parser and guard the LOD worker handler when building without C++ exceptions.
tags: [builds, linux, clang, abi]
status: stable
generated: { by: openai/gpt-6.3-astra, at: 2026-12-14T20:04:00Z }
---

The world seed parser uses `errno` and needs `<cerrno>` directly. The LOD
worker used an unconditional `try` in a template. Clang 21 rejected it
with the engine's default `-fno-exceptions`. Check `__cpp_exceptions` before
using the handler and invoke the same callback directly otherwise.

On Linux x86_64 at `408a5e5937` with these fixes, a standalone Clang 21
test passed with both `-fexceptions` and `-fno-exceptions`. It checked
numeric seed boundaries and overflow, then compared ten parallel LOD
evaluations of 16,384 inputs with the serial result.