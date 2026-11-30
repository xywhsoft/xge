"""Link the drag/drop white-box test without exporting private XUI entry points."""

import os
from pathlib import Path
import subprocess
import sys


def main():
    root = Path(__file__).resolve().parents[2]
    out = root / "build/xui_drag_drop_reentry_test.exe"
    out.parent.mkdir(exist_ok=True)
    cc = os.environ.get("CC", "gcc")
    # Shaping is not exercised: use the same supported configuration in source
    # selection and compilation, without bringing a C++ dependency into the test.
    shaping = "XGE_ENABLE_HARFBUZZ=0"
    sources = subprocess.check_output(
        [sys.executable, "tools/build/build.py", "--define", shaping, "--sources-only"],
        cwd=root, text=True,
    ).split()
    if not sources:
        raise RuntimeError("Production build selected no XUI sources")

    subprocess.run(
        [cc, "-O0", "-g", "-Wall", "-Wextra", "-Wno-unused-parameter",
         "-Wno-unused-function", "-Wno-cast-function-type", "-DXGE_DEBUGMODE=0",
         "-D" + shaping, "@config/includes.rsp", "-o", str(out),
         "tests/xui/xui_drag_drop_reentry_test.c", "single/xge.c", *sources,
         "-lm", "-lws2_32", "-liphlpapi", "-lgdi32", "-luser32", "-lshell32",
         "-lole32", "-loleaut32", "-luuid", "-limm32", "-lwinmm", "-lavrt", "-ldwrite"],
        cwd=root, check=True,
    )
    return subprocess.run([str(out), *sys.argv[1:]], cwd=root).returncode


if __name__ == "__main__":
    try:
        sys.exit(main())
    except subprocess.CalledProcessError as exc:
        sys.exit(exc.returncode)
    except (OSError, RuntimeError) as exc:
        sys.exit(str(exc))
