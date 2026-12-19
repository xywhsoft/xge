"""Build a Windows white-box XUI test against the exact SDK object set."""
import argparse
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]


def run(args):
    subprocess.run(args, cwd=ROOT, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("test", help="source file stem in tests/xui")
    parser.add_argument("--sdk", help="prebuilt Windows DLL build directory with its object files")
    args = parser.parse_args()
    if not args.sdk:
        run([sys.executable, "tools/build/build.py", "default"])
    sdk = ROOT / (args.sdk or "build")
    source = ROOT / "tests/xui" / (args.test + ".c")
    if source.parent != ROOT / "tests/xui" or not source.is_file():
        parser.error("Expected an existing XUI test source file")
    # Keep the builder's exact object selection and platform libraries. Never
    # link a DLL import stub alongside definitions from internal .c files.
    lines = (sdk / "link.rsp").read_text(encoding="utf-8").splitlines()
    if lines[:2] != ['"-shared"', '"-o"'] or not lines[-1].startswith('"-Wl,--out-implib,'):
        parser.error("Unexpected SDK linker response file")
    response = sdk / (args.test + ".rsp")
    response.write_text("\n".join(lines[3:-1]) + "\n", encoding="utf-8")
    exe = sdk / (args.test + ".exe")
    run(["gcc", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Wno-unused-function",
         "-Wno-unused-parameter", "-include", sdk / "xge_build_config.h",
         "@config/includes.rsp", source, "@" + str(response), "-o", exe])
    run([exe])


if __name__ == "__main__":
    main()
