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
