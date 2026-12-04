import os
from SCons.Script import ARGUMENTS


def can_build(env, platform):
    if env["disable_physics_3d"]:
        return False
    sdk = env.get("physx_sdk") or ARGUMENTS.get("physx_sdk", os.environ.get("PHYSX_SDK", ""))
    return bool(sdk)


def configure(env):
    pass
