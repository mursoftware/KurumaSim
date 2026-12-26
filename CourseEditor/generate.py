"""Generate a staged mesh, or explicitly install it with --apply.

The generator requires NumPy, Pillow and Shapely 2.1 or newer. Texture files
are reused. The simulator rebuilds its OBJ cache after an installation.
"""
import argparse
from datetime import datetime
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import uuid

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from CourseEditor.adjustments import DEFAULT_FILE, validate_editor

STAGE = ROOT/'.codex-debug'/'course-preview'/'Tsukuba'
ASSET = ROOT/'Asset'/'Road'/'Tsukuba'


def generate(snapshot=DEFAULT_FILE, apply=False):
    from CourseEditor.install_hooks import ensure_hooks
    ensure_hooks()
    snapshot = Path(snapshot).resolve()
    if snapshot.exists():
        baseline=json.loads((ROOT/'CourseEditor'/'baseline.json').read_text(encoding='utf8'))
        validate_editor(json.loads(snapshot.read_text(encoding='utf8')),baseline['rangeCatalog'],
                        {k:v['length'] for k,v in baseline['routes'].items()})
    STAGE.mkdir(parents=True, exist_ok=True)
    lock = STAGE.parent/'generation.lock'
    try:
        fd = os.open(lock, os.O_CREAT | os.O_EXCL | os.O_WRONLY)
    except FileExistsError:
        raise RuntimeError(f'Generation already running, or stale lock at {lock}')
    try:
        os.close(fd)
        env = dict(os.environ, KURUMA_TSUKUBA_OUTPUT=str(STAGE),
                   KURUMA_COURSE_EDITS=str(snapshot))
        env.pop('KURUMA_COURSE_BASELINE', None)
        subprocess.run([sys.executable, str(ROOT/'Tools'/'Tsukuba.py'), '--mesh-only'],
                       cwd=ROOT, env=env, check=True)
        if apply:
            install()
    finally:
        lock.unlink(missing_ok=True)


def install():
    files = ['Tsukuba.obj', 'Tsukuba.mtl']
    for name in files:
        if not (STAGE/name).is_file():
            raise RuntimeError(f'Missing staged file {name}')
    stamp = datetime.now().strftime('%Y%m%d-%H%M%S')+'-'+uuid.uuid4().hex[:8]
    backup = ROOT/'.codex-debug'/'course-backups'/stamp
    backup.mkdir(parents=True)
    existing = [name for name in files+['Tsukuba.objbin'] if (ASSET/name).exists()]
    for name in existing:
        shutil.copy2(ASSET/name, backup/name)
    try:
        for name in files:
            tmp = ASSET/(name+'.course-tmp')
            shutil.copy2(STAGE/name, tmp)
            os.replace(tmp, ASSET/name)
        # The simulator builds this cache from the newly installed OBJ.
        (ASSET/'Tsukuba.objbin').unlink(missing_ok=True)
    except OSError:
        for name in existing:
            shutil.copy2(backup/name, ASSET/name)
        raise
    print(f'Installed. Previous files: {backup}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--apply', action='store_true', help='Back up and install into the simulator')
    parser.add_argument('--snapshot', type=Path, default=DEFAULT_FILE, help=argparse.SUPPRESS)
    args = parser.parse_args()
    try:
        generate(args.snapshot, apply=args.apply)
        if not args.apply:
            print(f'Staged mesh: {STAGE}')
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as exc:
        print(f'Generation failed: {exc}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
