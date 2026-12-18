"""Run a reproducible KERNIVEX experiment, one child process at a time."""
import argparse
import contextlib
import datetime as dt
import hashlib
import json
import math
import os
import platform
import random
import statistics
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PROFILES = json.loads((ROOT/'benchmarks/profiles/experiments.json').read_text())
MODEL_MODES = {'camo','independent','jaco','predictive','jaco-x'}

def save(path, data):
    tmp = path.with_suffix(path.suffix+'.tmp')
    tmp.write_text(json.dumps(data, indent=2, allow_nan=False)+'\n', encoding='utf-8')
    tmp.replace(path)

def fingerprint(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def select_fixed(raw, seeds):
    """One fixed configuration chosen before evaluation, using matched steady calibration runs."""
    panels = {}
    for r in raw:
        c = r['config']
        i = r['integrity']
        if (r['status']!='ok' or c['mode']!='fixed' or c['workload']!='steady'
                or c['seed'] not in seeds or not i['checksum_ok'] or i['received']!=c['messages']
                or any(i[k] for k in ('gaps','duplicates','reorders'))):
            raise ValueError('invalid calibration evidence')
        if c['exec']!='sync':
            continue
        key = (c['transport_start'],c['batch'],c['notify'] or 'kernel',c['max_wait_us'])
        cell = (c['size'],c['seed'])
        panel = panels.setdefault(key,{})
        if cell in panel: raise ValueError('duplicate calibration cell')
        value = r['latency_us']['p99']
        if not math.isfinite(value) or value<0: raise ValueError('invalid calibration P99')
        panel[cell] = value
    expected = {(size,seed) for size in (64,256,4096,16344) for seed in seeds}
    if not panels or any(set(p)!=expected for p in panels.values()):
        raise ValueError('incomplete matched calibration evidence')
    return min(panels,key=lambda k:(statistics.mean(panels[k].values()),k))

def plan(profile, repeats, fixed):
    cfg=PROFILES[profile]
    t,b,n,w=fixed
    variants=[('static-'+t,dict(mode='static',transport=t)) for t in ('pipe','socket','shm')]
    fixed_args=dict(mode='fixed',transport=t,batch=b,**{'max-wait-us':w})
    if t=='shm': fixed_args['notify']=n
    variants.append(('fixed-calibrated',fixed_args))
    variants.extend((mode,dict(mode=mode,transport='pipe')) for mode in
                    ['queue-adaptive','threshold-migration','drab','camo','independent','jaco','predictive','jaco-x'])
    if profile=='full':
        variants.extend(('fixed-iocp-'+t,dict(mode='fixed',transport=t,exec='iocp')) for t in ('pipe','socket'))
        variants.extend(('jaco-x-'+v,dict(mode='jaco-x',transport='pipe',ablation=v)) for v in ('no-notify','no-uncertainty'))
        for term in ('latency','calls','cpu','memory','deadline','migration','uncertainty'):
            for scale in ('half','double'):
                weight=term+'-'+scale
                variants.append(('jaco-x-'+weight,dict(mode='jaco-x',transport='pipe',weight=weight)))
    if cfg.get('kind')=='ablation':
        # Proposal section 18, component by component, repeated over every seed so variability is reported.
        # jaco-x-<name> variants are compared with jaco-x by the analyzer; fixed-calibrated is the common reference.
        keep={'fixed-calibrated'}
        variants=[v for v in variants if v[0] in keep]
        variants.append(('jaco-x',dict(mode='jaco-x',transport='pipe')))
        variants.extend(('jaco-x-'+v,dict(mode='jaco-x',transport='pipe',ablation=v))
                        for v in ('no-prediction','no-uncertainty','no-notify','no-migration','no-hysteresis'))
    elif cfg.get('kind')=='contention':
        # Proposal section 16: the same variants with no, CPU and memory contention (separate helper process).
        base={'static-pipe','static-socket','static-shm','fixed-calibrated'}
        chosen=[v for v in variants if v[0] in base]
        chosen.extend((m,dict(mode=m,transport='pipe')) for m in ('camo','jaco-x'))
        variants=[(name+'@'+kind,dict(options,contention=kind)) for kind in ('none','cpu','memory') for name,options in chosen]
    cells=[]
    rng=random.Random(32318)
    for seed in range(1,repeats+1):
        block=[]
        for workload in cfg['workloads']:
            for size in cfg['sizes']:
                for variant,options in variants:
                    if options['mode'] in MODEL_MODES|{'threshold-migration','drab'}:
                        options=dict(options,batch=16,**{'max-wait-us':500})
                    block.append(dict(variant=variant, args=dict(options, workload=workload,size=size,seed=seed,
                                       messages=cfg['messages'], **{'deadline-us':5000})))
        rng.shuffle(block)
        cells.extend(block)
    return cells

def verify(r,args):
    i=r['integrity']
    if r['schema']!='kernivex.bench.v1' or r['status']!='ok' or not i['checksum_ok']:
        raise ValueError('benchmark status/integrity error')
    if any(i[k] for k in ('gaps','duplicates','reorders')) or i['received']!=args['messages'] or r['latency_us']['samples']!=i['received']:
        raise ValueError('count/order mismatch')
    for k,v in args.items():
        if k in ('ablation','weight'): actual=r['joint_policy'][k]
        elif k=='contention': actual=r['contention']['kind']
        else: actual=r['config'][{'transport':'transport_start'}.get(k,k.replace('-','_'))]
        if actual!=v: raise ValueError(f'configuration mismatch for {k}')
    if args['mode'] in MODEL_MODES and not r['config']['calibration_provided']:
        raise ValueError('calibration was not active')
    if args['mode']=='jaco-x' and r['camo']['model']!='jaco-x-m17':
        raise ValueError('unexpected runtime model')
    if not isinstance(i['checksum'],str) or not i['checksum'].isdigit(): raise ValueError('invalid checksum')

def run_stage(exe,cal,args,folder):
    cmd=[str(exe)]
    for k,v in args.items():cmd.extend(('--'+k,str(v)))
    if args['mode'] in MODEL_MODES:cmd.extend(('--calibration',str(cal)))
    cmd.append('--json')
    # Slow-consumer/full needs a generous native timeout for laptop scheduling.
    cmd.extend(('--timeout-s','1800'))
    proc=subprocess.run(cmd,capture_output=True,text=True,encoding='utf-8',timeout=1810)
    folder.with_suffix('.stdout').write_text(proc.stdout,encoding='utf-8')
    folder.with_suffix('.stderr').write_text(proc.stderr,encoding='utf-8')
    if proc.returncode:raise ValueError(f'native exit {proc.returncode}')
    r=json.loads(proc.stdout)
    verify(r,args)
    return r

@contextlib.contextmanager
def session_lock(folder):
    # OS releases this advisory lock when the process exits, including Ctrl+C.
    with (folder/'.runner.lock').open('a+b') as handle:
        if handle.tell()==0:
            handle.write(b'0');handle.flush()
        handle.seek(0)
        if os.name=='nt':
            import msvcrt
            msvcrt.locking(handle.fileno(),msvcrt.LK_NBLCK,1)
        else:
            import fcntl
            fcntl.flock(handle,fcntl.LOCK_EX|fcntl.LOCK_NB)
        yield

def execute(a):
    exe=Path(a.bench).resolve(strict=True)
    cal=Path(a.calibration).resolve(strict=True)
    raw=cal.with_suffix('.runs.jsonl')
    table=json.loads(cal.read_text(encoding='utf-8-sig'))
    seeds=table['seeds']
    if not seeds or any(not 1000<=s<=1999 for s in seeds):raise ValueError('invalid calibration seeds')
    fixed=select_fixed([json.loads(line) for line in raw.read_text(encoding='utf-8-sig').splitlines() if line.strip()],seeds)
    repeats=a.repeats if a.repeats is not None else PROFILES[a.profile]['repeats']
    if not 1<=repeats<=999: raise ValueError('repeats must be 1..999')
    cells=plan(a.profile,repeats,fixed)
    folder=Path(a.output or ROOT/'results/raw'/dt.datetime.now().strftime('%Y%m%d-%H%M%S-%f')).resolve()
    print(f'{a.profile}: {len(cells)} measured runs + {len(cells)} separate warm-up runs',flush=True)
    if a.plan_only:return 0
    folder.mkdir(parents=True,exist_ok=a.resume)
    experiment=dict(schema='kernivex.experiment.v1',profile=a.profile,repeats=repeats,plan=cells,
        fixed_reference=fixed,executable_sha256=fingerprint(exe),consumer_sha256=fingerprint(exe.with_name('kernivex_consumer.exe')),
        calibration_sha256=fingerprint(cal),calibration_raw_sha256=fingerprint(raw),compiler=table['compiler'],
        windows_build=table['windows_build'],logical_processors=table['logical_processors'],cpu=platform.processor(),
        power_mode=a.power_mode,platform=platform.platform(),python=sys.version.split()[0],
        selection='minimum mean sync P99 across matched steady calibration sizes/seeds',
        warmup='separate 10% process run; measured controller starts cold')
    with session_lock(folder):
        manifest=folder/'experiment.json'
        if manifest.exists():
            if json.loads(manifest.read_text())!=json.loads(json.dumps(experiment)):
                raise ValueError('resume settings, environment or inputs differ')
        else:save(manifest,experiment)
        for idx,cell in enumerate(cells,1):
            dest=folder/f'{idx:05d}.json'
            if dest.exists():
                record=json.loads(dest.read_text())
                if record['cell']!=cell or record['status']!='ok':raise ValueError(f'review existing failed or mismatched result {dest}')
                verify(record['result'],cell['args'])
                continue
            # An interruption leaves its marker and output for explicit review.
            marker=dest.with_suffix('.started')
            if marker.exists() and a.resume and getattr(a,'retry_interrupted',False):
                archive=folder/'interrupted'/f"{idx:05d}-{dt.datetime.now():%Y%m%d-%H%M%S-%f}"
                archive.mkdir(parents=True)
                for old in list(folder.glob(f'{idx:05d}-*'))+[marker]:
                    old.rename(archive/old.name)
                print(f'Explicit retry of interrupted cell {idx}. Previous evidence: {archive}',flush=True)
            with marker.open('x') as f:f.write(str(dt.datetime.now().astimezone()))
            stage='warmup'
            try:
                args=cell['args']
                run_stage(exe,cal,dict(args,messages=max(1,args['messages']//10)),folder/f'{idx:05d}-warm')
                stage='measurement'
                r=run_stage(exe,cal,args,folder/f'{idx:05d}-measure')
                save(dest,dict(status='ok',cell=cell,result=r))
            except (ValueError,OSError,KeyError,TypeError,subprocess.SubprocessError) as exc:
                save(dest,dict(status='failed',cell=cell,stage=stage,error=str(exc)))
                raise
            marker.unlink()
            print(f'[{idx}/{len(cells)}] {cell["variant"]} {args["workload"]} seed={args["seed"]}',flush=True)
    print(f'Raw evidence: {folder}')
    return 0

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--profile',choices=PROFILES,default='smoke')
    p.add_argument('--bench',default=ROOT/'build-m09/kernivex_bench.exe')
    p.add_argument('--calibration',default=ROOT/'benchmarks/calibration/default.json')
    p.add_argument('--repeats',type=int)
    p.add_argument('--output')
    p.add_argument('--resume',action='store_true')
    p.add_argument('--retry-interrupted',action='store_true',help='with --resume, preserve a partial stage and explicitly retry it')
    p.add_argument('--plan-only',action='store_true')
    p.add_argument('--power-mode',default='unrecorded')
    try:return execute(p.parse_args())
    except (OSError,ValueError,KeyError,TypeError,subprocess.SubprocessError) as exc:
        print(f'Experiment stopped: {exc}',file=sys.stderr);return 1
if __name__=='__main__':sys.exit(main())
