extends SceneTree

func _init() -> void:
	# 1. 3D chunk streaming & hysteresis
	var res := AstraWorldServer.compute_streaming_chunks_3d(42, Vector3(40, 40, 40), Vector3.ZERO, 32.0, 1, 2, 0.0, 96.0, [])
	assert(res["planet_id"] == 42, "Planet ID mismatch")
	assert(res["anchor_chunk"] == Vector3i(1, 1, 1), "Anchor chunk mismatch: " + str(res["anchor_chunk"]))
	assert(res["to_load"].size() == 27, "3x3x3 load cube should have 27 chunks")

	var loaded := [Vector3i(1, 1, 1), Vector3i(10, 1, 1)]
	var res2 := AstraWorldServer.compute_streaming_chunks_3d(42, Vector3(40, 40, 40), Vector3.ZERO, 32.0, 1, 2, 0.0, 96.0, loaded)
	assert(res2["to_unload"].size() == 1 and res2["to_unload"][0] == Vector3i(10, 1, 1), "Unload hysteresis failed")
	print("3D Chunk Streaming OK")

	# 2. 3D Chunk timestamp persistence in AstraRegionStore
	var store := AstraRegionStore.new()
	var tmp_dir := OS.get_cache_dir().path_join("astra_planet_chunks_test")
	store.open(tmp_dir)
	var data := PackedByteArray([10, 20, 30, 40])
	store.set_chunk_delta_3d(42, Vector3i(1, 2, -3), data, 1000.0)
	assert(store.save_planet_chunks(42), "save_planet_chunks failed")

	var store2 := AstraRegionStore.new()
	store2.open(tmp_dir)
	assert(store2.load_planet_chunks(42), "load_planet_chunks failed")
	var loaded_rec := store2.get_chunk_delta_3d(42, Vector3i(1, 2, -3))
	assert(loaded_rec["found"] == true and loaded_rec["payload"] == data and is_equal_approx(loaded_rec["last_sim_time"], 1000.0), "3D chunk roundtrip failed")
	print("3D Chunk Persistence OK")

	# 3. Layer 1: O(1) Crop & Furnace catch-up after 1 hour (3600s) away on another planet
	var elapsed := 4600.0 - store2.get_chunk_timestamp_3d(42, Vector3i(1, 2, -3))
	assert(is_equal_approx(elapsed, 3600.0), "Elapsed should be 3600s")
	var crop := AstraVirtualSimServer.evaluate_crop_catchup(0, 4, 0.0, 600.0, elapsed, 1000.0, 0.1)
	assert(crop["stage"] == 4, "Crop should be fully grown after 3600s")
	assert(is_equal_approx(crop["water_remaining"], 640.0), "Water consumed mismatch: " + str(crop["water_remaining"]))

	var furnace := AstraVirtualSimServer.evaluate_processor_catchup(50, 0, 64, 300.0, 10.0, elapsed)
	assert(furnace["crafted"] == 30 and furnace["input_count"] == 20 and is_equal_approx(furnace["fuel_sec"], 0.0), "Furnace catchup mismatch: " + str(furnace))
	print("O(1) Catch-Up OK")

	# 4. Layer 2: Headless Virtual Miner -> Battery ticking at 5 Hz while on another planet
	AstraVirtualSimServer.clear_all()
	var miner := AstraVirtualSimServer.register_virtual_node(42, Vector3i(1, 2, -3), AstraVirtualSimServer.KIND_PRODUCER, 2.0, 50.0, 0.0)
	var battery := AstraVirtualSimServer.register_virtual_node(42, Vector3i(1, 2, -3), AstraVirtualSimServer.KIND_STORAGE, 0.0, 100.0, 0.0)
	assert(AstraVirtualSimServer.link_virtual_nodes(miner, battery, 5.0), "Link failed")
	for i in 25: # 5 seconds at 5 Hz (0.2s per tick)
		AstraVirtualSimServer.step_virtual(0.2)
	var bat_state := AstraVirtualSimServer.get_virtual_node_state(battery)
	assert(bat_state["found"] == true and bat_state["amount"] > 8.0, "Battery should have charged while unloaded: " + str(bat_state))

	# 5. Chunk Anchor cap
	var a1 := AstraVirtualSimServer.register_chunk_anchor(42, Vector3i(0, 0, 0), 1, 777, 1)
	var a2 := AstraVirtualSimServer.register_chunk_anchor(42, Vector3i(5, 0, 0), 1, 777, 1)
	assert(a1 != 0 and a2 == 0, "Anchor per-owner cap should block second anchor")
	assert(AstraVirtualSimServer.get_anchored_chunks(42).size() == 27, "3x3x3 anchor radius should return 27 chunks")
	AstraVirtualSimServer.clear_all()

	print("ALL OFFLINE FARM & VIRTUAL SIM TESTS PASSED")
	quit(0)
