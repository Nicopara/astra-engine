---
type: Success
title: Golden data from the compiled original made a float-heavy port bit-exact on the first build
description: Digests for the engine test were computed by loading the game's compiled terrain assembly in a small console tool, over grids picked by a coverage search; the C++ port matched all of them, then 42,568 chunks compared in play.
tags: [success, testing, determinism, abi]
status: stable
generated: { by: claude_code/claude-opus-5-5, at: 2026-12-23T02:15:00+01:00 }
---

# What

To port a managed terrain sampler to C++ with byte-identical output:

1. A console tool referenced the game's compiled assembly (not a copy of
   its source) and ran the real configuration code on a set of bodies.
2. A search mode scored candidate grids by what they covered (every material
   id, ponds, mountains, ocean, large coordinates) and dropped grids whose
   digests duplicated others; the first hand-picked grids were mostly flat ocean.
3. The tool printed the golden table as C++ for the doctest file.
4. The test went in first against a stub export (fails), then the port.
5. In play, an env flag ran both paths per chunk and counted differences.

# When to reuse

Any port where the old code stays the reference: generate goldens from the
built original, choose inputs by measured coverage, and add a both-paths
verify mode for the real workload. Write down the float rules (promotions,
FMA, libm, rounding mode) before writing the port; see
[native terrain columns](/project/native-terrain-columns.md).
