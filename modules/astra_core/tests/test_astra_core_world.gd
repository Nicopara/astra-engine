extends SceneTree

func _initialize() -> void:
	run.call_deferred()

func run() -> void:
	# 1. AstraClock
	var clock := AstraClock.new()
	var ticks := clock.advance(0.1) # 100ms -> 6 physics (60Hz), 2 AI (20Hz), 0 streaming (5Hz)
	assert(ticks == Vector3i(6, 2, 0), "AstraClock 100ms ticks mismatch: " + str(ticks))
	ticks = clock.advance(0.1)
	assert(ticks == Vector3i(6, 2, 1), "AstraClock 200ms ticks mismatch: " + str(ticks))
	print("AstraClock OK: ", ticks)

	# 2. AstraSpatialHash3D
	var sh := AstraSpatialHash3D.new()
	sh.configure(256, 16)
	assert(sh.insert(101, 10.0, 0.0, 10.0, 1.0, 1), "SpatialHash insert 101 failed")
	assert(sh.insert(102, 50.0, 0.0, 10.0, 1.0, 1), "SpatialHash insert 102 failed")
	var near := sh.query_radius(11.0, 0.0, 10.0, 5.0, 1)
	assert(near.size() == 1 and near[0] == 101, "SpatialHash query_radius mismatch: " + str(near))
	assert(sh.register_trigger(7, 10.0, 0.0, 10.0, 4.0, 1), "Register trigger failed")
	var ev := sh.step_triggers()
	assert(ev.size() == 1 and ev[0]["type"] == 0 and ev[0]["entity_id"] == 101, "Trigger Enter mismatch")
	print("AstraSpatialHash3D OK")

	# 3. AstraBallisticsServer (typed SoA result against a valid physics space)
	AstraBallisticsServer.configure(128, 128.0)
	var space := PhysicsServer3D.space_create()
	PhysicsServer3D.space_set_active(space, true)
	var box_shape := PhysicsServer3D.box_shape_create()
	# Box shape data is half-extents: a 2 m cube has half-extents (1, 1, 1).
	PhysicsServer3D.shape_set_data(box_shape, Vector3(1, 1, 1))
	var box_body := PhysicsServer3D.body_create()
	PhysicsServer3D.body_set_space(box_body, space)
	PhysicsServer3D.body_set_mode(box_body, PhysicsServer3D.BODY_MODE_STATIC)
	PhysicsServer3D.body_set_collision_layer(box_body, 1)
	PhysicsServer3D.body_add_shape(box_body, box_shape, Transform3D(Basis.IDENTITY, Vector3.ZERO))
	# Direct-space rays see newly created static bodies after one physics frame.
	await physics_frame
	# A projectile 10 m in front of the box, flying straight at it, no drag.
	var p_idx := AstraBallisticsServer.add_projectile(Vector3i.ZERO, Vector3(0, 0, 10), Vector3(0, 0, -100), 0.00762, 0.0, 9.81, 42)
	assert(p_idx == 0 and AstraBallisticsServer.get_alive_count() == 1, "Ballistics add failed")
	var res := AstraBallisticsServer.step_with_raycasts(space, 0.016, Vector3i.ZERO, 0xFFFFFFFF, RID(), 1.0, true)
	assert(res is AstraBallisticsStepResult, "step_with_raycasts must return an AstraBallisticsStepResult")
	var hit_step := -1
	for s in range(64):
		res = AstraBallisticsServer.step_with_raycasts(space, 0.016, Vector3i.ZERO, 0xFFFFFFFF, RID(), 1.0, true)
		if res.get_impact_count() == 1:
			hit_step = s
			break
	assert(hit_step >= 0, "Projectile never hit the box")
	assert(res.get_projectile_indices().size() == 1 and res.get_positions().size() == 1
			and res.get_normals().size() == 1 and res.get_impact_speeds().size() == 1
			and res.get_user_data().size() == 1, "SoA impact arrays must all carry one entry")
	assert(res.get_projectile_indices()[0] == 0, "Impact must carry the projectile pool index")
	var hit_pos: Vector3 = res.get_positions()[0]
	var hit_normal: Vector3 = res.get_normals()[0]
	assert(absf(hit_pos.z - 1.0) < 0.05 and absf(hit_pos.x) < 0.01 and absf(hit_pos.y) < 0.05,
			"Impact position mismatch: " + str(hit_pos))
	assert(absf(hit_normal.z) > 0.99 and absf(hit_normal.x) < 0.01 and absf(hit_normal.y) < 0.01,
			"Impact normal mismatch: " + str(hit_normal))
	assert(hit_normal.dot(Vector3(0, 0, 1)) > 0.0, "Impact normal must face the incoming projectile")
	var impact_speed: float = res.get_impact_speeds()[0]
	assert(impact_speed > 99.5 and impact_speed < 100.5, "Impact speed mismatch: " + str(impact_speed))
	assert(res.get_user_data()[0] == 42, "Impact user_data mismatch")
	assert(AstraBallisticsServer.get_alive_count() == 0, "Hit projectile must die")
	# A step without a physics space advances the projectile without querying.
	AstraBallisticsServer.clear()
	AstraBallisticsServer.add_projectile(Vector3i.ZERO, Vector3(0, 10, 0), Vector3(0, 0, -100))
	var free_res := AstraBallisticsServer.step_with_raycasts(RID(), 0.016, Vector3i.ZERO)
	assert(free_res is AstraBallisticsStepResult and free_res.get_impact_count() == 0, "Ballistics step failed")
	assert(AstraBallisticsServer.get_alive_count() == 1, "Ballistics step failed")
	AstraBallisticsServer.clear()
	PhysicsServer3D.free_rid(box_body)
	PhysicsServer3D.free_rid(box_shape)
	PhysicsServer3D.free_rid(space)
	print("AstraBallisticsServer OK (SoA result, impact at step %d, speed %.2f)" % [hit_step, impact_speed])

	# 4. AstraCameraStack
	var cam_stack := AstraCameraStack.new()
	cam_stack.reset_pose(0.0, 5.0, 0.0, Quaternion.IDENTITY, 70.0)
	cam_stack.set_mode_target(AstraCameraStack.MODE_ORBIT, 10.0, 5.0, 0.0, Quaternion.IDENTITY, 80.0, 1.0)
	var cam_res := cam_stack.step(0.05)
	assert(cam_res["local_position"].x > 0.0, "CameraStack spring did not move toward target")
	print("AstraCameraStack OK: ", cam_res["local_position"])

	# 5. AstraRegionStore (in-memory + ZSTD disk save/load)
	var store := AstraRegionStore.new()
	var tmp_dir := OS.get_cache_dir().path_join("astra_region_test")
	store.open(tmp_dir)
	var payload := PackedByteArray([1, 2, 3, 4, 5, 6, 7, 8])
	store.set_cell_delta(1, -2, payload)
	assert(store.get_touched_sector_count() == 1, "RegionStore touched count mismatch")
	assert(store.flush_all() == 1, "RegionStore flush_all failed")
	var store2 := AstraRegionStore.new()
	store2.open(tmp_dir)
	assert(store2.load_region(0, -1), "RegionStore load_region failed")
	assert(store2.get_cell_delta(1, -2) == payload, "RegionStore roundtrip payload mismatch")
	print("AstraRegionStore OK")

	# 6. AstraWorldServer streaming + ragdoll selection
	var stream_res := AstraWorldServer.compute_streaming_cells(Vector3(150, 0, 150), Vector3.ZERO, 128.0, 1, 2, 0.0, 96.0, PackedVector2Array())
	assert(stream_res["anchor_cell"] == Vector2i(1, 1), "Streaming anchor cell mismatch")
	assert(stream_res["to_load"].size() == 9, "Streaming 3x3 load grid mismatch")
	var evicted := AstraWorldServer.select_evicted_ragdolls(PackedInt32Array([0, 1, 2]), PackedFloat32Array([10.0, 50.0, 30.0]), 2)
	assert(evicted.size() == 1 and evicted[0] == 0, "Ragdoll eviction mismatch: " + str(evicted))
	print("AstraWorldServer OK")

	# 7. Node3D components instantiation
	var vfx := AstraVfxPool3D.new()
	var prewarmer := AstraShaderPrewarmer3D.new()
	var loco := AstraLocomotionSolver.new()
	assert(vfx != null and prewarmer != null and loco != null, "Component instantiation failed")
	vfx.free()
	prewarmer.free()

	# 8. AstraGravityServer (flat default, planet radial, ship box override)
	assert(AstraGravityServer.get_up(Vector3.ZERO).is_equal_approx(Vector3.UP), "Default up should be +Y")
	var planet := AstraGravityServer.register_planet(Vector3(0, -100, 0), 100.0, 9.81, 300.0, 0)
	var up_north := AstraGravityServer.get_up(Vector3(0, 0, 0))
	assert(up_north.is_equal_approx(Vector3(0, 1, 0)), "North pole up mismatch")
	var up_east := AstraGravityServer.get_up(Vector3(100, -100, 0))
	assert(up_east.is_equal_approx(Vector3(1, 0, 0)), "East equator up mismatch: " + str(up_east))
	var basis_east := AstraGravityServer.get_surface_basis(Vector3(100, -100, 0), Vector3(0, 0, -1))
	assert(basis_east.y.is_equal_approx(Vector3(1, 0, 0)), "Surface basis Y should match planet radial up")
	var ship_box := AstraGravityServer.register_gravity_box(Transform3D(Basis.IDENTITY, Vector3(100, -100, 0)), Vector3(10, 10, 10), Vector3(0, -9.81, 0), 10)
	assert(AstraGravityServer.get_up(Vector3(100, -100, 0)).is_equal_approx(Vector3(0, 1, 0)), "Ship gravity box should override planet radial gravity")
	AstraGravityServer.unregister_gravity_source(ship_box)
	AstraGravityServer.unregister_gravity_source(planet)
	print("AstraGravityServer OK")

	print("ALL ASTRA CORE & WORLD TESTS PASSED")
	quit(0)
