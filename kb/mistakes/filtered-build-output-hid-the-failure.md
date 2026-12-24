---
type: Mistake
title: A filter on build output hid that the build had failed
description: A grep for errors, sorted and cut to a few lines, showed only warnings, so a failed C# build was found one step later, when the engine could not load its script.
tags: [build, dotnet, testing]
status: stable
generated: { by: claude_code/claude-opus-5-6, at: 2026-12-24T00:00:00Z }
---

# What happened

`dotnet build | grep "error|Warn" | sort -u | head -8` printed eight warnings that contained the word "error" in a
type name. The real error and "Build FAILED" sorted after them and were cut. The projects then started on the GPU
without their script.

In the same session a copy of the test binary run from outside `bin/` crashed in the Crypto tests, which find their
data relative to the executable. It looked like a regression until the unchanged build crashed in the same place.

It happened again the same day: the C# build printed its failure, but the import and the GPU run were in the same
command and started anyway. The run then waited for its full timeout without a script.

# Rule

Print the exit code or the final result line of a build before anything filtered, and check that the output file
exists. For dotnet, `-clp:ErrorsOnly` leaves out the warnings. Run the engine's tests from `bin/`. Chain the steps
after a build with `&&`, so that a failure stops them.
