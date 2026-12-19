extends SceneTree

const STEP := 1.0 / 60.0
const FORWARD := Vector3.FORWARD

var skeleton := Skeleton3D.new()
var modifier := AstraPoseWarping3D.new()
var observer := SkeletonModifier3D.new()
var failures := 0


func _initialize() -> void:
	run.call_deferred()


func run() -> void:
	skeleton.modifier_callback_mode_process = Skeleton3D.MODIFIER_CALLBACK_MODE_PROCESS_MANUAL
	add_bone("pelvis", -1, Vector3(0, 1, 0))
	add_bone("spine", 0, Vector3(0, 0.3, 0))
	add_bone("thigh", 0, Vector3(0.1, 0, 0))
	add_bone("knee", 2, Vector3(0, -0.4, -0.18))
	add_bone("foot", 3, Vector3(0, -0.4, 0.34))
	skeleton.reset_bone_poses()
	root.add_child(skeleton)
	skeleton.add_child(modifier)
	skeleton.add_child(observer)
	modifier.pelvis_bone = &"pelvis"
	modifier.spine_bones = PackedStringArray(["spine"])
	modifier.setting_count = 1
	modifier.set_root_bone_name(0, "thigh")
	modifier.set_middle_bone_name(0, "knee")
	modifier.set_end_bone_name(0, "foot")
	modifier.turn_speed = 0.0

	var baseline := await evaluate(Vector3.ZERO, 2.0)
	var forward := await evaluate(FORWARD * 2.0, 2.0)
	check(forward[0].is_equal_approx(baseline[0]) and forward[2].is_equal_approx(baseline[2]), "Matched speed preserves the pose")
	var slow := await evaluate(FORWARD * 1.6, 2.0)
	var fast := await evaluate(FORWARD * 2.4, 2.0)
	check(slow[2].origin.z < baseline[2].origin.z and fast[2].origin.z > baseline[2].origin.z, "Stride shrinks and grows along the clip direction")
	check(absf(fast[2].origin.y - baseline[2].origin.y) < 0.001, "Reachable stride preserves foot height")
	check(fast[2].basis.is_equal_approx(baseline[2].basis), "Stride preserves animated foot rotation")

	var right := await evaluate(Vector3.RIGHT * 2.0, 2.0)
	var left := await evaluate(Vector3.LEFT * 2.0, 2.0)
	check(is_equal_approx(absf(right[0].basis.get_euler().y), modifier.max_yaw), "Right turn is clamped")
	check(is_equal_approx(right[0].basis.get_euler().y, -left[0].basis.get_euler().y), "Opposite turns use opposite yaw")
	check(right[0].origin.is_equal_approx(baseline[0].origin) and right[1].basis.is_equal_approx(baseline[1].basis), "Pelvis position and chest facing are preserved")

	modifier.turn_speed = 3.0
	var airborne := await evaluate(Vector3.RIGHT * 2.0, 2.0, false)
	var turning := await evaluate(Vector3.RIGHT * 2.0, 2.0)
	check(airborne[0].is_equal_approx(baseline[0]) and airborne[2].is_equal_approx(baseline[2]), "Airborne pose is unchanged")
	check(is_equal_approx(absf(turning[0].basis.get_euler().y), 3.0 * STEP), "Turn rate uses the modifier time step")
	var stopped := await evaluate(Vector3.UP * 4.0, 2.0)
	check(stopped[0].is_equal_approx(baseline[0]) and stopped[2].is_equal_approx(baseline[2]), "Vertical-only motion resets warping")

	modifier.influence = 0.0
	var no_influence := await evaluate(Vector3.RIGHT * 2.4, 2.0)
	check(no_influence[0].is_equal_approx(baseline[0]) and no_influence[2].is_equal_approx(baseline[2]), "Zero influence preserves the base pose")
	await test_ground()
	if failures == 0:
		print("AstraPoseWarping3D tests passed")
	quit(0 if failures == 0 else 1)


func test_ground() -> void:
	add_floor(Vector3(0, 0.05, 0), Vector3(3, 0.1, 3))
	add_floor(Vector3(4, 0.03, 0), Vector3(2, 0.1, 2), 0.22)
	add_floor(Vector3(8, 0.1, -0.5), Vector3(2, 0.2, 1))
	add_floor(Vector3(8, 0.15, 0.5), Vector3(2, 0.3, 1))
	await physics_frame
	await physics_frame
	modifier.influence = 1.0
	modifier.ground_adaptation = true
	modifier.foot_height = 0.1
	modifier.set_foot_contact(0, 1.0)

	var flat := await evaluate(Vector3.ZERO, 0.0)
	var planted := skeleton.to_global(flat[2].origin)
	check(modifier.is_foot_locked(0) and absf(planted.y - 0.2) < 0.005, "Flat floor acquires an ankle anchor")
	skeleton.position.x = 0.12
	var moved := await evaluate(Vector3.ZERO, 0.0)
	check(modifier.is_foot_locked(0) and skeleton.to_global(moved[2].origin).distance_to(planted) < 0.005, "Planted foot holds its world position while the rig moves")
	modifier.set_foot_contact(0, 0.0)
	moved = await evaluate(Vector3.ZERO, 0.0)
	check(not modifier.is_foot_locked(0) and skeleton.to_global(moved[2].origin).x < planted.x + 0.06, "Swing releases with a horizontal blend")
	for i in range(5):
		moved = await evaluate(Vector3.ZERO, 0.0)
	check(skeleton.to_global(moved[2].origin).x > planted.x + 0.1, "Swing returns to the authored pose")

	modifier.set_foot_contact(0, 1.0)
	await evaluate(Vector3.ZERO, 0.0)
	check(modifier.is_foot_locked(0), "New stance reacquires an anchor")
	await evaluate(Vector3.UP, 0.0, false)
	check(not modifier.is_foot_locked(0), "Takeoff clears the anchor")
	await evaluate(Vector3.ZERO, 0.0)
	check(modifier.is_foot_locked(0), "Landing reacquires only after grounding")
	skeleton.position.x = 4.0
	await evaluate(Vector3.ZERO, 0.0)
	check(not modifier.is_foot_locked(0), "Teleport clears the old anchor")
	var ramp := await evaluate(Vector3.ZERO, 0.0)
	var ramp_normal := Vector3.UP.rotated(Vector3.RIGHT, 0.22)
	check(modifier.is_foot_locked(0) and ramp[2].basis.y.dot(ramp_normal) > 0.999, "Ramp tilts the foot to the contact normal")

	modifier.active = false
	check(not modifier.is_foot_locked(0), "Disabling for ragdoll clears the anchor")
	modifier.active = true
	skeleton.position = Vector3(8, 0, -0.4)
	var low_step := await evaluate(Vector3.ZERO, 0.0)
	modifier.clear_foot_locks()
	skeleton.position.z = 0.25
	var step := await evaluate(Vector3.ZERO, 0.0)
	check(absf(low_step[2].origin.y - 0.3) < 0.005 and absf(step[2].origin.y - 0.4) < 0.005, "Feet reach the lower and upper stair treads")
	modifier.set_foot_contact(0, -1.0)
	modifier.clear_foot_locks()
	skeleton.position = Vector3.ZERO
	await evaluate(Vector3.ZERO, 0.0)
	await evaluate(Vector3.ZERO, 0.0)
	check(modifier.is_foot_locked(0), "Geometric contact handles clips without a plant curve")

	await test_stop_releases_moving_lock()
	await test_pole_preservation()


func test_stop_releases_moving_lock() -> void:
	skeleton.position = Vector3.ZERO
	skeleton.reset_bone_poses()
	modifier.set_foot_contact(0, 1.0)
	modifier.clear_foot_locks()
	var moving_pose := await evaluate(FORWARD * 2.0, 2.0)
	var old_anchor := skeleton.to_global(moving_pose[2].origin)
	check(modifier.is_foot_locked(0), "Moving rig acquires a locomotion foot lock")

	skeleton.position.z = -0.20
	await evaluate(Vector3.ZERO, 0.0)
	check(not modifier.is_foot_locked(0), "Moving-to-stopped transition releases the stale locomotion lock")

	var settled: Array[Transform3D]
	for i in range(6):
		settled = await evaluate(Vector3.ZERO, 0.0)
	var settled_world := skeleton.to_global(settled[2].origin)
	var idle_world := skeleton.to_global(skeleton.get_bone_global_rest(4).origin)
	check(settled_world.distance_to(idle_world) < 0.005, "Foot settles back to idle stance after stopping")
	check(settled_world.distance_to(old_anchor) > 0.15, "Foot does not remain frozen at the old locomotion anchor")


func test_pole_preservation() -> void:
	await check_rig_pole(Vector3.FORWARD, "-Z rig")
	await check_rig_pole(Vector3.BACK, "+Z rig")


func check_rig_pole(forward_dir: Vector3, label: String) -> void:
	var rig_skel := Skeleton3D.new()
	var rig_mod := AstraPoseWarping3D.new()
	var rig_obs := SkeletonModifier3D.new()
	rig_skel.modifier_callback_mode_process = Skeleton3D.MODIFIER_CALLBACK_MODE_PROCESS_MANUAL
	add_bone_to(rig_skel, "pelvis", -1, Vector3(0, 1.0, 0))
	add_bone_to(rig_skel, "spine", 0, Vector3(0, 0.3, 0))
	add_bone_to(rig_skel, "thigh", 0, Vector3(0.1, 0, 0))
	add_bone_to(rig_skel, "knee", 2, Vector3(0, -0.4, 0.0) + forward_dir * 0.06)
	add_bone_to(rig_skel, "foot", 3, Vector3(0, -0.4, 0.0) - forward_dir * 0.06)
	rig_skel.reset_bone_poses()
	root.add_child(rig_skel)
	rig_skel.add_child(rig_mod)
	rig_skel.add_child(rig_obs)
	rig_mod.pelvis_bone = &"pelvis"
	rig_mod.spine_bones = PackedStringArray(["spine"])
	rig_mod.setting_count = 1
	rig_mod.set_root_bone_name(0, "thigh")
	rig_mod.set_middle_bone_name(0, "knee")
	rig_mod.set_end_bone_name(0, "foot")
	rig_mod.turn_speed = 0.0
	rig_mod.ground_adaptation = true
	rig_mod.foot_height = 0.1
	rig_mod.set_foot_contact(0, 1.0)

	await evaluate_rig(rig_skel, rig_mod, rig_obs, Vector3.ZERO, forward_dir, 0.0)
	check(rig_mod.is_foot_locked(0), label + " acquires lock for pole test")

	# Sweep target along forward_dir well past raw knee (0.06) while keeping target reachable.
	rig_skel.position = Vector3(0.0, -0.10, 0.0) - forward_dir * 0.22
	await evaluate_rig(rig_skel, rig_mod, rig_obs, Vector3.ZERO, forward_dir, 0.0)
	var swept_bend := knee_bend_dir(rig_skel, 2, 3, 4)
	check(swept_bend.dot(forward_dir) > 0.5, label + " knee stays forward when target sweeps past knee")

	# Sideways shift so raw knee would twist laterally off the thigh->target line.
	rig_skel.position = Vector3(-0.20, -0.10, 0.0)
	await evaluate_rig(rig_skel, rig_mod, rig_obs, Vector3.ZERO, forward_dir, 0.0)
	var side_bend := knee_bend_dir(rig_skel, 2, 3, 4)
	check(side_bend.dot(forward_dir) > 0.5, label + " knee stays forward under sideways target shift")

	rig_skel.queue_free()

	# Nearly-straight animated leg with tiny noisy backward offset falls back to rest-pose bend plane.
	var s_skel := Skeleton3D.new()
	var s_mod := AstraPoseWarping3D.new()
	var s_obs := SkeletonModifier3D.new()
	s_skel.modifier_callback_mode_process = Skeleton3D.MODIFIER_CALLBACK_MODE_PROCESS_MANUAL
	add_bone_to(s_skel, "pelvis", -1, Vector3(0, 1.0, 0))
	add_bone_to(s_skel, "spine", 0, Vector3(0, 0.3, 0))
	add_bone_to(s_skel, "thigh", 0, Vector3(0.1, 0, 0))
	add_bone_to(s_skel, "knee", 2, Vector3(0, -0.4, 0.0) + forward_dir * 0.06)
	add_bone_to(s_skel, "foot", 3, Vector3(0, -0.4, 0.0) - forward_dir * 0.06)
	s_skel.reset_bone_poses()
	root.add_child(s_skel)
	s_skel.add_child(s_mod)
	s_skel.add_child(s_obs)
	s_mod.pelvis_bone = &"pelvis"
	s_mod.spine_bones = PackedStringArray(["spine"])
	s_mod.setting_count = 1
	s_mod.set_root_bone_name(0, "thigh")
	s_mod.set_middle_bone_name(0, "knee")
	s_mod.set_end_bone_name(0, "foot")
	s_mod.turn_speed = 0.0
	s_mod.ground_adaptation = true
	s_mod.foot_height = 0.1
	s_mod.set_foot_contact(0, 1.0)
	s_skel.position = Vector3(0.0, -0.05, 0.0)
	var sign := 1.0 if forward_dir.z > 0.0 else -1.0
	var alpha := atan2(0.06, 0.4) * sign
	s_skel.set_bone_pose_rotation(2, Quaternion(Vector3.RIGHT, alpha + 0.002 * sign))
	s_skel.set_bone_pose_rotation(3, Quaternion(Vector3.RIGHT, -2.0 * alpha - 0.004 * sign))
	await evaluate_rig(s_skel, s_mod, s_obs, Vector3.ZERO, forward_dir, 0.0)
	var straight_bend := knee_bend_dir(s_skel, 2, 3, 4)
	check(straight_bend.dot(forward_dir) > 0.5, label + " nearly-straight leg falls back to rest-pose bend plane")
	s_skel.queue_free()


func knee_bend_dir(skel: Skeleton3D, thigh: int, knee: int, foot: int) -> Vector3:
	var t := skel.get_bone_global_pose(thigh).origin
	var k := skel.get_bone_global_pose(knee).origin
	var f := skel.get_bone_global_pose(foot).origin
	var leg_dir := (f - t).normalized()
	var k_off := k - t
	return (k_off - leg_dir * k_off.dot(leg_dir)).normalized()


func add_bone_to(skel: Skeleton3D, bone_name: String, parent: int, offset: Vector3) -> void:
	var index := skel.add_bone(bone_name)
	skel.set_bone_parent(index, parent)
	skel.set_bone_rest(index, Transform3D(Basis.IDENTITY, offset))


func evaluate_rig(skel: Skeleton3D, mod: AstraPoseWarping3D, obs: SkeletonModifier3D, velocity: Vector3, anim_dir: Vector3, clip_speed: float, grounded := true) -> Array[Transform3D]:
	await process_frame
	mod.set_motion(velocity, anim_dir, clip_speed, grounded)
	skel.advance(STEP)
	await obs.modification_processed
	return [skel.get_bone_global_pose(0), skel.get_bone_global_pose(1), skel.get_bone_global_pose(4)]


func add_floor(center: Vector3, size: Vector3, angle := 0.0) -> void:
	var body := StaticBody3D.new()
	var collider := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = size
	collider.shape = box
	body.add_child(collider)
	body.position = center
	body.rotation.x = angle
	root.add_child(body)


func add_bone(bone_name: String, parent: int, offset: Vector3) -> void:
	var index := skeleton.add_bone(bone_name)
	skeleton.set_bone_parent(index, parent)
	skeleton.set_bone_rest(index, Transform3D(Basis.IDENTITY, offset))


func evaluate(velocity: Vector3, clip_speed: float, grounded := true) -> Array[Transform3D]:
	await process_frame
	modifier.set_motion(velocity, FORWARD, clip_speed, grounded)
	skeleton.advance(STEP)
	await observer.modification_processed
	return [skeleton.get_bone_global_pose(0), skeleton.get_bone_global_pose(1), skeleton.get_bone_global_pose(4)]


func check(success: bool, message: String) -> void:
	if not success:
		failures += 1
		push_error(message)
