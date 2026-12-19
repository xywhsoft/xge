"""Link white-box tests against the matching XGE SDK objects with GNU ld.

The optional recorder exists only in the test process. It observes calls at
the XUI/XGE boundary with GNU ld --wrap. Nothing is added to the SDK ABI.
"""
import argparse
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
HERE = ROOT / "tests/xui"


def run(args):
    subprocess.run(args, cwd=ROOT, check=True)


def test_files(path, seen):
    if path in seen or not path.is_file() or not path.is_relative_to(ROOT / "tests"):
        return
    seen.add(path)
    yield path
    includes = re.findall(r'(?m)^\s*#\s*include\s+"([^"]+\.[ch])"', path.read_text(encoding="utf-8-sig"))
    for name in includes:
        for base in (path.parent, ROOT):
            yield from test_files((base / name).resolve(), seen)


def includes_recorder(path):
    return any(part.name == "xui_test_recorder.h" for part in test_files(path, set()))


def recorder_flags():
    """GNU ld instrumentation shared by standalone and SDK-object builds."""
    draw = HERE / "xui_test_draw.c"
    symbols = sorted(set(re.findall(r"\b__wrap_(xui\w+)\(", draw.read_text(encoding="utf-8"))))
    return ["-Wno-unused-function", str(HERE / "xui_test_recorder.c"), str(draw),
            *["-Wl,--wrap=" + name for name in symbols]]


def link(sdk, compiler, args, recorder):
    # Use the builder's object list and platform libraries. Never link an
    # import library alongside definitions from the SDK's internal .c files.
    lines = (sdk / "link.rsp").read_text(encoding="utf-8").splitlines()
    if lines[:2] != ['"-shared"', '"-o"']:
        raise ValueError(f"Unexpected SDK link command in {sdk}")
    windows = lines[-1].startswith('"-Wl,--out-implib,')
    lines = [line for line in lines[3:] if not line.startswith(('"-Wl,--out-implib,', '"-Wl,-soname,'))]
    sources = [Path(arg) for arg in args if str(arg).endswith(".c")]
    names = {path.name for path in sources}
    # Fault injectors observe the same .o files as the test recorder.
    for name, probe in {
        "xui_color_picker_mutation_fault_test.c": "xui_color_picker_alloc_wrap.c",
        "xui_cascader_round51_resources_test.c": "xui_cascader_round51_fault_wrap.c",
    }.items():
        if name in names:
            sources.append(HERE / probe)
            args = [*args, HERE / probe]
    includes = ["-include", sdk / "xge_build_config.h", "@config/includes.rsp"]
    report = sdk / "build-report.json"
    if report.exists():
        defines = json.loads(report.read_text(encoding="utf-8")).get("defines", [])
        if any(d in ("XRT_MODULE_MEMORY_DEBUG", "XRT_MODULE_MEMORY_DEBUG=1") for d in defines):
            includes.append("-DXRT_MODULE_MEMORY_DEBUG")
    # A few suites exercise private allocation or static helpers by compiling
    # one production unit with the test. Exclude just that unit from the SDK.
    overrides = {
        "xui_file_dialog_test.c": ("src/xui/controls/xui_file_dialog.c", "XUI_FILE_DIALOG_TEST"),
        "xui_document_bidi_portability_test.c": ("src/xui/core/xui_text_bidi.c", "XUI_BIDI_TEST_ALLOCATOR"),
        "xui_text_bidi_test.c": ("src/xui/core/xui_text_bidi.c", "XUI_BIDI_TEST_ALLOCATOR"),
    }
    extra = []
    seen = set()
    for path in (part for src in sources for part in test_files(src.resolve(), seen)):
        code = path.read_text(encoding="utf-8-sig")
        for source in re.findall(r'(?m)^\s*#\s*include\s+"(?:\.\./)*((?:single|src)/[^"]+\.c)"', code):
            obj = source.replace("/", "_") + ".o"
            lines = [line for line in lines if not line.endswith(obj + '"')]
        for symbol in re.findall(r'\b__wrap_(x\w+)\(', code):
            lines.append('"-Wl,--wrap=' + symbol + '"')
    for name in names & overrides.keys():
        source, define = overrides[name]
        obj = source.replace("/", "_") + ".o"
        lines = [line for line in lines if not line.endswith(obj + '"')]
        extra.extend(["-D" + define, source])
    if windows:
        extra.extend(["-lcomctl32", "-lopengl32"])
    if recorder:
        extra.extend(recorder_flags())
    with tempfile.TemporaryDirectory(prefix="xui-test-") as tmp:
        response = Path(tmp) / "link.rsp"
        response.write_text("\n".join(lines) + "\n", encoding="utf-8")
        run([compiler, *includes, *args, *extra, "@" + str(response)])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("test", nargs="?", help="source file stem in tests/xui")
    parser.add_argument("--sdk", help="shared SDK build directory including link.rsp and its objects")
    parser.add_argument("--memory", action="store_true", help="build an allocation-fault SDK")
    parser.add_argument("--link", nargs=argparse.REMAINDER, help="link a white-box suite using the given compiler and flags")
    parser.add_argument("--wrap-flags", action="store_true", help="print ld switches for separately compiled test recorder sources")
    args = parser.parse_args()
    if args.wrap_flags:
        print(*[f for f in recorder_flags() if f.startswith("-Wl,")], sep="\n")
        return
    sdk = ROOT / (args.sdk or ("build/xui-mem" if args.memory else "build"))
    if not args.sdk:
        command = [sys.executable, "tools/build/build.py", "default"]
        if args.memory:
            command.extend([str(sdk.relative_to(ROOT)), "--define", "XRT_MODULE_MEMORY_DEBUG=1"])
        run(command)
    if args.link:
        if args.test:
            parser.error("Specify a test name or --link")
        link(sdk, args.link[0], args.link[1:], any(
            includes_recorder((ROOT / arg).resolve()) for arg in args.link[1:] if arg.endswith(".c")))
        return
    if not args.test:
        parser.error("Missing test name")
    source = HERE / (args.test + ".c")
    if source.parent != HERE or not source.is_file():
        parser.error("Expected an existing XUI test source file")
    exe = sdk / (args.test + ".exe")
    link(sdk, "gcc", ["-std=gnu11", "-O1", "-Wall", "-Wextra", "-Wno-unused-function",
                      "-Wno-unused-parameter", "-Wno-cast-function-type", source, "-o", exe],
         includes_recorder(source))
    run([exe])


if __name__ == "__main__":
    main()
