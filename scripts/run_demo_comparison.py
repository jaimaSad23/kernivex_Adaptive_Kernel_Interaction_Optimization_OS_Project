"""RQ5: the real log-processing demo under conventional mechanisms and KERNIVEX policies.

Every variant processes the SAME generated log (same seed). The script first proves that each run
produced the identical application result (line counts, severity counts, status-code counts,
checksum), then compares end-to-end time and IPC P99 latency. Nothing is simulated: each number is
read from a kernivex_demo.exe run.
"""
import argparse
import json
import random
import statistics as st
import subprocess
import sys
from pathlib import Path

from run_benchmarks import MODEL_MODES, ROOT, fingerprint, save, select_fixed
from analyze_results import paired_ci

CONVENTIONAL = ('static-pipe', 'static-socket', 'static-shm')
ADAPTIVE = ('drab', 'camo', 'independent', 'jaco-x')
EQUIVALENCE_KEYS = ('lines', 'bytes', 'checksum', 'severity', 'top_status_codes', 'unknown_status', 'logged_latency_us')

def plan_demo(fixed, repeats, lines):
    t, b, n, w = fixed
    variants = [('static-' + x, dict(mode='static', transport=x)) for x in ('pipe', 'socket', 'shm')]
    fixed_args = dict(mode='fixed', transport=t, batch=b, **{'max-wait-us': w})
    if t == 'shm':
        fixed_args['notify'] = n
    variants.append(('fixed-calibrated', fixed_args))
    variants.extend((m, dict(mode=m, transport='pipe', batch=16, **{'max-wait-us': 500})) for m in ADAPTIVE)
    rng = random.Random(32318)
    cells = []
    for seed in range(1, repeats + 1):
        block = [dict(variant=v, args=dict(o, seed=seed, **{'generate-lines': lines, 'deadline-us': 5000}))
                 for v, o in variants]
        rng.shuffle(block)
        cells.extend(block)
    return cells

def verify_demo(r, args):
    if r.get('schema') != 'kernivex.demo.v1' or r.get('status') != 'ok' or not r.get('checksum_ok') or not r.get('summary_match'):
        raise ValueError('demo status/integrity error')
    if r['lines'] != args['generate-lines'] or r['ipc_latency_us']['samples'] != r['lines']:
        raise ValueError('line count mismatch')
    if r['mode'] != args['mode'] or r['transport'] != args['transport']:
        raise ValueError('configuration mismatch')
    if not isinstance(r['elapsed_ns'], int) or r['elapsed_ns'] <= 0:
        raise ValueError('invalid elapsed time')

def check_equivalence(records):
    """All variants with the same seed must give the identical application result."""
    first = {}
    for rec in records:
        seed = rec['cell']['args']['seed']
        key = {k: rec['result'][k] for k in EQUIVALENCE_KEYS}
        ref = first.setdefault(seed, (rec['cell']['variant'], key))
        if ref[1] != key:
            raise ValueError(f"application result of {rec['cell']['variant']} differs from {ref[0]} (seed {seed})")

def summarize_demo(records):
    """records: list of dict(cell=..., result=...). Returns the machine-readable summary."""
    check_equivalence(records)
    by = {}
    for rec in records:
        r = rec['result']
        by.setdefault(rec['cell']['variant'], {})[rec['cell']['args']['seed']] = dict(
            elapsed_s=r['elapsed_ns'] / 1e9, p99_us=r['ipc_latency_us']['p99'], lines_per_s=r['throughput_lines_per_s'],
            decisions=r['controller']['decisions'], migrations=r['migration']['count'])
    seeds = sorted({s for v in by.values() for s in v})
    variants = {}
    for name, runs in sorted(by.items()):
        variants[name] = {k: st.median(x[k] for x in runs.values()) for k in ('elapsed_s', 'p99_us', 'lines_per_s')}
        variants[name]['runs'] = len(runs)
    comparisons = []
    for treatment in sorted(by):
        for baseline in sorted(by):
            if treatment == baseline or not (baseline in CONVENTIONAL or baseline == 'fixed-calibrated') or treatment in CONVENTIONAL:
                continue
            common = [s for s in seeds if s in by[treatment] and s in by[baseline]]
            row = dict(treatment=treatment, baseline=baseline, pairs=len(common))
            for metric in ('elapsed_s', 'p99_us'):
                ratios = [by[treatment][s][metric] / by[baseline][s][metric] for s in common]
                lo, hi = paired_ci(ratios)
                med = st.median(ratios)
                verdict = 'inconclusive' if lo is None else ('better' if hi < 1 else 'worse' if lo > 1 else 'inconclusive')
                row[metric] = dict(median_ratio=med, ci_low=lo, ci_high=hi, verdict=verdict)
            comparisons.append(row)
    return dict(schema='kernivex.demo_comparison.v1', seeds=seeds, variants=variants, comparisons=comparisons,
                note='ratio < 1 means the treatment was faster/lower than the baseline; verdict uses a 95% paired bootstrap CI of the median ratio')

def report(summary):
    lines = ['# RQ5: log-processing demo comparison', '',
             'Every run processed the same generated log; application results were verified identical across all variants.', '',
             '| variant | runs | median time (s) | median IPC P99 (us) | lines/s |', '|---|---|---|---|---|']
    for name, v in summary['variants'].items():
        lines.append(f"| {name} | {v['runs']} | {v['elapsed_s']:.3f} | {v['p99_us']:.1f} | {v['lines_per_s']:.0f} |")
    lines += ['', '## Paired comparisons (ratio < 1 = treatment better)', '',
              '| treatment | baseline | time ratio | time verdict | P99 ratio | P99 verdict |', '|---|---|---|---|---|---|']
    for c in summary['comparisons']:
        t, p = c['elapsed_s'], c['p99_us']
        lines.append(f"| {c['treatment']} | {c['baseline']} | {t['median_ratio']:.3f} | {t['verdict']} | {p['median_ratio']:.3f} | {p['verdict']} |")
    lines += ['', 'Verdicts come from measured runs only. "inconclusive" means the 95% interval includes 1.0.']
    return '\n'.join(lines) + '\n'

def run_cell(exe, cal, args, dest):
    cmd = [str(exe)]
    for k, v in args.items():
        cmd.extend(('--' + k, str(v)))
    if args['mode'] in MODEL_MODES:
        cmd.extend(('--calibration', str(cal)))
    cmd.extend(('--json', '--timeout-s', '1800'))
    proc = subprocess.run(cmd, capture_output=True, text=True, encoding='utf-8', timeout=1810)
    dest.with_suffix('.stdout').write_text(proc.stdout, encoding='utf-8')
    dest.with_suffix('.stderr').write_text(proc.stderr, encoding='utf-8')
    if proc.returncode:
        raise ValueError(f'demo exit {proc.returncode}')
    r = json.loads(proc.stdout)
    verify_demo(r, args)
    return r

def execute(a):
    exe = Path(a.demo).resolve(strict=True)
    cal = Path(a.calibration).resolve(strict=True)
    table = json.loads(cal.read_text(encoding='utf-8-sig'))
    raw = [json.loads(x) for x in cal.with_suffix('.runs.jsonl').read_text(encoding='utf-8-sig').splitlines() if x.strip()]
    fixed = select_fixed(raw, table['seeds'])
    cells = plan_demo(fixed, a.repeats, a.lines)
    out = Path(a.output).resolve()
    print(f'{len(cells)} demo runs of {a.lines} lines each (+ one 10% warm-up each)', flush=True)
    if a.plan_only:
        return 0
    out.mkdir(parents=True, exist_ok=False)
    save(out / 'experiment.json', dict(schema='kernivex.demo_experiment.v1', plan=cells, fixed_reference=fixed,
         executable_sha256=fingerprint(exe), calibration_sha256=fingerprint(cal), power_mode=a.power_mode))
    records = []
    for i, cell in enumerate(cells, 1):
        args = cell['args']
        run_cell(exe, cal, dict(args, **{'generate-lines': max(1, args['generate-lines'] // 10)}), out / f'{i:03d}-warm')
        r = run_cell(exe, cal, args, out / f'{i:03d}-measure')
        save(out / f'{i:03d}.json', dict(status='ok', cell=cell, result=r))
        records.append(dict(cell=cell, result=r))
        print(f'[{i}/{len(cells)}] {cell["variant"]} seed={args["seed"]}', flush=True)
    summary = summarize_demo(records)
    save(out / 'summary.json', summary)
    (out / 'report.md').write_text(report(summary), encoding='utf-8')
    print(report(summary))
    print(f'Evidence: {out}')
    return 0

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--demo', default=ROOT / 'build-m09/kernivex_demo.exe')
    p.add_argument('--calibration', default=ROOT / 'benchmarks/calibration/default.json')
    p.add_argument('--repeats', type=int, default=5)
    p.add_argument('--lines', type=int, default=200000)
    p.add_argument('--output', required=True)
    p.add_argument('--power-mode', default='unrecorded')
    p.add_argument('--plan-only', action='store_true')
    a = p.parse_args()
    if not 1 <= a.repeats <= 99 or not 1000 <= a.lines <= 5000000:
        print('repeats must be 1..99 and lines 1000..5000000', file=sys.stderr)
        return 2
    try:
        return execute(a)
    except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError) as exc:
        print(f'error: {exc}', file=sys.stderr)
        return 1

if __name__ == '__main__':
    sys.exit(main())
