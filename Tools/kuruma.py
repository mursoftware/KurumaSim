"""Development-only command line helpers for KurumaSim."""

from __future__ import annotations

import argparse
import importlib.util
import os
from pathlib import Path
import shutil
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
OUTPUT_DIR = ROOT / ".codex-debug"
APP = OUTPUT_DIR / "KurumaSimulator.exe"
SOLUTION = ROOT / "KurumaSimulator.sln"


def find_msbuild() -> str | None:
    """Find MSBuild from PATH or a Visual Studio installation."""
    on_path = shutil.which("msbuild")
    if on_path:
        return on_path

    program_files = os.environ.get("ProgramFiles(x86)") or os.environ.get("ProgramFiles")
    if not program_files:
        return None
    vswhere = Path(program_files) / "Microsoft Visual Studio/Installer/vswhere.exe"
    if not vswhere.is_file():
        return None

    try:
        result = subprocess.run(
            [str(vswhere), "-latest", "-products", "*", "-requires",
             "Microsoft.Component.MSBuild", "-find", "MSBuild/Current/Bin/MSBuild.exe"],
            check=True,
            capture_output=True,
            text=True,
        )
    except (OSError, subprocess.CalledProcessError):
        return None
    return next((line.strip() for line in result.stdout.splitlines() if line.strip()), None)


def build() -> int:
    msbuild = find_msbuild()
    if not msbuild:
        print("MSBuild was not found. Install Visual Studio Build Tools with the C++ workload.", file=sys.stderr)
        return 1

    OUTPUT_DIR.mkdir(parents=True, exist_ok=True)
    command = [
        msbuild,
        str(SOLUTION),
        "/m",
        "/nologo",
        "/p:Configuration=Debug",
        "/p:Platform=x64",
        f"/p:OutDir={OUTPUT_DIR}{os.sep}",
    ]
    print("Building KurumaSimulator (Debug | x64)...")
    result = subprocess.run(command, cwd=ROOT, check=False)
    return result.returncode


def run() -> int:
    if not APP.is_file():
        print("Debug executable not found. Run `python Tools/kuruma.py build` first.", file=sys.stderr)
        return 1
    print(f"Launching {APP.relative_to(ROOT)}")
    return subprocess.run([str(APP)], cwd=ROOT, check=False).returncode


def doctor() -> int:
    msbuild = find_msbuild()
    print(f"Repository: {ROOT}")
    print(f"Python: {sys.version.split()[0]} ({sys.executable})")
    print(f"MSBuild: {msbuild or 'not found'}")
    print(f"Debug output: {APP.relative_to(ROOT)}")
    track_tools_available = True
    for module in ("numpy", "PIL", "shapely"):
        available = importlib.util.find_spec(module) is not None
        print(f"Track checker dependency {module}: {'available' if available else 'missing'}")
        track_tools_available = track_tools_available and available
    texconv = shutil.which("texconv")
    print(f"texconv: {texconv or 'not found (required by check-track)'}")
    track_tools_available = track_tools_available and texconv is not None
    return 0 if msbuild and track_tools_available else 1


def check_track() -> int:
    checker = ROOT / "Tools" / "check_tsukuba.py"
    print("Checking Tsukuba track assets...")
    return subprocess.run([sys.executable, str(checker)], cwd=ROOT, check=False).returncode


def main() -> int:
    parser = argparse.ArgumentParser(
        prog="kuruma",
        description="Development-only build and debug commands for KurumaSim.",
        epilog=(
            "Examples: python Tools/kuruma.py doctor; "
            "python Tools/kuruma.py dev; python Tools/kuruma.py check-track"
        ),
    )
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("doctor", help="show available development tools")
    commands.add_parser("build", help="build the Debug x64 executable")
    commands.add_parser("run", help="run the existing Debug executable")
    commands.add_parser("dev", help="build and launch the Debug executable")
    commands.add_parser("check-track", help="run the Tsukuba asset checker")
    args = parser.parse_args()

    if args.command == "doctor":
        return doctor()
    if args.command == "build":
        return build()
    if args.command == "run":
        return run()
    if args.command == "dev":
        result = build()
        return result if result else run()
    if args.command == "check-track":
        return check_track()
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
