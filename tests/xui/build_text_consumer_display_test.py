"""Build the white-box text consumer matrix against production XUI sources."""

import os
from pathlib import Path
import subprocess
import sys
from run_internal import recorder_flags


def main():
    root = Path(__file__).resolve().parents[2]
    out = root / "build/xui_text_consumer_display_test.exe"
    out.parent.mkdir(exist_ok=True)
    cc = os.environ.get("CC", "gcc")
    shaping = "XGE_ENABLE_HARFBUZZ=0"
    sources = subprocess.check_output(
        [sys.executable, "tools/build/build.py", "--define", shaping, "--sources-only"],
        cwd=root, text=True,
    ).split()
    # These implementations are already compiled in the test translation unit.
    consumers = {f"xui_{name}.c" for name in ("label", "hyperlink", "msgbox", "msgtip", "toast")}
    selected = [source for source in sources if Path(source).name not in consumers]
    if len(sources) - len(selected) != len(consumers):
        raise RuntimeError("Production build did not select all five text consumers")
    subprocess.run(
        [cc, "-Wa,-mbig-obj", "-O0", "-g", "-Wall", "-Wextra", "-Wno-unused-parameter",
         "-Wno-unused-function", "-Wno-cast-function-type", "-DXGE_DEBUGMODE=0",
         "-D" + shaping, "@config/includes.rsp", "-o", str(out),
         "tests/xui/xui_text_consumer_display_test.c", *recorder_flags(),
         "single/xge.c", *selected, "-lm", "-lws2_32", "-liphlpapi", "-lgdi32",
         "-luser32", "-lshell32", "-lole32", "-loleaut32", "-luuid", "-limm32",
         "-lwinmm", "-lavrt", "-ldwrite", "-lcomctl32", "-lopengl32"],
        cwd=root, check=True,
    )
    return subprocess.run([str(out)], cwd=root).returncode


if __name__ == "__main__":
    try:
        sys.exit(main())
    except subprocess.CalledProcessError as exc:
        sys.exit(exc.returncode)
    except (OSError, RuntimeError) as exc:
        sys.exit(str(exc))
