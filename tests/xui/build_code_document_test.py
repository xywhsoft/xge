#!/usr/bin/env python3
"""Run CodeDocument's allocation-injected fixture with the rest of the production SDK."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[2]
DOCUMENT_OBJECT = "src_xui_code_xui_code_document.c.o"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runtime-dir", type=Path, help="already built Windows default SDK and its objects")
    args = parser.parse_args()
    if sys.platform != "win32":
        parser.error("This runner uses the Windows SDK link response.")

    runtime = (args.runtime_dir or ROOT / "build").resolve()
    if args.runtime_dir is None:
        subprocess.run([sys.executable, "tools/build/build.py", "default", str(runtime)],
                       cwd=ROOT, check=True)
    report = json.loads((runtime / "build-report.json").read_text(encoding="utf-8"))
    if report["profile"] != "default" or report["xrt_mode"] != "embedded":
        parser.error("Use an embedded default Windows SDK.")
    sdk_root = Path(report["source_root"])
    args_from_link = [json.loads(line) for line in (runtime / "link.rsp").read_text(encoding="utf-8").splitlines()]
    if args_from_link[:2] != ["-shared", "-o"]:
        raise RuntimeError("Unexpected Windows SDK link response")

    inputs = []
    replacements = 0
    for arg in args_from_link[3:]:
        if arg.startswith("-Wl,--out-implib,"):
            continue
        if Path(arg).name == DOCUMENT_OBJECT:
            replacements += 1
        elif arg.startswith("-"):
            inputs.append(arg)
        else:
            path = sdk_root / arg
            if not path.is_file():
                raise RuntimeError(f"Missing SDK link input: {path}")
            inputs.append(str(path))
    if replacements != 1:
        raise RuntimeError("Expected exactly one production CodeDocument object")

    # The test includes CodeDocument itself to inject allocation failures.
    # The rest of the link uses the SDK objects, not another copy from its DLL.
    out = ROOT / "build"
    out.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="code-document-", dir=out) as work:
        target = Path(work) / "xui_code_document_test.exe"
        cc = os.environ.get("CC") or "gcc"
        subprocess.run([cc, *report["flags"], "-o", str(target),
                        "tests/xui/xui_code_document_test.c", *inputs], cwd=ROOT, check=True)
        return subprocess.run([str(target), str(Path(work) / "document.txt")], cwd=work).returncode


if __name__ == "__main__":
    try:
        sys.exit(main())
    except subprocess.CalledProcessError as error:
        sys.exit(error.returncode)
    except (KeyError, OSError, RuntimeError, ValueError) as error:
        sys.exit(str(error))
