"""PlatformIO pre-build hook for the native tests: fails if other/CAN_database.dbc is stale compared to the firmware sources,
so that the DBC cannot silently drift from include/rtdb_vars.h and lib/dmas/dmas.h. Run scripts/dbc_gen.py to update it."""

import os
import subprocess

Import("env")  # noqa: F821  (provided by PlatformIO)

script = os.path.join(env.subst("$PROJECT_DIR"), "scripts", "dbc_gen.py")  # noqa: F821
if subprocess.call([env.subst("$PYTHONEXE"), script, "--check"]) != 0:  # noqa: F821
    env.Exit(1)  # noqa: F821
