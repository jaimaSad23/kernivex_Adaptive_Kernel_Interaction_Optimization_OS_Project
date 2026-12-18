"""Summarize native benchmark JSON by matched workload, size and evaluation seed."""
import argparse
import csv
import json
import math
import random
import statistics as st
import sys
from collections import defaultdict
from pathlib import Path
from run_benchmarks import save,verify

PAIRS=[('jaco','independent'),('predictive','jaco'),('jaco-x','predictive'),('jaco-x','fixed-calibrated')]
def quantile(v,q):
    a=sorted(v);pos=(len(a)-1)*q
    i=int(pos)
    return a[i]+(pos-i)*(a[min(i+1,len(a)-1)]-a[i])

def paired_ci(values):
    if len(values)<2:return None,None
    rng=random.Random(32318)
    draws=[st.median(rng.choices(values,k=len(values))) for _ in range(2000)]
    return quantile(draws,.025),quantile(draws,.975)

def metrics(r):
    n=r['integrity']['received']; counts=r['counts']; m=r['migration']; ctl=r['controller']
    f=r.get('forecast',{})
    row={k+'_us':r['latency_us'][k] for k in ('p50','p95','p99','max')}
    row.update(throughput_msgs_s=r['throughput_msgs_per_s'],cpu_ms=sum(r['cpu_ms'][k] for k in ('producer','consumer')),
        miss_pct=100*r['deadline_misses']/n,buffer_peak_bytes=r['memory']['app_buffer_peak_bytes'],
        submissions_per_msg=counts['submissions']/n, notifications_per_msg=counts['notifications']/n,
        win32_calls_per_msg=counts['win32_calls']/n,migrations=m['count'],rollbacks=m['rollbacks'],
        migration_pause_us=m['pause_us_total'],controller_us=ctl['overhead_us_total'],decisions=ctl.get('decisions',0),
        controller_us_per_decision=ctl['overhead_us_total']/ctl['decisions'] if ctl.get('decisions') else None,
        feedback_us=ctl['feedback_us_total'],forecast_mae_msgs_s=f.get('mean_absolute_error_msgs_per_s') if f.get('errors') else None,
        forecast_coverage=f.get('coverage') if f.get('coverage_samples') else None)
    if any(v is not None and (not math.isfinite(v) or v<0) for v in row.values()):
        raise ValueError('invalid measured metric')
    return row

def summarize(rows):
    groups=defaultdict(dict)
    for variant,workload,size,seed,metric in rows:
        group=groups[variant,workload,size]
        if seed in group:raise ValueError('duplicate evaluation seed in group')
        group[seed]=metric
    summaries=[];comparisons=[]
    for (v,w,s),runs in sorted(groups.items()):
        for metric in next(iter(runs.values())):
            values=[r[metric] for r in runs.values() if r[metric] is not None]
            if values:summaries.append(dict(variant=v,workload=w,size=s,metric=metric,n=len(values),median=st.median(values),
                q1=quantile(values,.25),q3=quantile(values,.75)))
    for w,s in sorted({(w,s) for _,w,s in groups}):
        extra=[(variant,'jaco-x') for variant in sorted({key[0] for key in groups}) if variant.startswith('jaco-x-')]
        # Contention study: every variant@cpu / variant@memory against the same variant@none,
        # and the adaptive variants against the fixed reference under each load.
        names={key[0] for key in groups}
        loaded=[(v,v.split('@')[0]+'@none') for v in sorted(names) if '@' in v and not v.endswith('@none')]
        for kind in ('none','cpu','memory'):
            loaded+=[(m+'@'+kind,'fixed-calibrated@'+kind) for m in ('camo','jaco-x')]
        for treatment,base in PAIRS+extra+loaded:
            a=groups.get((treatment,w,s),{});b=groups.get((base,w,s),{})
            seeds=sorted(a.keys()&b.keys())
            if not seeds:continue
            diffs=[a[k]['p99_us']-b[k]['p99_us'] for k in seeds]
            low,high=paired_ci(diffs)
            comparisons.append(dict(treatment=treatment,baseline=base,workload=w,size=s,n=len(seeds),
                median_p99_delta_us=st.median(diffs),ci95_low=low,ci95_high=high))
    return summaries,comparisons

def write_csv(path,rows,fields):
    with path.open('w',encoding='utf-8',newline='') as f:
        writer=csv.DictWriter(f,fieldnames=fields);writer.writeheader();writer.writerows(rows)

def analyze(folder,out):
    exp=json.loads((folder/'experiment.json').read_text(encoding='utf-8'))
    if exp['schema']!='kernivex.experiment.v1' or not exp['plan']:raise ValueError('invalid experiment')
    rows=[];issues=[];checksums=defaultdict(set);valid=[]
    for idx,cell in enumerate(exp['plan'],1):
        path=folder/f'{idx:05d}.json'
        try:
            record=json.loads(path.read_text(encoding='utf-8'))
            if record['cell']!=cell or record['status']!='ok':raise ValueError(record.get('error','invalid run'))
            r=record['result'];a=cell['args'];verify(r,a)
            key=(a['workload'],a['size'],a['seed'],a['messages'])
            if r['capabilities']['windows_build']!=exp['windows_build'] or r['build']['compiler']!=exp['compiler']:
                raise ValueError('environment mismatch')
            entry=metrics(r);checksums[key].add(r['integrity']['checksum'])
            valid.append((idx,key,cell['variant'],entry))
        except (OSError,ValueError,TypeError,KeyError) as exc:
            issues.append(dict(index=idx,issue=str(exc)))
    detail=[]
    for idx,(w,s,seed,n),v,entry in valid:
        if len(checksums[w,s,seed,n])!=1:
            issues.append(dict(index=idx,issue='mismatched checksum in matched cell'));continue
        rows.append((v,w,s,seed,entry));detail.append(dict(variant=v,workload=w,size=s,seed=seed,**entry))
    groups,pairs=summarize(rows)
    report=dict(schema='kernivex.analysis.v1',profile=exp['profile'],complete=not issues,expected=len(exp['plan']),
                accepted=len(rows),issues=issues,interrupted_attempts=sorted(p.name for p in (folder/'interrupted').glob('*')),groups=groups,paired_p99=pairs,calibration_sha256=exp['calibration_sha256'],
                executable_sha256=exp['executable_sha256'],warmup=exp['warmup'],power_mode=exp['power_mode'])
    out.mkdir(parents=True,exist_ok=False)
    save(out/'summary.json',report)
    write_csv(out/'runs.csv',detail,list(detail[0]) if detail else ['variant','workload','size','seed'])
    write_csv(out/'groups.csv',groups,['variant','workload','size','metric','n','median','q1','q3'])
    write_csv(out/'paired_p99.csv',pairs,['treatment','baseline','workload','size','n','median_p99_delta_us','ci95_low','ci95_high'])
    lines=['# KERNIVEX benchmark results','',f"Profile **{exp['profile']}**. Accepted **{len(rows)}/{len(exp['plan'])}** runs.",
           f"Recorded power mode: {exp['power_mode']}.",exp['warmup'],'',
           'Paired P99 difference is treatment minus baseline in microseconds. Negative values favor the treatment.',
           'Intervals use 2000 deterministic paired-seed bootstrap samples. One-seed comparisons have no interval.','',
           '| Treatment | Baseline | Workload | Bytes | Pairs | Median difference (us) | 95% interval (us) |',
           '|---|---|---|---:|---:|---:|---|']
    for p in pairs:
        ci='—' if p['ci95_low'] is None else f"{p['ci95_low']:.2f} to {p['ci95_high']:.2f}"
        lines.append('| {treatment} | {baseline} | {workload} | {size} | {n} | {median_p99_delta_us:.2f} | '.format(**p)+ci+' |')
    if issues: lines+=['','Incomplete experiment. See summary.json for every excluded or missing run.']
    (out/'report.md').write_text('\n'.join(lines)+'\n',encoding='utf-8')
    print(f"Accepted {len(rows)}/{len(exp['plan'])}. Report: {out/'report.md'}")
    return 0 if not issues else 1

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--input',required=True,type=Path);p.add_argument('--output',required=True,type=Path)
    args=p.parse_args()
    try:sys.exit(analyze(args.input,args.output))
    except (OSError,ValueError,KeyError,TypeError) as exc:sys.exit(str(exc))
