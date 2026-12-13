---
type: Mistake
title: Headless SceneTree._initialize runs before the root is in the tree
description: In a headless --script test, the root is not in the tree during _initialize(), so a node added there is not in the tree either. Setting its global transform then prints "Condition !is_inside_tree() is true" from Node3D::get_global_transform, and the test looks like it has a fault in the code under test. Place nodes and set global transforms from the first physics frame.
tags: [tooling, godot-headless, testing, scene-tree]
status: stable
sources:
  - id: probe
    title: Headless probes on the astra-engine-0.3.0-physx editor build, 2026-12-13. Mode G (bare Node3D added in _initialize, then global_position set) and mode H (a scene instance, same) both printed the warning with inside_tree=false. Mode I (same scene, local position set) printed nothing. The same scene with the global position set from the first physics frame printed nothing.
generated: { by: claude_code/claude-haiku-5-5, at: 2026-12-13T00:00:00Z }
---

# Headless SceneTree._initialize runs before the root is in the tree

## What happened

A headless smoke test added a scene instance to `root` inside `SceneTree._initialize()`, then set `global_position` on it. Godot printed:

```
ERROR: Condition "!is_inside_tree()" is true. Returning: Transform3D()
   at: Node3D::get_global_transform (scene\3d\node_3d.cpp:673)
```

The test still passed, so the warning was easy to miss. It looked like a bug in the code under test, and it was not.

## Why

During `_initialize()` the `SceneTree` is still starting up, and its root is not yet in the tree. A node added to the root reports `is_inside_tree() == false` right after `add_child`. The first point where it is in the tree is a physics frame later.

Setting `position` (local) does not read the global transform, so it does not warn. Setting `global_position` does.

## Rule

* Create nodes in `_initialize()` if you like, but set global transforms and read world-space state from `_physics_process` (or `_process`), starting at frame 1.
* Check `is_in_group`, `get_nodes_in_group` and similar lookups from frame 5 or later, after `_ready` has run.
* When a headless log shows `at: Node3D::get_global_transform`, check whether the test read or wrote a global transform before the first frame before looking at the code under test.
