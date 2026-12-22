---
type: Mistake
title: A static review reported p_wait = false; the argument was on the line after the lambda
description: The Dec 22 engine review read only the lambda of each run_on_physics_thread call in astra_physx_abi.cpp and missed the trailing true, so it reported a use-after-return that the code doesn't have.
tags: [review, physx, threading]
status: stable
sources:
  - id: code
    title: modules/astra_physx_abi/astra_physx_abi.cpp at c3f7b70311; all 11 calls end in "}, true);". The argument has been there since 2ae594e82e (2026-12-04).
  - id: test
    title: modules/astra_physx_abi/tests/test_astra_physx_abi.h, Linux editor build with tests=yes, 2026-12-22.
generated: { by: claude_code/claude-opus-5-5, at: 2026-12-22T00:00:00Z }
---

# A static review reported p_wait = false; the argument was on the line after the lambda

## What happened

The review flagged every PhysX ABI entry point as critical: a `[&]` lambda
queued with `p_wait = false`, results read before it ran, and the lambda later
writing into a dead stack frame. The person picked it as the first fix. Every
call already passes `true`, on its own line after the lambda's closing brace,
so the queries wait and the results are complete on return.[^code] A
regression test that queries from other threads, with physics on the main
thread and on its own thread, passes on the unchanged ABI.[^test]

The real hazard was nearby: a query from a worker thread blocks until the
physics server thread runs it, and without a physics thread that is the main
thread. The particle module cast one ray per particle from worker threads
that the main thread waits on (see
[particle PhysX collision](/project/particle-physx-collision-batch.md)).

## Rule

When a review claims a call passes a default argument, read the whole call to
its closing parenthesis, including lines after a multi-line lambda, and say so
in the evidence. A claim of memory corruption needs a test that shows it
before it is ranked critical.
