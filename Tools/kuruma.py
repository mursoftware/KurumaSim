"""Development-only command line helpers for KurumaSim."""

from __future__ import annotations

import argparse
import importlib.util
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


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


def build(configuration: str = "Debug") -> int:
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
        f"/p:Configuration={configuration}",
        "/p:Platform=x64",
        "/p:PreferredToolArchitecture=x64",
        f"/p:OutDir={OUTPUT_DIR}{os.sep}",
        f"/p:IntDir={OUTPUT_DIR / ('kuruma-' + configuration.lower())}{os.sep}",
    ]
    print(f"Building KurumaSimulator ({configuration} | x64)...")
    result = subprocess.run(command, cwd=ROOT, check=False)
    return result.returncode


def run() -> int:
    if not APP.is_file():
        print("Executable not found. Run `python Tools/kuruma.py build` first.", file=sys.stderr)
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


def render(view: int, output: Path) -> None:
    from PIL import Image

    if not APP.is_file():
        raise ValueError("Run kuruma.py build first.")
    if output.suffix.lower() != ".png":
        raise ValueError("Render output must be a .png file.")
    with tempfile.TemporaryDirectory(dir=OUTPUT_DIR) as folder:
        raw = Path(folder) / "frame.rgba"
        env = dict(os.environ, KURUMA_CAPTURE=str(raw), KURUMA_VIEW=str(view))
        subprocess.run([str(APP)], cwd=ROOT, env=env, timeout=120, check=True)
        if not raw.exists():
            raise ValueError("No frame returned. Rebuild the simulator and check GPU settings.")
        with raw.open("rb") as stream:
            width, height = map(int, stream.readline().split())
            frame = Image.frombytes("RGBA", (width, height), stream.read()).convert("RGB")
        output.parent.mkdir(parents=True, exist_ok=True)
        frame.save(output)
        print(f"View {view} ({width}x{height}): {output}")


def compare(actual: Path, reference: Path, folder: Path) -> None:
    from PIL import Image, ImageChops, ImageOps, ImageStat

    def read(path):
        with Image.open(path) as image:
            return ImageOps.exif_transpose(image).convert("RGB")

    frame, ref = read(actual), read(reference)
    if ref.size != frame.size:
        print(f"Center-cropping reference {ref.size} to fit {frame.size}")
        ref = ImageOps.fit(ref, frame.size, method=Image.Resampling.LANCZOS)
    diff = ImageChops.difference(frame, ref)
    mae = sum(ImageStat.Stat(diff).mean) / 3
    pair = Image.new("RGB", (frame.width * 2, frame.height))
    pair.paste(ref)
    pair.paste(frame, (frame.width, 0))
    folder.mkdir(parents=True, exist_ok=True)
    pair.save(folder / "comparison.png")
    diff.save(folder / "difference.png")
    print(f"Reference (left), render (right) and absolute difference saved in {folder}")
    print(f"RGB mean absolute error (0-255): {mae:.4f}")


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
    build_parser = commands.add_parser("build", help="build the x64 executable")
    build_parser.add_argument("--config", choices=("Debug", "Release"), default="Debug")
    commands.add_parser("run", help="run the existing x64 executable")
    commands.add_parser("dev", help="build and launch the Debug executable")
    commands.add_parser("check-track", help="run the Tsukuba asset checker")
    shot = commands.add_parser("render", help="save a fixed Tsukuba F6 view as PNG")
    shot.add_argument("--view", type=int, choices=range(1, 9), default=1)
    shot.add_argument("--output", type=Path, default=OUTPUT_DIR / "render.png")
    shot.add_argument("--reference", type=Path, help="also compare against this image")
    check = commands.add_parser("compare", help="compare a saved render with a reference")
    check.add_argument("actual", type=Path)
    check.add_argument("reference", type=Path)
    check.add_argument("--dir", type=Path, default=OUTPUT_DIR)
    args = parser.parse_args()

    if args.command in ("render", "compare"):
        try:
            capture = args.command == "render"
            actual = args.output if capture else args.actual
            folder = actual.parent if capture else args.dir
            if args.reference:
                inputs = {actual.resolve(), args.reference.resolve()}
                outputs = {(folder / name).resolve() for name in ("comparison.png", "difference.png")}
                if (capture and len(inputs) == 1) or inputs & outputs:
                    raise ValueError("Choose distinct input and output paths.")
                if not args.reference.is_file():
                    raise ValueError(f"Missing reference: {args.reference}")
            if capture:
                render(args.view, actual)
            if args.reference:
                compare(actual, args.reference, folder)
            return 0
        except (ImportError, OSError, ValueError, subprocess.SubprocessError) as exc:
            print(f"{args.command}: {exc}", file=sys.stderr)
            return 1
    if args.command == "doctor":
        return doctor()
    if args.command == "build":
        return build(args.config)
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
