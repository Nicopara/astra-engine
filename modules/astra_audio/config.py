def can_build(env, platform):
    return not env["disable_3d"]


def get_opts(platform):
    from SCons.Variables import BoolVariable, PathVariable

    return [
        BoolVariable(
            "vercidium_audio",
            "Build the optional Vercidium Audio integration (requires the Vercidium SDK, not shipped)",
            False,
        ),
        PathVariable(
            "vercidium_sdk",
            "Vercidium Audio SDK include directory (default: modules/astra_audio/thirdparty/vaudio/include)",
            "",
            validator=PathVariable.PathAccept,
        ),
    ]


def configure(env):
    pass
