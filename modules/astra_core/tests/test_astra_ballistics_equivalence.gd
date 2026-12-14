extends SceneTree
# PhysX batch vs generic swept-ray equivalence for AstraBallisticsServer.
#
# The auto step uses the in-process PhysX raycast batch when the build is
# PhysX-enabled with the ABI active (and force_generic_raycasts is off); the
# forced run uses PhysicsDirectSpaceState3D::intersect_ray. Both paths must
# produce identical SoA impact streams over the same scenario.
#
# Run from a scratch project. With [physics] 3d/physics_engine="PhysX" the
# auto run exercises the batch path; with the default engine it degrades to
# generic-vs-generic (still verifies the SoA contract and the switch).

const DT := 0.016
const SECTOR := 128.0
const CAPACITY := 512
const TIMING_STEPS := 100

var _failures := 0


func check(ok: bool, label: String) -> void:
	if ok:
		print("PASS: " + label)
	else:
		print("FAIL: " + label)
		_failures += 1


func build_world() -> Array:
	# Returns [space, [body, shape], [body, shape]]: two 4 m boxes at z = 10.
	var space := PhysicsServer3D.space_create()
	PhysicsServer3D.space_set_active(space, true)
	var walls := []
	for offset in [Vector3(0, 0, 10), Vector3(30, 0, 10)]:
		var shape := PhysicsServer3D.box_shape_create()
		# Box shape data is half-extents: a 4 m cube has half-extents (2, 2, 2).
		PhysicsServer3D.shape_set_data(shape, Vector3(2, 2, 2))
		var body := PhysicsServer3D.body_create()
		PhysicsServer3D.body_set_space(body, space)
		PhysicsServer3D.body_set_mode(body, PhysicsServer3D.BODY_MODE_STATIC)
		PhysicsServer3D.body_set_collision_layer(body, 1)
		PhysicsServer3D.body_add_shape(body, shape, Transform3D(Basis.IDENTITY, offset))
		walls.append([body, shape])
	return [space, walls]


func add_scenario() -> void:
	# p0: hits box A head-on. p1: flies over both boxes. p2: hits box B.
	# p3: misses everything. Mixed gravity and user data.
	AstraBallisticsServer.clear()
	AstraBallisticsServer.add_projectile(Vector3i.ZERO, Vector3(0, 0, 20), Vector3(0, 0, -90), 0.00762, 0.0, 9.81, 101)
	AstraBallisticsServer.add_projectile(Vector3i.ZERO, Vector3(5, 8, 20), Vector3(0, 0, -90), 0.00762, 0.0, 0.0, 102)
	AstraBallisticsServer.add_projectile(Vector3i.ZERO, Vector3(30, 0, 20), Vector3(0, 0, -90), 0.00762, 0.0, 9.81, 103)
	AstraBallisticsServer.add_projectile(Vector3i.ZERO, Vector3(60, 0, 20), Vector3(0, 0, -90), 0.00762, 0.0, 0.0, 104)


func record_step(space: RID) -> Dictionary:
	var res := AstraBallisticsServer.step_with_raycasts(space, DT, Vector3i.ZERO, 0xFFFFFFFF, RID(), 1.0, true)
	var impacts := []
	for i in range(res.get_impact_count()):
		impacts.append({
			"index": res.get_projectile_indices()[i],
			"position": res.get_positions()[i],
			"normal": res.get_normals()[i],
			"speed": res.get_impact_speeds()[i],
			"user_data": res.get_user_data()[i],
		})
	return {
		"backend": AstraBallisticsServer.get_last_step_backend(),
		"impacts": impacts,
		"alive": AstraBallisticsServer.get_alive_count(),
	}


func run_scenario(space: RID) -> Array:
	add_scenario()
	var log := []
	for s in range(400):
		var entry := record_step(space)
		log.append(entry)
		if entry.alive == 0:
			break
	return log


func same_impact(a: Dictionary, b: Dictionary) -> bool:
	if a.index != b.index or a.user_data != b.user_data:
		return false
	if (a.position as Vector3).distance_to(b.position as Vector3) > 0.001:
		return false
	if (a.normal as Vector3).dot(b.normal as Vector3) < 0.9999:
		return false
	if absf(a.speed - b.speed) > 0.01:
		return false
	return true


func same_step(a: Dictionary, b: Dictionary) -> bool:
	# The backend may legitimately differ (the auto run picks the PhysX batch
	# when active, the forced run always uses the generic path); equivalence
	# is about the SoA impact stream and survivor count, not the backend.
	if a.alive != b.alive:
		return false
	if (a.impacts.size() != b.impacts.size()):
		return false
	for i in range(a.impacts.size()):
		if not same_impact(a.impacts[i], b.impacts[i]):
			return false
	return true


func collect_impacts(log: Array) -> Array:
	var out := []
	for entry in log:
		out.append_array(entry.impacts)
	return out


func _initialize() -> void:
	run.call_deferred()


func run() -> void:
	AstraBallisticsServer.configure(CAPACITY, SECTOR)
	var world: Array = build_world()
	var space: RID = world[0]
	# Direct-space rays see newly created static bodies after one physics frame.
	await physics_frame

	# The step must hand back a typed SoA result, not a Dictionary array.
	AstraBallisticsServer.add_projectile(Vector3i.ZERO, Vector3(0, 0, 20), Vector3(0, 0, -90), 0.00762, 0.0, 9.81, 7)
	var probe := AstraBallisticsServer.step_with_raycasts(space, DT, Vector3i.ZERO, 0xFFFFFFFF, RID(), 1.0, true)
	check(probe is AstraBallisticsStepResult, "step returns AstraBallisticsStepResult")
	AstraBallisticsServer.clear()

	# Auto path (batch when PhysX + ABI are active).
	AstraBallisticsServer.set_force_generic_raycasts(false)
	var auto_log := run_scenario(space)
	var auto_backend: String = auto_log[0].backend
	print("INFO: auto backend = " + auto_backend)

	# Forced generic path (always the direct-space-state raycast).
	AstraBallisticsServer.set_force_generic_raycasts(true)
	var gen_log := run_scenario(space)
	var gen_backend: String = gen_log[0].backend
	AstraBallisticsServer.set_force_generic_raycasts(false)
	check(gen_backend == "generic", "forced run uses the generic path (got " + gen_backend + ")")

	# Step-by-step equivalence between the two paths.
	check(auto_log.size() == gen_log.size(), "same step count (" + str(auto_log.size()) + " vs " + str(gen_log.size()) + ")")
	if auto_log.size() == gen_log.size():
		var mismatches := 0
		for s in range(auto_log.size()):
			if not same_step(auto_log[s], gen_log[s]):
				mismatches += 1
				if mismatches <= 3:
					print("  first mismatch step " + str(s) + ": " + str(auto_log[s]) + " vs " + str(gen_log[s]))
		check(mismatches == 0, "identical SoA streams across " + str(auto_log.size()) + " steps (auto=" + auto_backend + ")")
	else:
		check(false, "identical SoA streams across steps")

	# SoA contract on the auto run: p0 and p2 hit, p1 and p3 fly free.
	var hits: Array = collect_impacts(auto_log)
	check(hits.size() == 2, "exactly two impacts in the scenario (got " + str(hits.size()) + ")")
	if hits.size() == 2:
		check(hits[0].index == 0 and hits[0].user_data == 101, "first impact is p0 with user data 101")
		check(hits[1].index == 2 and hits[1].user_data == 103, "second impact is p2 with user data 103")
		var n0: Vector3 = hits[0].normal
		var p0: Vector3 = hits[0].position
		check(absf(n0.z) > 0.99 and n0.dot(Vector3(0, 0, 1)) > 0.0, "p0 normal faces the projectile: " + str(n0))
		check(absf(p0.z - 12.0) < 0.05 and absf(p0.x) < 0.01, "p0 hits the front face of box A: " + str(p0))
		var p2: Vector3 = hits[1].position
		check(absf(p2.z - 12.0) < 0.05 and absf(p2.x - 30.0) < 0.01, "p2 hits the front face of box B: " + str(p2))

	# One MultiMesh upload per step: 4 live projectiles, none hit on step 0.
	var mesh := BoxMesh.new()
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.instance_count = 4
	mm.mesh = mesh
	if mm.get_rid().is_valid():
		add_scenario()
		AstraBallisticsServer.step_with_raycasts(space, DT, Vector3i.ZERO, 0xFFFFFFFF, mm.get_rid(), 1.0, true)
		var buffer := RenderingServer.multimesh_get_buffer(mm.get_rid())
		check(buffer.size() == 4 * 12, "one multimesh upload uses the allocated instance count (%d floats)" % buffer.size())
		var visible := RenderingServer.multimesh_get_visible_instances(mm.get_rid())
		check(visible == 4, "multimesh shows all live projectiles after step 0 (visible=%d)" % visible)
		for s in range(12):
			AstraBallisticsServer.step_with_raycasts(space, DT, Vector3i.ZERO, 0xFFFFFFFF, mm.get_rid(), 1.0, true)
		visible = RenderingServer.multimesh_get_visible_instances(mm.get_rid())
		check(visible == 2, "multimesh drops hit projectiles (visible=%d)" % visible)
		check(mm.instance_count == 4, "multimesh allocation is untouched by stepping")
	else:
		print("INFO: multimesh check skipped (invalid rid in this renderer)")

	# Timing: 512 free-flying projectiles, no space (integration only), then
	# against the live space (batch or generic depending on this build).
	AstraBallisticsServer.clear()
	for i in range(CAPACITY):
		AstraBallisticsServer.add_projectile(Vector3i.ZERO, Vector3(i * 0.5, i * 0.25, 0), Vector3(0.3, 0.0, -40.0), 0.00762, 0.25, 0.0, 7)
	var t0 := Time.get_ticks_usec()
	for i in range(TIMING_STEPS):
		AstraBallisticsServer.step_with_raycasts(RID(), DT, Vector3i.ZERO, 0xFFFFFFFF, RID(), 1.0, true)
	var us_free := Time.get_ticks_usec() - t0
	print("TIMING: %d projectiles x %d steps without a space took %d us (%.2f us/step)" % [CAPACITY, TIMING_STEPS, us_free, float(us_free) / TIMING_STEPS])
	check(us_free / TIMING_STEPS < 2000, "no-space step cost under 2 ms for 512 projectiles")
	var t1 := Time.get_ticks_usec()
	for i in range(TIMING_STEPS):
		AstraBallisticsServer.step_with_raycasts(space, DT, Vector3i.ZERO, 0xFFFFFFFF, RID(), 1.0, true)
	var us_space := Time.get_ticks_usec() - t1
	print("TIMING: %d projectiles x %d steps with space (backend %s) took %d us (%.2f us/step)" % [CAPACITY, TIMING_STEPS, AstraBallisticsServer.get_last_step_backend(), us_space, float(us_space) / TIMING_STEPS])
	check(us_space / TIMING_STEPS < 5000, "with-space step cost under 5 ms for 512 projectiles")

	# Result object reuse: the server pools its step results (bounded at 4).
	# Once the caller releases a result, the next step must hand back the same
	# object, and the number of live result objects stays bounded no matter how
	# many steps run (one output object per call, never one per impact).
	AstraBallisticsServer.clear()
	# One live projectile far from any geometry: each probe step runs the full
	# integrate/raycast/fill path on a non-empty pool, so the pooled result is
	# refilled in place, not just cleared on the early-return path.
	AstraBallisticsServer.add_projectile(Vector3i.ZERO, Vector3(100, 100, 100), Vector3(0, 0, -40), 0.00762, 0.0, 0.0, 5)
	var seen_ids := {}
	var first_id := -1
	var last_id := -1
	for step_i in range(64):
		var a := AstraBallisticsServer.step_with_raycasts(space, DT, Vector3i.ZERO, 0xFFFFFFFF, RID(), 1.0, true)
		var id_a: int = a.get_instance_id()
		if first_id < 0:
			first_id = id_a
		last_id = id_a
		seen_ids[id_a] = true
		a = null  # release it: only the server's pool keeps the object alive
	check(first_id == last_id, "step result object is reused once the caller releases it (same object on the first and last of 64 steps)")
	check(seen_ids.size() <= 4, "at most 4 distinct result objects are allocated across 64 steps (got " + str(seen_ids.size()) + ")")

	# Tear down.
	AstraBallisticsServer.clear()
	for wall in world[1]:
		PhysicsServer3D.free_rid(wall[0])
		PhysicsServer3D.free_rid(wall[1])
	PhysicsServer3D.free_rid(space)

	if _failures == 0:
		print("ALL BALLISTICS EQUIVALENCE TESTS PASSED (auto backend: " + auto_backend + ")")
		quit(0)
	else:
		print("%d BALLISTICS EQUIVALENCE TEST FAILURES" % _failures)
		quit(1)
