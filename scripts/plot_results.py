"""Draw publication-style figures from a curated KERNIVEX analysis folder (pandas + Matplotlib).

Reads <folder>/summary.json (written by analyze_results.py) and writes PNG files to <folder>/plots.
Only measured values are drawn: bars are medians with the interquartile range, the forest plots show the
paired bootstrap interval, and a comparison with fewer than two paired seeds has no interval and is skipped.
"""
import argparse
import json
import sys
from pathlib import Path

import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
import pandas as pd

HIGHLIGHT = {'jaco-x': '#1b9e77'}
DEFAULT = '#4c78a8'

def load(folder):
    data = json.loads((Path(folder) / 'summary.json').read_text(encoding='utf-8-sig'))
    if data.get('schema') != 'kernivex.analysis.v1':
        raise ValueError('unsupported analysis schema')
    groups = pd.DataFrame(data['groups'])
    pairs = pd.DataFrame(data['paired_p99'])
    if not groups.empty:
        groups = groups[groups['metric'] == 'p99_us']
    return data, groups, pairs

def _finish(fig, path):
    fig.tight_layout()
    fig.savefig(path, dpi=150)
    plt.close(fig)
    return path

def policy_bars(groups, out):
    """One figure per payload size, one panel per workload: median P99 with IQR for every policy."""
    files = []
    plain = groups[~groups['variant'].str.contains('@')]
    for size, part in plain.groupby('size'):
        workloads = sorted(part['workload'].unique())
        cols = min(3, len(workloads))
        rows = -(-len(workloads) // cols)
        fig, axes = plt.subplots(rows, cols, figsize=(5.2 * cols, 0.34 * part['variant'].nunique() * rows + 1.6 * rows), squeeze=False)
        for ax, workload in zip(axes.flat, workloads):
            sub = part[part['workload'] == workload].sort_values('median')
            err = [(sub['median'] - sub['q1']).clip(lower=0), (sub['q3'] - sub['median']).clip(lower=0)]
            ax.barh(sub['variant'], sub['median'], xerr=err, color=[HIGHLIGHT.get(v, DEFAULT) for v in sub['variant']],
                    ecolor='#222222', capsize=2)
            ax.set_title(workload)
            ax.set_xlabel('P99 latency (us), median and IQR')
            ax.invert_yaxis()
        for ax in list(axes.flat)[len(workloads):]:
            ax.set_visible(False)
        fig.suptitle(f'Policy comparison, {size} B payload')
        files.append(_finish(fig, out / f'p99_policies_{size}B.png'))
    return files

def forest(pairs, out):
    """Paired P99 difference (treatment minus baseline). Negative favours the treatment."""
    files = []
    usable = pairs.dropna(subset=['ci95_low', 'ci95_high']) if not pairs.empty else pairs
    if usable.empty:
        return files
    usable = usable[~usable['treatment'].str.contains('@') & ~usable['baseline'].str.contains('@')]
    for size, part in usable.groupby('size'):
        part = part.assign(label=part['treatment'] + ' vs ' + part['baseline'] + ' [' + part['workload'] + ']').sort_values(['treatment', 'baseline', 'workload'])
        fig, ax = plt.subplots(figsize=(9, 0.3 * len(part) + 1.8))
        y = range(len(part))
        colors = ['#1b9e77' if hi < 0 else '#d95f02' if lo > 0 else '#7f7f7f' for lo, hi in zip(part['ci95_low'], part['ci95_high'])]
        ax.hlines(list(y), part['ci95_low'], part['ci95_high'], colors=colors, linewidth=2)
        ax.scatter(part['median_p99_delta_us'], list(y), c=colors, zorder=3, s=22)
        ax.axvline(0, color='black', linewidth=0.8)
        ax.set_yticks(list(y), part['label'], fontsize=7)
        ax.invert_yaxis()
        ax.set_xlabel('P99 difference (us), negative favours the treatment; green = lower, orange = higher, grey = includes 0')
        ax.set_title(f'Paired P99 differences with 95% bootstrap interval, {size} B payload')
        files.append(_finish(fig, out / f'paired_p99_{size}B.png'))
    return files

def contention(groups, out):
    """Median P99 of each policy with no, CPU and memory contention (variant names end in @none/@cpu/@memory)."""
    sub = groups[groups['variant'].str.contains('@')].copy()
    if sub.empty:
        return []
    sub[['policy', 'load']] = sub['variant'].str.split('@', n=1, expand=True)
    order = [x for x in ('none', 'cpu', 'memory') if x in set(sub['load'])]
    workloads = sorted(sub['workload'].unique())
    fig, axes = plt.subplots(1, len(workloads), figsize=(5 * len(workloads), 4), squeeze=False, sharey=False)
    for ax, workload in zip(axes[0], workloads):
        # one point per policy and load; if several payload sizes were measured their medians are combined
        for policy, part in sub[sub['workload'] == workload].groupby('policy'):
            part = part.groupby('load')['median'].median().reindex(order)
            ax.plot(order, part.values, marker='o', label=policy)
        ax.set_title(workload)
        ax.set_xlabel('contention')
        ax.set_ylabel('P99 latency (us), median')
        ax.set_yscale('log')
    axes[0][0].legend(fontsize=7)
    fig.suptitle('Effect of CPU and memory contention')
    return [_finish(fig, out / 'contention_p99.png')]

def ablation(groups, out):
    """JACO-X against its ablations (variant names jaco-x and jaco-x-<ablation>)."""
    sub = groups[groups['variant'].str.fullmatch(r'jaco-x(-no-[a-z]+)?')]
    if sub['variant'].nunique() < 2:
        return []
    table = sub.pivot_table(index='workload', columns='variant', values='median', aggfunc='median')
    fig, ax = plt.subplots(figsize=(1.6 * len(table) + 4, 4.5))
    table.plot.bar(ax=ax, width=0.85)
    ax.set_ylabel('P99 latency (us), median')
    ax.set_title('JACO-X and its ablations')
    ax.legend(fontsize=7)
    ax.tick_params(axis='x', rotation=30)
    return [_finish(fig, out / 'ablation_p99.png')]

def make_plots(folder):
    data, groups, pairs = load(folder)
    if groups.empty:
        raise ValueError('no P99 groups to plot')
    out = Path(folder) / 'plots'
    out.mkdir(exist_ok=True)
    files = policy_bars(groups, out) + forest(pairs, out) + contention(groups, out) + ablation(groups, out)
    (out / 'README.txt').write_text(
        f"Figures drawn from summary.json of this folder (profile {data.get('profile')}, {data.get('accepted')}/{data.get('expected')} accepted runs).\n"
        'Bars are medians with the interquartile range; intervals are paired bootstrap 95% intervals. No value is estimated.\n', encoding='utf-8')
    return files

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--input', required=True, help='curated analysis folder containing summary.json')
    a = p.parse_args()
    try:
        files = make_plots(a.input)
    except (OSError, ValueError, KeyError) as exc:
        print(f'error: {exc}', file=sys.stderr)
        return 1
    for f in files:
        print(f)
    print(f'{len(files)} figures written to {Path(a.input) / "plots"}')
    return 0

if __name__ == '__main__':
    sys.exit(main())
