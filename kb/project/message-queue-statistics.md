---
type: Finding
title: Message queue overflow report no longer destroys queued messages
description: CallQueue::statistics(), printed when the queue is full, ran the destructors of every queued message. During flush() that double-freed run messages and called destroyed ones (SIGSEGV on game import). It is now read-only, starts at flush()'s position, lists the top callables by count and prints once per overflow.
tags: [core, message-queue, crash]
status: stable
sources:
  - id: upstream
    title: godotengine/godot core/object/message_queue.cpp at master, 4.4-stable, 4.5-stable and 4.6-stable, checked 2026-12-22; statistics() still destroys messages in all four.
  - id: test
    title: "[MessageQueue] Overflow during flush keeps queued messages intact", Linux editor build with tests=yes, 2026-12-22, base 62ebef2ccf.
generated: { by: claude_code/claude-opus-5-5, at: 2026-12-22T00:00:00Z }
---

# Message queue overflow report no longer destroys queued messages

## Bug

When a push finds the queue full, `push_callablep`, `push_set` and
`push_notification` print "Message queue out of memory" and call
`statistics()`. That function walked every page and ran `~Variant()` on each
argument and `~Message()` on each message, but left `pages_used` and
`page_bytes` as they were. If the overflow happened inside `flush()` (a
deferred call that queues more deferred calls), messages flush() had already
run were destroyed a second time, and messages it had not reached were
destroyed and then still called. The result was a SIGSEGV, preceded by
hundreds of "Object was deleted while awaiting a callback" lines read from
already-destroyed callables. Seen on `--headless --import` of a fresh copy of
the game.

Upstream Godot has the same code (master and 4.4 to 4.6)[^upstream], so the fix is
local.

## Fix

- `statistics()` only reads. While flushing, it starts at the first message
  `flush()` has not reached (`flush_page` / `flush_offset`, set under the
  lock after the pre-advance); everything before that is destroyed or being
  destroyed.
- The report lists `PENDING messages`, the null-target count, and per kind
  the 10 keys with the largest counts, largest first, then one line summing
  the rest. The flooding callable is the first `CALL` line.
- `get_statistics_text()` returns the same report as a String (used by the
  test). Output stays on stdout through `fprintf`, not the logger, because
  the logger can queue deferred calls into the full queue.
- The report prints once per overflow, on the first failed push since the
  queue was last emptied by `flush()` or `clear()`. Each failed push still
  prints its own "Failed method" line.

## Verification

The new doctest[^test] fills a two-page `CallQueue` from inside a flushed call,
with a `Ref<RefCounted>` argument on each message, until three pushes fail.
Afterwards each queued message ran exactly once with its argument, the
argument's reference count is back to 1, and the report reads
`CALL QueueFlooder::flood_target: 169.` On the old `statistics()` the same test
crashes with SIGSEGV. Full suite with the fix: 1547 of 1547 cases pass.

Not tested yet: the game import with a rebuilt binary.
