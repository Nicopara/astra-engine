extends SceneTree

func _init():
	var ok := true

	# 1. Milky-Way-scale star systems (sector size = 1e12 m)
	AstraGalaxyServer.clear_all()
	AstraGalaxyServer.register_star_system(1, Vector3i(0, 0, 0), Vector3(0, 0, 0))
	AstraGalaxyServer.register_star_system(2, Vector3i(500000, 0, -300000), Vector3(12500.0, 0.0, -4200.0))
	assert(AstraGalaxyServer.get_system_count() == 2, "Expected 2 star systems")

	# 2. Planet + Moon Keplerian orbits
	# Planet 100: 150,000m semi-major axis, 1000s period, radius 2000m, SOI 6000m, g=9.81
	AstraGalaxyServer.register_celestial_body(100, 0, 1, 2000.0, 6000.0, 9.81, 150000.0, 0.1, 0.05, 1000.0, 0.0, 0.1, 0.02)
	# Moon 101 orbiting Planet 100: 4000m semi-major axis, 200s period, radius 400m, SOI 1200m, g=1.62
	AstraGalaxyServer.register_celestial_body(101, 100, 1, 400.0, 1200.0, 1.62, 4000.0, 0.0, 0.0, 200.0, 0.0, 0.0, 0.0)
	# Distant Star 200 in StarSystem 2 (hundreds of thousands of AU away)
	AstraGalaxyServer.register_celestial_body(200, 0, 2, 700000000.0, 1.0e11, 274.0, 0.0)
	assert(AstraGalaxyServer.get_body_count() == 3, "Expected 3 celestial bodies")

	var p_t0 := AstraGalaxyServer.get_body_state(100, 0.0)
	var p_t1 := AstraGalaxyServer.get_body_state(100, 1000.0)
	var delta_period: Vector3 = p_t1["local_offset"] - p_t0["local_offset"]
	assert(delta_period.length() < 1.0, "Keplerian orbit should return to start after 1 period")

	# 3. Live GravityServer tracking when active frame is System 1
	AstraGalaxyServer.set_active_frame(1)
	AstraGalaxyServer.step(250.0)
	var p_250 := AstraGalaxyServer.get_body_state(100, 250.0)
	var p_pos: Vector3 = p_250["local_offset"]
	var g_near := AstraGravityServer.get_gravity(p_pos + Vector3(0.0, 2500.0, 0.0))
	assert(g_near.y < -1.0, "GravityServer should track orbiting planet center")

	# 4. Seamless SOI handoff: StarSystem 1 -> Planet 100 -> StarSystem 1
	var enter_res := AstraGalaxyServer.evaluate_player_frame(1, p_pos + Vector3(0.0, 2100.0, 0.0), Vector3(0.0, -5.0, 0.0), 250.0)
	assert(enter_res["frame_id"] == 100, "Player inside planet SOI should switch to planet frame 100")
	assert(enter_res["switched"] == true, "switched should be true on SOI entry")

	var exit_res := AstraGalaxyServer.evaluate_player_frame(100, Vector3(0.0, 7000.0, 0.0), Vector3(0.0, 50.0, 0.0), 250.0)
	assert(exit_res["frame_id"] == 1, "Player outside planet SOI*1.05 should return to system frame 1")

	# 5. Light-year / AU sky-proxy projection
	var proxy := AstraGalaxyServer.get_render_proxy(200, 1, Vector3.ZERO, 250.0, 900000.0)
	assert(proxy["in_proxy_mode"] == true, "Distant star should use proxy projection")
	var proxy_pos: Vector3 = proxy["position"]
	assert(abs(proxy_pos.length() - 900000.0) < 50.0, "Proxy position should clamp onto 900,000m sphere")
	assert(proxy["distance_meters"] > 1.0e17, "Distance should preserve true galactic scale")

	AstraGalaxyServer.clear_all()
	if ok:
		print("ALL GALAXY SIMULATION TESTS PASSED")
	quit(0)
