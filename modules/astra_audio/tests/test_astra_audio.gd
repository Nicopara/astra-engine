extends SceneTree

func _init() -> void:
	var ok := AstraAudioServer.initialize(Vector3(64, 32, 64), Vector3.ZERO, true, true, 1.0, "NativeTest")
	assert(ok, "AstraAudioServer.initialize failed")
	assert(AstraAudioServer.is_initialized(), "AstraAudioServer.is_initialized() should be true")

	AstraAudioServer.update_listener(Vector3(0, 1.6, 0), Vector3(0, 0, -1), Vector3(0, 1, 0))
	AstraAudioServer.step()
	AstraAudioServer.wait_for_raytracing()

	var open_muf := AstraAudioServer.query_muffling(Vector3(0, 1.6, -6), true)
	print("Open room muffling: ", open_muf)
	assert(open_muf["raytraced"] == true, "Open probe should be raytraced")
	assert(open_muf["gain_hf"] > 0.9, "Open room should be unmuffled")

	# Build enclosed stone room around listener (0, 1.6, 0)
	var wall1 := AstraAudioServer.add_box(Vector3(0, 1.6, -3), Vector3(8, 4, 0.5), Basis.IDENTITY, AstraAudioServer.MATERIAL_STONE)
	var wall2 := AstraAudioServer.add_box(Vector3(0, 1.6, 3), Vector3(8, 4, 0.5), Basis.IDENTITY, AstraAudioServer.MATERIAL_STONE)
	var wall3 := AstraAudioServer.add_box(Vector3(-4, 1.6, 0), Vector3(0.5, 4, 6), Basis.IDENTITY, AstraAudioServer.MATERIAL_STONE)
	var wall4 := AstraAudioServer.add_box(Vector3(4, 1.6, 0), Vector3(0.5, 4, 6), Basis.IDENTITY, AstraAudioServer.MATERIAL_STONE)
	var floor_b := AstraAudioServer.add_box(Vector3(0, -0.5, 0), Vector3(8, 0.5, 6), Basis.IDENTITY, AstraAudioServer.MATERIAL_STONE)
	var ceil_b := AstraAudioServer.add_box(Vector3(0, 3.8, 0), Vector3(8, 0.5, 6), Basis.IDENTITY, AstraAudioServer.MATERIAL_STONE)

	var room_muf := AstraAudioServer.query_muffling(Vector3(0, 1.6, -6), true)
	print("Enclosed room muffling: ", room_muf)
	assert(room_muf["gain_hf"] < 0.25, "Enclosed room should heavily muffle source outside")

	AstraAudioServer.remove_geometry(wall1)
	var broken_muf := AstraAudioServer.query_muffling(Vector3(0, 1.6, -6), true)
	print("Broken front wall muffling: ", broken_muf)
	assert(broken_muf["gain_hf"] > 0.9, "Removing front wall should restore clear line of sight")

	AstraAudioServer.remove_geometry(wall2)
	AstraAudioServer.remove_geometry(wall3)
	AstraAudioServer.remove_geometry(wall4)
	AstraAudioServer.remove_geometry(floor_b)
	AstraAudioServer.remove_geometry(ceil_b)

	# Voxel grid test (4x3x4, corner-origin at (-2, 0, -4))
	var vox := AstraAudioServer.add_voxel_grid(4, 3, 4, 1.0, Transform3D(Basis.IDENTITY, Vector3(-2, 0, -4)))
	assert(vox != 0, "add_voxel_grid failed")
	for x in 4:
		for y in 3:
			for z in 4:
				if x == 0 or x == 3 or y == 0 or y == 2 or z == 0 or z == 3:
					AstraAudioServer.set_voxel(vox, x, y, z, AstraAudioServer.MATERIAL_CONCRETE, false)
	AstraAudioServer.set_voxel(vox, 0, 0, 0, AstraAudioServer.MATERIAL_CONCRETE, true)

	AstraAudioServer.update_listener(Vector3(0, 1.5, -2), Vector3(0, 0, -1), Vector3(0, 1, 0))
	var vox_walled := AstraAudioServer.query_muffling(Vector3(0, 1.5, -6), true)
	print("Voxel walled muffling: ", vox_walled)
	assert(vox_walled["gain_hf"] < 0.6, "Voxel shell should muffle outside source")

	# Carve doorway at (1, 1, 0) & (2, 1, 0)
	AstraAudioServer.set_voxel(vox, 1, 1, 0, AstraAudioServer.MATERIAL_AIR, false)
	AstraAudioServer.set_voxel(vox, 2, 1, 0, AstraAudioServer.MATERIAL_AIR, true)
	var vox_carved := AstraAudioServer.query_muffling(Vector3(0, 1.5, -6), true)
	print("Voxel carved muffling: ", vox_carved)
	assert(vox_carved["gain_hf"] > 0.9, "Carving voxel doorway should restore clarity")
	AstraAudioServer.remove_geometry(vox)

	# Unity-like Node3D components instantiation test
	var listener_node := AstraAudioListener3D.new()
	var source_node := AstraAudioSource3D.new()
	var geom_node := AstraAudioGeometry3D.new()
	assert(listener_node != null and source_node != null and geom_node != null, "Unity-like Node3D components should instantiate")
	listener_node.free()
	source_node.free()
	geom_node.free()

	# Synthesized PCM one-shot playback test if audio hardware is available
	if AstraAudioServer.is_playback_active():
		var pcm := PackedByteArray()
		pcm.resize(4800 * 2)
		for i in 4800:
			var s := int(sin(float(i) * 2.0 * PI * 440.0 / 48000.0) * 6000.0)
			pcm.encode_s16(i * 2, s)
		var played := AstraAudioServer.play_one_shot_pcm(pcm, 1, 48000, Vector3(0, 1.5, -4), -14.0, 1.0, 1.0, 30.0)
		assert(played, "play_one_shot_pcm failed")

	print("Stats: ", AstraAudioServer.get_stats())
	AstraAudioServer.shutdown()
	print("ALL NATIVE ASTRA AUDIO TESTS PASSED")
	quit(0)
