# Audit probe for docs/animation_system_audit.md (probes B1-B4).
# Headless, from any project directory:
#   <editor.exe> --headless --path <dir with this file and a project.godot> --script res://audit_probe_pose_warping.gd --quit-after 900
# Prints measurements only; it has no pass/fail exit code. Keep test_pose_warping.gd as the regression test.

extends SceneTree

# Audit probe for AstraPoseWarping3D + Skeleton3D modifier pipeline.
# Mirrors the structure of modules/astra_animation/tests/test_pose_warping.gd.
# Bone-pose writes are applied inside evaluate() after `await process_frame`,
# i.e. outside a running NOTIFICATION_UPDATE_SKELETON (see PROBE_D why).

const STEP := 1.0 / 60.0
const FORWARD := Vector3.FORWARD

var skeleton := Skeleton3D.new()
var modifier := AstraPoseWarping3D.new()
var observer := SkeletonModifier3D.new()
var seen := {}


func _initialize() -> void:
	run.call_deferred()


func add_bone(bone_name: String, parent: int, offset: Vector3) -> void:
	var index := skeleton.add_bone(bone_name)
	skeleton.set_bone_parent(index, parent)
	skeleton.set_bone_rest(index, Transform3D(Basis.IDENTITY, offset))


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


func evaluate(velocity: Vector3, clip_speed: float, grounded := true, thigh_pitch := 0.0) -> void:
	await process_frame
	skeleton.set_bone_pose_rotation(2, Quaternion(Vector3.RIGHT, thigh_pitch))
	seen.clear()
	modifier.set_motion(velocity, FORWARD, clip_speed, grounded)
	skeleton.advance(STEP)
	await observer.modification_processed


func pelvis_yaw(p: Transform3D) -> float:
	return p.basis.get_euler().y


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
	observer.modification_processed.connect(func() -> void:
		seen["pelvis"] = skeleton.get_bone_global_pose(0)
		seen["foot"] = skeleton.get_bone_global_pose(4)
		seen["thigh_rot"] = skeleton.get_bone_pose_rotation(2))
	add_floor(Vector3(0, 0.05, 0), Vector3(3, 0.1, 3))
	await physics_frame
	await physics_frame

	# ---- Probe B: stored pose after the update vs pose seen during the update ----
	await evaluate(Vector3.ZERO, 2.0)
	await evaluate(Vector3.RIGHT * 2.0, 2.0)
	var live_yaw: float = pelvis_yaw(seen["pelvis"])
	await process_frame
	var stored_yaw: float = skeleton.get_bone_global_pose(0).basis.get_euler().y
	print("PROBE_B live pelvis yaw during update = %.4f rad ; stored get_bone_global_pose yaw after update = %.4f rad" % [live_yaw, stored_yaw])

	# ---- Probe C: yaw when motion stops (turn_speed 3 rad/s) ----
	modifier.turn_speed = 3.0
	for i in range(30):
		await evaluate(Vector3.RIGHT * 2.0, 2.0)
	var yaw_turning: float = pelvis_yaw(seen["pelvis"])
	await evaluate(Vector3.ZERO, 0.0)
	var yaw_stopped: float = pelvis_yaw(seen["pelvis"])
	print("PROBE_C pelvis yaw while turning = %.4f rad ; yaw one frame after stopping = %.4f rad" % [yaw_turning, yaw_stopped])
	modifier.turn_speed = 0.0
	await evaluate(Vector3.ZERO, 0.0)

	# ---- Probe A: swing foot height vs authored height near the floor ----
	# Floor top is y = 0.1. foot_height = 0.1 -> ground target plane y = 0.2.
	# Rest foot origin is (0.1, 0.2, 0.16), exactly on the target plane.
	modifier.foot_height = 0.1
	modifier.foot_locking = false
	for contact in [0.0, -1.0]:
		modifier.set_foot_contact(0, contact)
		for a in [-0.05, -0.1, -0.15, -0.2, -0.3, -0.5]:
			modifier.ground_adaptation = false
			await evaluate(Vector3.ZERO, 0.0, true, a)
			var authored: float = (seen["foot"] as Transform3D).origin.y
			modifier.ground_adaptation = true
			modifier.clear_foot_locks()
			await evaluate(Vector3.ZERO, 0.0, true, a)
			var live: float = (seen["foot"] as Transform3D).origin.y
			print("PROBE_A contact_curve=%.1f thigh_pitch=%.2f -> authored foot y=%.4f (lift %.1f cm), foot y with ground stage=%.4f (moved %.1f cm toward floor), locked=%s" % [contact, a, authored, (authored - 0.2) * 100.0, live, (authored - live) * 100.0, str(modifier.is_foot_locked(0))])
		modifier.set_foot_contact(0, -1.0)
	modifier.ground_adaptation = false

	# ---- Probe D: bone write made from inside a skeleton_updated handler ----
	await evaluate(Vector3.ZERO, 0.0)
	var handler := func() -> void:
		skeleton.set_bone_pose_rotation(2, Quaternion(Vector3.RIGHT, -0.5))
	skeleton.skeleton_updated.connect(handler)
	await evaluate(Vector3.ZERO, 0.0)
	skeleton.skeleton_updated.disconnect(handler)
	var seen_in_handler: Quaternion = seen["thigh_rot"]
	await process_frame
	var stored_after: Quaternion = skeleton.get_bone_pose_rotation(2)
	print("PROBE_D thigh rot written in skeleton_updated handler = %s ; thigh rot seen later in the same update = %s ; stored thigh rot next frame = %s" % [str(Quaternion(Vector3.RIGHT, -0.5)), str(seen_in_handler), str(stored_after)])
	quit(0)
