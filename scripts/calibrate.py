"""M15 native calibration. Standard library only; no generated coefficients on failure."""
import argparse
import json
import math
import os
from pathlib import Path
import statistics
import subprocess
import sys
import tempfile

SIZES = (64, 256, 4096, 16344)
CONFIGS = [(t, e, "kernel") for t in ("pipe", "socket") for e in ("sync", "iocp")] + [
    ("shm", "sync", n) for n in ("per-message", "per-batch", "sleep-flag", "grouped")
]

def fit(points):
    """Nonnegative least squares, intercept + slope*payload_bytes_per_flush."""
    xs, ys = zip(*points)
    mx, my = statistics.mean(xs), statistics.mean(ys)
    var = sum((x-mx)**2 for x in xs)
    # No leverage: identify only a constant, never invent a slope.
    slope = sum((x-mx)*(y-my) for x, y in points)/var if var else 0.0
    a = my-slope*mx
    choices = [(my, 0.0), (0.0, sum(x*y for x, y in points)/sum(x*x for x in xs))]
    if a >= 0 and slope >= 0:
        choices.append((a, slope))
    a, c = min(choices, key=lambda ac: sum((y-ac[0]-ac[1]*x)**2 for x, y in points))
    if not math.isfinite(a+c) or a+c <= 0:
        raise ValueError("no positive service measurement")
    return a, c

def validate(r, t, e, n, size, batch, seed, messages):
    c, i, b = r["config"], r["integrity"], r["batching"]
    expected = dict(mode="fixed", transport_start=t, exec=e, notify=None if n=="kernel" else n,
                    size=size, batch=batch, seed=seed, messages=messages, workload="steady",
                    max_wait_us=500, deadline_us=0)
    if (r["schema"]!="kernivex.bench.v1" or r["status"]!="ok" or
        any(c.get(k)!=v for k,v in expected.items()) or
        i["received"]!=messages or i["checksum_ok"] is not True or
        any(i[k] != 0 for k in ("gaps","duplicates","reorders")) or
        r["payload_bytes"] != size*messages or not 1 <= b["batches"] <= messages or
        b["send_wall_ns"] <= 0 or r["latency_us"]["samples"]!=messages):
        raise ValueError("native run did not meet calibration contract")
    build, caps = r["build"], r["capabilities"]
    version = tuple(int(x) for x in build["version"].split("."))
    if version < (0,15,0) or caps["windows_build"]=="unknown" or caps["logical_processors"]<1:
        raise ValueError("M15+ native build and known system metadata required")
    for v in (r["cpu_ms"]["producer"], r["cpu_ms"]["consumer"], r["counts"]["win32_calls"],
              r["counts"]["notifications"], r["memory"]["app_buffer_peak_bytes"], r["latency_us"]["p99"],
              r["throughput_msgs_per_s"]):
        if not isinstance(v,(int,float)) or not math.isfinite(v) or v < 0:
            raise ValueError("non-finite/negative metric")
    return {k:v for k,v in (("windows_build", caps["windows_build"]),
                            ("compiler",build["compiler"]),("build_type",build["build_type"]),
                            ("logical_processors",caps["logical_processors"]))}

def summarize(t,e,n,size,runs):
    def median(fn): return statistics.median(fn(r) for r in runs)
    def batches(r): return r["batching"]["batches"]
    def count(r): return r["integrity"]["received"]
    a,c=fit([(r["payload_bytes"]/batches(r),r["batching"]["send_wall_ns"]/1000/batches(r)) for r in runs])
    return dict(transport=t,exec=e,notify=n,size=size,fixed_us=a,byte_us=c,
        cpu_us_per_message=median(lambda r:1000*(r["cpu_ms"]["producer"]+r["cpu_ms"]["consumer"])/count(r)),
        calls_per_flush=median(lambda r:r["counts"]["win32_calls"]/batches(r)),
        notifications_per_flush=median(lambda r:r["counts"]["notifications"]/batches(r)),
        memory_bytes=max(r["memory"]["app_buffer_peak_bytes"] for r in runs),
        p99_us=median(lambda r:r["latency_us"]["p99"]),
        reference_batch=median(lambda r:count(r)/batches(r)),
        measured_rate=median(lambda r:r["throughput_msgs_per_s"]),samples=len(runs))

def write_atomic(path, content):
    path.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.NamedTemporaryFile(mode="w",encoding="utf-8",dir=path.parent,delete=False) as f:
        temp=Path(f.name)
        try:
            f.write(content)
        except BaseException:
            f.close();temp.unlink(missing_ok=True);raise
    try: os.replace(temp,path)
    finally: temp.unlink(missing_ok=True)

def calibrate(args):
    exe=Path(args.bench).resolve(strict=True)
    profiles, raw, metadata = [], [], None
    total=len(CONFIGS)*len(SIZES)*2*len(args.seeds)
    for t,e,n in CONFIGS:
        for size in SIZES:
            runs=[]
            for seed in args.seeds:
                for batch in (1,16):
                    cmd=[str(exe),"--mode","fixed","--transport",t,"--exec",e,"--size",str(size),
                         "--batch",str(batch),"--max-wait-us","500","--workload","steady",
                         "--seed",str(seed),"--messages",str(args.messages),"--deadline-us","0","--json"]
                    if t=="shm": cmd.extend(("--notify",n))
                    p=subprocess.run(cmd,capture_output=True,encoding="utf-8",timeout=135)
                    if p.returncode: raise ValueError(f"native run failed ({p.returncode}): {p.stderr} {p.stdout}")
                    r=json.loads(p.stdout)
                    m=validate(r,t,e,n,size,batch,seed,args.messages)
                    if metadata is None: metadata=m
                    if m!=metadata: raise ValueError("calibration environment changed between runs")
                    runs.append(r);raw.append(r)
                    print(f"[{len(raw)}/{total}] {t}/{e}/{n} {size} B batch={batch} seed={seed}",flush=True)
            profiles.append(summarize(t,e,n,size,runs))
    output=Path(args.output)
    raw_path=output.with_suffix(".runs.jsonl")
    write_atomic(raw_path,"".join(json.dumps(r,separators=(",",":"),allow_nan=False)+"\n" for r in raw))
    table=dict(schema="kernivex.calibration.v1",**metadata,seeds=args.seeds,profiles=profiles)
    write_atomic(output,json.dumps(table,indent=2,allow_nan=False)+"\n")
    print(f"Calibration saved: {output} ({len(profiles)} profiles, {len(raw)} native runs); evidence: {raw_path}")

def self_test():
    a,c=fit([(64,5.64),(1024,15.24),(4096,45.96)])
    assert math.isclose(a,5,abs_tol=1e-10) and math.isclose(c,.01,abs_tol=1e-10)
    assert fit([(1,10),(2,5)])==(7.5,0)
    assert fit([(10,2),(10,4)])==(3,0)
    a,c=fit([(1,1),(2,10)])
    assert a==0 and c>0
    try: fit([(1,0),(2,0)])
    except ValueError: pass
    else: raise AssertionError("zero model accepted")
    print("M15 calibration fit self-test passed")

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--bench",default="build-m09/kernivex_bench.exe")
    p.add_argument("--output",default="benchmarks/calibration/default.json")
    p.add_argument("--messages",type=int,default=6000)
    p.add_argument("--seeds",type=int,nargs="+",default=[1000])
    p.add_argument("--self-test",action="store_true")
    a=p.parse_args()
    if a.self_test: self_test();return 0
    if not 1000<=a.messages<=1000000 or not 1<=len(a.seeds)<=20 or len(set(a.seeds))!=len(a.seeds) or any(not 1000<=s<=1999 for s in a.seeds):
        p.error("messages 1000..1000000; 1..20 unique calibration seeds in 1000..1999")
    try: calibrate(a)
    except (OSError,ValueError,KeyError,TypeError,subprocess.SubprocessError) as exc:
        print(f"Calibration failed; no new model published: {exc}",file=sys.stderr);return 1
    return 0
if __name__=="__main__":
    sys.exit(main())
