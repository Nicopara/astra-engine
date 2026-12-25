extends SceneTree

func _init() -> void:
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

	# 3. AstraBallisticsServer
	AstraBallisticsServer.configure(128, 128.0)
	var p_idx := AstraBallisticsServer.add_projectile(Vector3i.ZERO, Vector3(0, 10, 0), Vector3(0, 0, -100))
	assert(p_idx == 0 and AstraBallisticsServer.get_alive_count() == 1, "Ballistics add failed")
	var impacts := AstraBallisticsServer.step_with_raycasts(RID(), 0.016, Vector3i.ZERO)
	assert(impacts.is_empty() and AstraBallisticsServer.get_alive_count() == 1, "Ballistics step failed")
	AstraBallisticsServer.clear()
	print("AstraBallisticsServer OK")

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

	# 9. AstraGravityServer falloff modes (0=InverseSquare, 1=ConstantInsideSoi, 2=Linear)
	var p_const := AstraGravityServer.register_planet(Vector3.ZERO, 15.0, 10.0, 50.0, 0, AstraGravityServer.FALLOFF_CONSTANT_INSIDE_SOI)
	assert(AstraGravityServer.get_planet_falloff_mode(p_const) == AstraGravityServer.FALLOFF_CONSTANT_INSIDE_SOI, "Falloff mode getter mismatch")
	var g_mid := AstraGravityServer.get_gravity(Vector3(0, 30, 0)).length() # inside 80% SOI (<= 40m)
	assert(absf(g_mid - 10.0) < 0.01, "ConstantInsideSoi should keep full surface gravity inside 80% SOI, got " + str(g_mid))
	var g_fade := AstraGravityServer.get_gravity(Vector3(0, 45, 0)).length() # outer 20% SOI (40..50m)
	assert(g_fade > 0.0 and g_fade < 10.0, "ConstantInsideSoi should smoothly fade in outer 20% SOI, got " + str(g_fade))
	AstraGravityServer.set_planet_falloff_mode(p_const, AstraGravityServer.FALLOFF_LINEAR)
	var g_lin := AstraGravityServer.get_gravity(Vector3(0, 32.5, 0)).length() # halfway between 15m and 50m -> 5.0
	assert(absf(g_lin - 5.0) < 0.01, "Linear falloff halfway should be 5.0, got " + str(g_lin))
	AstraGravityServer.unregister_gravity_source(p_const)
	print("AstraGravityServer OK")

	print("ALL ASTRA CORE & WORLD TESTS PASSED")
	quit(0)
