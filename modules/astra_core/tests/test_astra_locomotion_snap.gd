extends SceneTree

const TICK := 1.0 / 60.0
const MAX_SNAP_DRIFT := 0.002

func _initialize() -> void:
	_run.call_deferred()

func _run() -> void:
	var ramp := StaticBody3D.new()
	ramp.rotation.z = deg_to_rad(12.0)
	ramp.position = -ramp.basis.y * 0.5
	var box := BoxShape3D.new()
	box.size = Vector3(12.0, 1.0, 12.0)
	var collider := CollisionShape3D.new()
	collider.shape = box
	ramp.add_child(collider)
	root.add_child(ramp)
	await physics_frame
	await physics_frame

	var solver := AstraLocomotionSolver.new()
	if not solver.setup(root.world_3d.space, Vector3(0, 1.0, 0), 0.375, 1.8):
		push_error("Could not initialize the capsule solver.")
		quit(1)
		return
	solver.set_ground_snap_distance(0.5)
	for i in range(8):
		solver.move_and_slide(Vector3.DOWN * 3.0, TICK)
		if solver.is_grounded():
			break
	if not solver.is_grounded():
		push_error("Capsule did not land on the ramp.")
		quit(1)
		return

	var planted := solver.get_position()
	solver.teleport(planted + Vector3.UP * 0.12)
	solver.move_and_slide(Vector3.ZERO, TICK)
	var snapped := solver.get_position()
	var drift := Vector2(snapped.x - planted.x, snapped.z - planted.z).length()
	var ok := (solver.is_grounded() and drift < MAX_SNAP_DRIFT
		and absf(snapped.y - planted.y) < 0.01 and solver.get_velocity().length() < 0.005)
	if not ok:
		push_error("Ground snap moved sideways or reported velocity: drift=%s, velocity=%s" % [
			drift, solver.get_velocity()])
		quit(1)
		return

	solver.teleport(snapped + Vector3.DOWN * 0.02)
	solver.move_and_slide(Vector3.ZERO, TICK)
	if not solver.is_grounded() or solver.get_velocity().length() >= 0.005:
		push_error("Depenetration became movement velocity: " + str(solver.get_velocity()))
		quit(1)
		return

	print("Astra locomotion ramp snap and recovery OK")
	quit()
