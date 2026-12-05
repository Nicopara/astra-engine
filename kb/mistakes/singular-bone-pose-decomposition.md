---
type: Mistake
title: Decomposing a zero-scale bone emitted an error
description: A fully collapsed basis cannot be converted to a rotation by the ordinary skeleton pose setter.
tags: [animation, skeleton, abi, tests]
status: verified
generated: { by: codex/gpt-6.1-terra, at: 2026-12-04T00:00:00+01:00 }
---

# What happened

An ABI test submitted a fully zero basis to represent a severed bone. The
ordinary skeleton pose setter attempted to extract a rotation from that basis,
reported an error and returned a default rotation. An equivalence test that only
compared the final pose missed the engine errors.

# Rule

Treat a fully collapsed basis explicitly as zero scale with identity rotation.
Reject other degenerate bases before changing any bone. Inspect test logs for
engine errors as well as checking exit codes and final pose values.
