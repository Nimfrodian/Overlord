"""PlatformIO post-build hook: regenerates other/CAN_database.dbc after the firmware was built successfully.

Registered on the firmware image, so it only runs when the build succeeded and never touches the DBC after a failed build.
A schema that dbc_gen.py cannot parse fails the build.
"""

import os
import subprocess

Import("env")  # noqa: F821  (provided by PlatformIO)


def update_dbc(target, source, env):
    script = os.path.join(env.subst("$PROJECT_DIR"), "scripts", "dbc_gen.py")
    return subprocess.call([env.subst("$PYTHONEXE"), script])


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", update_dbc)  # noqa: F821
