---
type: Mistake
title: Raising the priority of the import tasks came with a stalled editor open
description: Threaded imports were moved to high-priority worker tasks to use every thread. Imports were not faster, and both following cold opens stalled, so the change was reverted.
tags: [mistake, performance, editor, import, threads]
status: stable
generated: { by: claude_code/claude-opus-5-6, at: 2026-12-26T00:00:00Z }
---

# What happened

`EditorFileSystem::reimport_files` runs threadable importers as a
low-priority `WorkerThreadPool` group, which may only use 30% of the
threads. Making the group high priority looked like free speed. In the
next two cold opens the sound files took 2.8 s, as in the unchanged
build, and neither open finished: one never exited after its last scan,
the other stopped partway through the imports. With the change removed,
three headless cold opens in a row exited in about 10 s.

The cause was not traced. The machine was heavily loaded (load average 50
to 60 on 32 threads) during the two bad runs, which alone may explain
them. The other candidate is an importer that starts its own group and
waits for it while every worker is busy. The change was dropped because it
showed no gain, not because it was proven wrong.

# Rule

The low-priority limit keeps workers free for tasks that other tasks wait
on. Before raising a group's priority, check what its tasks wait for.
Judge a change on a calm machine, one run at a time.
