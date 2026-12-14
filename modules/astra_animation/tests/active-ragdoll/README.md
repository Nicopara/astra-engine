# Astra active ragdoll tests

Headless checks for the active ragdoll: the actuator and balance math against
fixed numbers, and a physics scene where a ragdoll has to stay on its feet.

## Run

Build the editor first, then, from the engine root:

```powershell
.\bin\godot.windows.editor.x86_64.mono.console.exe --headless --build-solutions --path modules\astra_animation\tests\active-ragdoll
.\bin\godot.windows.editor.x86_64.mono.console.exe --headless --max-fps 60 --path modules\astra_animation\tests\active-ragdoll
```

The run prints one `ASTRA_TEST` line per check and `ASTRA_TEST failures=N`. The
exit code is 0 when every check passes and 1 otherwise.

The test sets its own process priority to below normal, forces the mouse visible
and leaves the display headless, so the machine stays usable while it runs.
`--max-fps 60` paces it in real time instead of spinning as fast as it can; the
checks count physics ticks, so the result does not depend on the pace.

## Checks

| Check | What it proves |
| --- | --- |
| active ragdoll ABI is available | the engine exports the actuation pass |
| actuate drives a joint toward its command with scaled gains | a command becomes a drive with the target, the scaled gains and the torque limit |
| actuate brakes a joint that moves into its limit | a joint moving toward its limit gets a torque against that motion; moving away, it gets none |
| stabilize holds a low pelvis up and damps its drift | support rises with the sag, drift is resisted only while supported, and a body above its rest height gets nothing |
| stabilize turns a tilted torso upright | the torque rights a tipped torso, points the right way and damps a tumble |
| ragdoll joints follow their commands | in the physics scene, knees asked to bend by one radian bend by one radian |
| ragdoll stands for two seconds | the pelvis keeps its height and stays upright, with every joint within 0.05 radians of its command (this is what fails without the joint armature) |
| ragdoll recovers from a push | after a 90 newton second push to the chest it is upright and near its height again |
| ragdoll step stays within its cost budget | one ragdoll step costs less than 1 ms |

## The test ragdoll

A 14 link, 65 kg humanoid built from capsules, in a rest pose with straight legs
and hanging arms. The feet are capsules lying along the forward axis. A rounded
peg foot could not hold its ankle straight: the ankles ended half a radian from
their commands while every other joint stayed within 0.06 radians.

## Results on 10 December 2026

Editor built from the active ragdoll branch, headless, 60 Hz physics:

| Measurement | Value |
| --- | --- |
| Standing for two seconds | pelvis 0.979 m high, upright to 0.998 at its worst, joints within 0.19 rad of their commands |
| Push of 90 newton seconds to the chest | upright again (0.982), pelvis 0.961 m, moved 0.19 m back |
| Cost of one ragdoll step | 0.0082 ms over 60 ticks |

The standing and push rows were taken with an earlier check's ragdoll still in
the world. Since each check starts from an empty world (14 December 2026) the
standing error is 0.095 rad.

One step reads the links, runs the actuation and balance passes, and hands the
solver its drives. The drives reach the solver one physics tick after they are
computed.

## Not covered

- Balance comes from an upward support force under the pelvis (at most 500 N),
  a drift force while supported, and an upright torque on the torso. The ragdoll
  does not balance with its feet and does not step.
- The brake torque is checked in isolation only. No physics check isolates its
  effect on a moving joint.
- One ragdoll at a time, the test rig only, and no windowed run. GPU cost and
  the game character's skeleton have not been measured.
