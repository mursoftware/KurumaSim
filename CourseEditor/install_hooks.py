"""Install the editor hooks in the local Tsukuba generator when needed.

The project's Tools directory is ignored by Git. These checked-in patch scripts
retain the integration for a fresh copy of that generator.
"""
import os
from pathlib import Path
import runpy
import shutil
import uuid

ROOT = Path(__file__).resolve().parents[1]
HERE = Path(__file__).resolve().parent


def ensure_hooks():
    source = ROOT/'Tools'/'Tsukuba.py'
    if not source.is_file():
        raise RuntimeError('Tools/Tsukuba.py is required to generate the course')
    text = source.read_text(encoding='utf8')
    if 'course_edits =' in text:
        if 'CUSHION_RUNS=' not in text or 'def facility_position(' not in text or 'KURUMA_COURSE_EDITS' not in text:
            raise RuntimeError('Incomplete course editor hooks in Tools/Tsukuba.py')
        if 'Preserve the inner pit seam' not in text:
            raise RuntimeError('Incomplete course editor hooks. Restore the original generator before reinstalling.')
        if 'def screen_in(' not in text:
            runpy.run_path(str(HERE/'hooks_v1_ranges.py'))
        if ("course_edits.document.get('beziers')" not in text or
                '# Keep inactive verge strips ordered' not in text):
            runpy.run_path(str(HERE/'hooks_v1_bezier.py'))
        return
    backup = ROOT/'.codex-debug'/('Tsukuba-before-editor-'+uuid.uuid4().hex+'.py')
    backup.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, backup)
    previous = Path.cwd()
    try:
        os.chdir(ROOT)
        runpy.run_path(str(HERE/'hooks_v1.py'))
        runpy.run_path(str(HERE/'hooks_v1_refine.py'))
        runpy.run_path(str(HERE/'hooks_v1_final.py'))
        runpy.run_path(str(HERE/'hooks_v1_ranges.py'))
        runpy.run_path(str(HERE/'hooks_v1_bezier.py'))
    except Exception:
        shutil.copy2(backup, source)
        raise
    finally:
        os.chdir(previous)


if __name__ == '__main__':
    ensure_hooks()
    print('Course editor hooks are ready.')
