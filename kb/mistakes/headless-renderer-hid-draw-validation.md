---
type: Mistake
title: Shipped a GPU-buffer change checked only against the headless renderer
description: The in-place MPM isosurface passed its tests on the dummy RenderingServer, but its power-of-two vertex count failed RenderingDevice draw validation, so no fluid surface was drawn on a real GPU.
tags: [rendering, tests, godot_physx, mpm]
status: stable
sources:
  - id: regression
    title: Game run of fluid.tscn on astra-ui 4e198dc5e, 2026-12-22. No fluid surface, 899 "Vertex amount (...) must be a multiple of ... (3)" errors and 3 "p_data.is_empty()".
generated: { by: claude-code/claude-opus-5-5, at: 2026-12-22T00:00:00Z }
---

# What happened

`AstraDynamicTriangleSurface` (commit 618c071438) sized its triangle-list surface to
`next_power_of_2(max(n, 1024))` vertices. A power of two is never a multiple of 3, and
`RenderingDevice::draw_list_draw` refuses such a draw, so the surface was never drawn. An empty
update before the first soup also wrote to surface 0 of a mesh with no surface ("p_data.is_empty()").

The unit tests run on the dummy RenderingServer. It keeps no draw lists and its
`mesh_surface_update_vertex_region` is empty, so neither error can appear there. The real-GPU check
of that commit timed out and was logged as owed, then the binary was installed anyway. In the game's
open world each error under `--debug` also built a managed stack trace (about 23,000 a session).

# Rule

A change to a vertex or index buffer's size or layout isn't verified until it has been drawn on a
real GPU: the headless tests can't see draw validation. Write down the RenderingDevice's invariants
(vertex count a multiple of the primitive's, a surface exists before a region update) as test
assertions, because the dummy server won't enforce them. Don't install a binary while its GPU check
is still owed.
