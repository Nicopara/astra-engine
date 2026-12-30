# Astra Engine Perf Audit — static pass (branch astra-engine-0.3.0-physx, HEAD 192687146a)

## Amendments

Append-only for corrections: the body is amended only where factually wrong, and each
change is logged here with the prior wording. No text is edited to fit a measurement.

| # | Where | Change | Prior wording | Found by |
|---|---|---|---|---|
| 1 | Findings, uniform bus | The hand-off to `multimesh_set_buffer` is a CoW refcount bump, not a second byte copy; cost is one allocation + one `memcpy` per flush. | "an allocation plus two copies of `instances * 12` floats per flush" | prop-core, review turn 1 |
| 2 | Findings, ballistics | Impact dictionaries carry **eight** string-keyed inserts, not five. | "a `Dictionary` with five string-keyed inserts" | prop-core, review turn 1 |

Static read of the engine source. No build, no benchmark, no code changes. Every claim
below is quotable from the file at the stated lines; nothing here is a frame-time
measurement.

Companion copy with the game-side context:
the game project's `Documentation/AstraEnginePerfAudit.md`.

---

## Findings

### [CRITICAL] `astra_particles` — multimesh and ribbon buffers rebuilt per frame

`modules/astra_particles/astra_particles_ecs.cpp:671-685`

```cpp
		PackedFloat32Array buf;
		buf.resize(int64_t(mm_instances) * 16);
		float *w = buf.ptrw();
```

`modules/astra_particles/astra_particles_ecs.cpp:627-661` (ribbon)

```cpp
		rs->mesh_clear(p_emitter->ribbon_mesh_rid);
		verts.resize(int64_t(n) * 2);
		cols.resize(int64_t(n) * 2);
		uvs.resize(int64_t(n) * 2);
...
		rs->mesh_add_surface_from_arrays(p_emitter->ribbon_mesh_rid, RSE::PRIMITIVE_TRIANGLE_STRIP, surf);
```

`buf` is sized to the allocation (`instances * 16` floats, 128 KiB at 2048) and filled
only for the live count, then handed to `multimesh_set_buffer`, which copies the whole
allocation again. Ribbon emitters discard and rebuild their GPU mesh every frame
(`mesh_clear` + `mesh_add_surface_from_arrays`) after allocating three packed arrays and
an `Array` of Variants. A persistent `PackedFloat32Array` member plus a vertex-buffer
update path would remove both the per-frame allocation and the full re-upload.

### [HIGH] `astra_core::AstraGpuUniformBus` — full buffer copy per flush

`modules/astra_core/astra_gpu_uniform_bus.cpp:74-77`

```cpp
	Vector<float> vec;
	vec.resize(expected);
	memcpy(vec.ptrw(), p_buffer.ptr(), (size_t)expected * sizeof(float));
	rs->multimesh_set_buffer(p_multimesh_rid, vec);
```

The copy exists only to satisfy `multimesh_set_buffer`'s exact-size precondition; it costs
an allocation plus one `memcpy` of `instances * 12` floats per flush. (Review correction:
the hand-off to `multimesh_set_buffer` is a CoW refcount bump, not a second byte copy.)
A caller-owned buffer that is already exact-sized removes it entirely; a cached staging
buffer keeps the `memcpy` and is therefore the weaker fix.

### [HIGH] `astra_core::AstraBallisticsServer` — pool-sized allocation per step, Dictionary per impact

`modules/astra_core/astra_ballistics_server.cpp:112-116`

```cpp
	Vector<float> mm_buf;
	int visible_count = 0;
	if (p_multimesh_rid.is_valid()) {
		mm_buf.resize((int)pool.size() * 12);
	}
```

`modules/astra_core/astra_ballistics_server.cpp:160-169`

```cpp
				Dictionary d;
				d["projectile_index"] = (int)i;
				d["position"] = ray_res.position;
				d["normal"] = ray_res.normal;
				d["collider_id"] = (uint64_t)ray_res.collider_id;
```

48 KiB allocated per step at the default 1024 pool, regardless of how many projectiles are
alive. Each impact builds a `Dictionary` with **eight** string-keyed inserts
(`:160-168`; an earlier draft said five — corrected in review), each key costing a `String`
allocation from a `const char*` literal, and the batch is returned as a
`TypedArray<Dictionary>` by value — which allocates even on the early-out at `:101`.

### [HIGH] `astra_core::AstraCameraStack` — Dictionary per frame

`modules/astra_core/astra_camera_stack.cpp:112-117`

```cpp
	Dictionary out;
	out["local_position"] = Vector3((real_t)(current_x - origin_x), (real_t)(current_y - origin_y), (real_t)(current_z - origin_z));
	out["rotation"] = current_rot;
	out["fov"] = current_fov;
	out["clip"] = compute_near_far_clip(current_y);
	return out;
```

One Dictionary allocation, four string inserts and four Variant boxes per frame, for a
payload of five numbers and a quaternion.

### [MEDIUM] `astra_core::AstraGpuUniformBus` — quadratic queue dedupe

`modules/astra_core/astra_gpu_uniform_bus.cpp:28-40`

```cpp
	for (uint32_t i = 0; i < pending.size(); i++) {
		if (pending[i].name == p_name) {
			pending[i].value = p_value;
			return true;
		}
	}
	pending.push_back({ p_name, p_value });
```

n parameters queued per frame cost n(n-1)/2 `StringName` comparisons. A per-frame
`HashMap<StringName, int>` index, cleared in `begin_frame`, makes it O(1).

---

## Coverage

Quoted and read: `astra_particles/astra_particles_ecs.cpp` (render sync + emitter step),
`astra_core/astra_gpu_uniform_bus.cpp` (whole file),
`astra_core/astra_ballistics_server.cpp` (step path),
`astra_core/astra_camera_stack.cpp` (step),
`astra_ui/nodes/astra_ui_root.cpp` (process handler — clean, work delegated to the C ABI),
`astra_world/astra_shader_prewarmer_3d.cpp` (clean, bounded by `frames_remaining`).

Pattern-scanned only: `astra_voxel`, `astra_lod`, `astra_animation`, `astra_fire`,
`astra_audio`, `astra_dsp`, `astra_atmosphere`, `astra_net`, `astra_mcp`, `astra_ai`,
`astra_pcg`, `astra_euphoria`, `astra_feel`, `astra_horde_nav`, `astra_physx_abi`.

Known unread per-frame path: `astra_ui/astra_ui_abi.cpp:393`
`astra_ui_root_step_and_render`. Outside this audit's module scope:
`modules/godot_physx/nodes/physx_particle_fluid_3d.cpp`, the third site of the multimesh
fix in HEAD.

This page is plain markdown and is not wired into `docs/index.html`; that needs
`docs/build_docs.py`.
