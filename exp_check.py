
import ctypes, sys
dll = r"E:\godot-dev\astra-engine\bin\godot.windows.editor.x86_64.mono.console.exe"
lib = ctypes.WinDLL(dll)
names = [
 "astra_horde_abi_version","astra_horde_flow_create","astra_horde_flow_cost_ptr","astra_horde_eval_agents_batch",
 "astra_particles_abi_version","astra_particles_create_emitter",
 "astra_fire_abi_version",
 "astra_physx_raycast_batch",
 "astra_ballistics_step_with_raycasts",
]
missing=[]
for n in names:
    try:
        getattr(lib, n)
    except Exception as e:
        missing.append(n)
print("missing:", missing if missing else "none")
try:
    f = ctypes.CFUNCTYPE(ctypes.c_uint32)(getattr(lib, "astra_horde_abi_version"))
    print("horde abi version:", f())
except Exception as e:
    print("horde version call failed:", e)
try:
    f = ctypes.CFUNCTYPE(ctypes.c_uint32)(getattr(lib, "astra_particles_abi_version"))
    print("particles abi version:", f())
except Exception as e:
    print("particles version call failed:", e)
try:
    f = ctypes.CFUNCTYPE(ctypes.c_uint32)(getattr(lib, "astra_fire_abi_version"))
    print("fire abi version:", f())
except Exception as e:
    print("fire version call failed:", e)
