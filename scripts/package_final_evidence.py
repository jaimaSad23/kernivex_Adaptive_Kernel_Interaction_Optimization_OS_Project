"""Stage D2: pack the final evaluation evidence into ONE zip file.

The zip holds only small, reviewable evidence: the curated analysis folders
(reports, CSV, JSON, PNG), the experiment.json of every raw profile folder
(it records the plan, calibration fingerprint and environment), and the
calibration table that was used. It does NOT hold the thousands of raw
per-run files. MANIFEST.json lists the SHA-256 of every packed file so the
numbers cannot silently change after packing.

  python scripts/package_final_evidence.py --curated DIR --raw DIR \
         --calibration FILE --output FILE.zip [--bench-version TEXT]
  python scripts/package_final_evidence.py --self-test
"""
import argparse
import hashlib
import json
import platform
import re
import sys
import tempfile
import zipfile
from pathlib import Path

MAX_TOTAL_BYTES = 40 * 1024 * 1024
KEEP_SUFFIXES = {'.md', '.csv', '.json', '.png', '.txt', '.jsonl', '.stdout', '.stderr'}
USER_PATH = re.compile(r'[A-Za-z]:\\Users\\[^\\\s"\']+', re.IGNORECASE)


def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    return h.hexdigest()


def collect(curated, raw, calibration):
    """Return [(archive_name, source_path)] without following links."""
    items = []
    for src in sorted(curated.rglob('*')):
        if src.is_symlink() or not src.is_file():
            continue
        if src.suffix.lower() not in KEEP_SUFFIXES:
            continue
        items.append(('curated/' + src.relative_to(curated).as_posix(), src))
    for sub in sorted(p for p in raw.iterdir() if p.is_dir() and not p.is_symlink()):
        manifest = sub / 'experiment.json'
        if manifest.is_file() and not manifest.is_symlink():
            items.append((f'raw-experiment/{sub.name}/experiment.json', manifest))
    for name in (calibration, calibration.with_suffix('.runs.jsonl')):
        if name.is_file() and not name.is_symlink():
            items.append(('calibration/' + name.name, name))
    return items


def package(curated, raw, calibration, output, bench_version=''):
    curated, raw, calibration, output = (Path(x).resolve() for x in (curated, raw, calibration, output))
    if not curated.is_dir():
        raise ValueError(f'curated folder not found: {curated}')
    if not raw.is_dir():
        raise ValueError(f'raw folder not found: {raw}')
    if not calibration.is_file():
        raise ValueError(f'calibration file not found: {calibration}')
    items = collect(curated, raw, calibration)
    if not any(n.endswith('summary.json') for n, _ in items):
        raise ValueError('no summary.json found: the analysis did not finish')
    total = sum(p.stat().st_size for _, p in items)
    if total > MAX_TOTAL_BYTES:
        raise ValueError(f'evidence is {total} bytes, over the {MAX_TOTAL_BYTES} byte limit')
    entries, user_paths = [], []
    for name, src in items:
        entries.append(dict(path=name, bytes=src.stat().st_size, sha256=sha256(src)))
        if src.suffix.lower() in {'.md', '.csv', '.json', '.txt', '.jsonl', '.stdout', '.stderr'}:
            if USER_PATH.search(src.read_text(encoding='utf-8', errors='replace')):
                user_paths.append(name)
    manifest = dict(
        schema='kernivex.final_evidence.v1',
        bench_version=bench_version,
        python=sys.version.split()[0],
        platform=platform.system() + ' ' + platform.release(),
        files=entries,
    )
    output.parent.mkdir(parents=True, exist_ok=True)
    tmp = output.with_suffix('.zip.tmp')
    with zipfile.ZipFile(tmp, 'w', zipfile.ZIP_DEFLATED) as z:
        z.writestr('MANIFEST.json', json.dumps(manifest, indent=2) + '\n')
        for name, src in items:
            z.write(src, name)
    tmp.replace(output)
    return output, len(items), total, user_paths


def self_test():
    with tempfile.TemporaryDirectory() as t:
        t = Path(t)
        cur, raw = t / 'cur', t / 'raw'
        (cur / 'standard' / 'plots').mkdir(parents=True)
        (cur / 'standard' / 'summary.json').write_text('{"ok": 1}', encoding='utf-8')
        (cur / 'standard' / 'plots' / 'a.png').write_bytes(b'\x89PNG')
        (cur / 'standard' / 'skip.exe').write_bytes(b'MZ')
        (raw / 'standard').mkdir(parents=True)
        (raw / 'standard' / 'experiment.json').write_text('{}', encoding='utf-8')
        (raw / 'standard' / '00001.json').write_text('{}', encoding='utf-8')
        cal = t / 'final.json'
        cal.write_text('{}', encoding='utf-8')
        cal.with_suffix('.runs.jsonl').write_text('{}\n', encoding='utf-8')
        out, count, _, paths = package(cur, raw, cal, t / 'out' / 'e.zip', 'x')
        with zipfile.ZipFile(out) as z:
            names = set(z.namelist())
            manifest = json.loads(z.read('MANIFEST.json'))
        assert 'curated/standard/summary.json' in names
        assert 'curated/standard/plots/a.png' in names
        assert 'raw-experiment/standard/experiment.json' in names
        assert 'calibration/final.json' in names and 'calibration/final.runs.jsonl' in names
        assert 'curated/standard/skip.exe' not in names
        assert 'raw-experiment/standard/00001.json' not in names
        assert count == 5 and len(manifest['files']) == 5 and paths == []
        for e in manifest['files']:
            assert len(e['sha256']) == 64
        (cur / 'standard' / 'note.txt').write_text('C:\\Users\\someone\\x', encoding='utf-8')
        _, _, _, paths = package(cur, raw, cal, t / 'out' / 'e2.zip')
        assert paths == ['curated/standard/note.txt']
        (cur / 'standard' / 'summary.json').unlink()
        try:
            package(cur, raw, cal, t / 'out' / 'e3.zip')
        except ValueError:
            pass
        else:
            raise AssertionError('unfinished analysis was packed')
        try:
            package(t / 'missing', raw, cal, t / 'out' / 'e4.zip')
        except ValueError:
            pass
        else:
            raise AssertionError('missing folder accepted')
    print('Stage D2 evidence packager self-test passed')


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--curated')
    p.add_argument('--raw')
    p.add_argument('--calibration')
    p.add_argument('--output')
    p.add_argument('--bench-version', default='')
    p.add_argument('--self-test', action='store_true')
    a = p.parse_args()
    if a.self_test:
        self_test()
        return 0
    if not (a.curated and a.raw and a.calibration and a.output):
        p.error('--curated, --raw, --calibration and --output are required')
    try:
        out, count, total, user_paths = package(a.curated, a.raw, a.calibration, a.output, a.bench_version)
    except (OSError, ValueError) as exc:
        print(f'Packaging failed: {exc}', file=sys.stderr)
        return 1
    print(f'Evidence zip: {out}')
    print(f'Files: {count}, content {total / 1024:.0f} KiB, zip {out.stat().st_size / 1024:.0f} KiB')
    if user_paths:
        print('NOTE: these files contain a Windows user-profile path; open them before sharing:')
        for n in user_paths:
            print('  ' + n)
    return 0


if __name__ == '__main__':
    sys.exit(main())
