---
type: Success
title: Audit ABI declarations against the actual editor executable
description: Header-to-PE and in-process probes agree on missing exports and catch stale ABI versions without relying on managed fallback.
tags: [abi, testing, build, interop]
status: stable
generated: { by: hermes/glm-5.4, at: 2026-12-12T03:05:00+01:00 }
---

# What worked

`devtools/test/astra_abi_export_audit.py` reads every exported declaration from
the module ABI headers, parses the main editor executable's PE export table, and
reports both missing and unexpected `astra_*` exports. A managed probe hosted by
the editor independently resolves the same names through the main program handle
and checks module versions. The console executable is only a launcher, so the
audit rejects it as a target.

On the unchanged editor build at commit `2cb68c377`, the static and in-process
views agreed exactly: 217 of 253 declared exports were present, 36 were missing,
and no unexpected ABI exports were found. The runtime probe also reported four
version failures (animation still at 2, with net, PCG and world unavailable),
for 40 failures in total. Five parser/diff unit tests passed, including a small
synthetic PE fixture that distinguishes section raw sizes from raw-data pointers.

After adding explicit translation-unit anchors, the rebuilt editor returned 253/253
in both audits, with animation at version 4, net and PCG at 1, world at 2, and zero
runtime failures. The gate builds the managed module solution before reflection,
so a fresh worktree does not depend on assemblies left by an older checkout.

# Reuse

Run the static audit after every editor link and the runtime probe inside the
engine process. Do not treat a successful build or a managed fallback as proof
that a native entry point exists. Regenerate the probe's embedded expectation
list from the headers before building it, and require the probe's `TOTAL` marker
so an unloaded C# script cannot produce a false successful run.

The companion layout audit pins all 80 exported C structs with compile-time
assertions in one engine translation unit. Its MSVC-measured size manifest is
shared with a reflection probe over the built module assemblies: all 70 managed
mirrors, including renamed ones, must be sequential and match their native size.
The other ten structs have no managed mirror. The runtime runner runs the export,
native-layout and managed-layout checks before launching the editor probe.
