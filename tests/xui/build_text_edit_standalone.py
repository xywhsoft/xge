"""Build and run a TextEdit test with link-time wrappers, without a DLL."""

import os
from pathlib import Path
import subprocess
import sys


WRAPS = {
    "display": ("xrtMalloc",),
    "lifetime": ("xuiWidgetDestroy", "xrtFree"),
}
TEXT_EDIT = "src/xui/core/xui_text_edit.c"
NATIVE_PROXY = "src/xui/core/xui_proxy_xge.c"
CONTROLS = ("CHECKBOX", "FIND", "INPUT", "MENU", "POPUP", "SCROLLBAR",
            "SCROLL_FRAME", "SCROLL_VIEW", "TEXT_EDIT", "WINDOW")


def main():
    if len(sys.argv) < 2 or sys.argv[1] not in WRAPS:
        sys.exit("Usage: build_text_edit_standalone.py {display|lifetime} [test arguments]")
    if sys.platform not in ("win32", "linux"):
        sys.exit("The TextEdit standalone tests require Windows or Linux with GCC.")
    test = sys.argv[1]
    root = Path(__file__).resolve().parents[2]
    windows = sys.platform == "win32"
    env = os.environ.copy()
    cc = env["CC"] = env.get("CC") or "gcc"
    stem = f"xui_text_edit_{test}"
    default_out = f"build/{stem}" + ("_test.exe" if windows else "_asan")
    out = root / (os.environ.get(f"XUI_TEXT_EDIT_{test.upper()}_TEST_OUT") or default_out)
    out.parent.mkdir(parents=True, exist_ok=True)

    # Use the project's lean UI profile plus the controls used by TextEdit.
    # Apply the same feature switches to the manifest probe and to GCC.
    defines = ["XGE_ENABLE_HARFBUZZ=0", *[f"XUI_ENABLE_{control}=1" for control in CONTROLS]]
    selection = [option for define in defines for option in ("--define", define)]
    sources = subprocess.check_output(
        [sys.executable, "tools/build/build.py", "ui-min", str(out.parent),
         *selection, "--sources-only"],
        cwd=root, env=env, text=True,
    ).split()
    if sources.count(TEXT_EDIT) != 1 or sources.count(NATIVE_PROXY) != 1:
        raise RuntimeError("Expected one TextEdit and one native proxy in the selected XUI sources")
    sources.remove(NATIVE_PROXY)  # Both tests supply a headless mock proxy.
    if test == "display":
        # The white-box display test already includes TextEdit's implementation.
        sources.remove(TEXT_EDIT)

    flags = ["-O1", "-g", "-Wall", "-Wextra", "-Wno-unused-parameter",
             "-Wno-unused-function", "-Wno-cast-function-type", "-DXGE_DEBUGMODE=0",
             "-DXGE_BUILD_PROFILE=XGE_PROFILE_UI_MIN", *["-D" + define for define in defines],
             "@config/includes.rsp"]
    if windows:
        libraries = ["ws2_32", "iphlpapi", "gdi32", "user32", "ole32", "oleaut32", "uuid"]
    else:
        flags += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]
        libraries = ["dl", "pthread"]
        env["ASAN_OPTIONS"] = "detect_leaks=1:halt_on_error=1"
        env["UBSAN_OPTIONS"] = "halt_on_error=1"

    # All wrapped callers must be linked into the executable, not a shared SDK.
    subprocess.run(
        [cc, *flags, "-o", str(out), f"tests/xui/{stem}_test.c",
         "tests/xui/xui_test_proxy.c", "tests/xui/xui_test_xrt_impl.c", *sources,
         *[f"-Wl,--wrap={symbol}" for symbol in WRAPS[test]],
         "-lm", *["-l" + name for name in libraries]],
        cwd=root, env=env, check=True,
    )
    return subprocess.run([str(out), *sys.argv[2:]], cwd=root, env=env).returncode


if __name__ == "__main__":
    try:
        sys.exit(main())
    except subprocess.CalledProcessError as error:
        sys.exit(error.returncode)
    except (OSError, RuntimeError) as error:
        sys.exit(str(error))
