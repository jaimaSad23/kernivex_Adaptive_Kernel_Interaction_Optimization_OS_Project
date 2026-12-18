import contextlib
import io
import json
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

import analyze_results as ar
import run_benchmarks as rb

def observation(args):
    n=args['messages'];v=args['mode']
    c={k.replace('-','_'):value for k,value in args.items()}
    c.update(transport_start=args['transport'],deadline_us=5000,calibration_provided=v in rb.MODEL_MODES)
    return dict(schema='kernivex.bench.v1',status='ok',config=c,
        integrity=dict(received=n,gaps=0,reorders=0,duplicates=0,checksum_ok=True,checksum='123'),
        latency_us=dict(p50=1,p95=2,p99=3,max=4,samples=n),throughput_msgs_per_s=20000,
        cpu_ms=dict(producer=1,consumer=2),deadline_misses=0,memory=dict(app_buffer_peak_bytes=100),
        counts=dict(submissions=n,notifications=0,win32_calls=n),migration=dict(count=0,rollbacks=0,pause_us_total=0),
        controller=dict(overhead_us_total=0,feedback_us_total=0),build=dict(compiler='test'),capabilities=dict(windows_build='test'),
        camo=dict(model='jaco-x-m17'))

class ExperimentTests(unittest.TestCase):
    def test_plan(self):
        fixed=('pipe',16,'kernel',500)
        for profile,count in [('smoke',24),('standard',720),('full',3600)]:
            repeats=rb.PROFILES[profile]['repeats']
            plan=rb.plan(profile,repeats,fixed)
            self.assertEqual(len(plan),count)
            self.assertEqual(plan,rb.plan(profile,repeats,fixed))
            self.assertEqual(len({(c['variant'],c['args']['workload'],c['args']['size'],c['args']['seed']) for c in plan}),count)

    def test_paired(self):
        rows=[(v,'steady',256,i,dict(p99_us=i+d)) for v,d in [('jaco',3),('independent',8)] for i in (1,2,3)]
        s,p=ar.summarize(rows)
        self.assertEqual((p[0]['median_p99_delta_us'],p[0]['ci95_low'],p[0]['ci95_high']),(-5,-5,-5))
        self.assertRaises(ValueError,ar.summarize,rows+rows[:1])
        self.assertEqual(ar.paired_ci([3]),(None,None))

    def test_file_pipeline(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);exe=root/'kernivex_bench.exe';exe.touch();(root/'kernivex_consumer.exe').touch()
            cal=root/'default.json';rb.save(cal,dict(seeds=[1000],compiler='test',windows_build='test',logical_processors=8))
            raw=[]
            for size in rb.PROFILES['standard']['sizes']+[64,16344]:
                c=dict(mode='fixed',transport_start='pipe',batch=16,notify=None,max_wait_us=500,exec='sync',workload='steady',messages=1000,seed=1000,size=size)
                raw.append(dict(config=c,status='ok',integrity=dict(checksum_ok=True,received=1000,gaps=0,reorders=0,duplicates=0),latency_us=dict(p99=3)))
            cal.with_suffix('.runs.jsonl').write_text('\n'.join(map(json.dumps,raw)))
            a=SimpleNamespace(bench=exe,calibration=cal,profile='smoke',repeats=1,output=root/'raw',plan_only=False,power_mode='test',resume=False)
            with patch.object(rb,'run_stage',side_effect=lambda exe,cal,args,folder:observation(args)) as native,contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(rb.execute(a),0);self.assertEqual(native.call_count,48)
                a.resume=True
                self.assertEqual(rb.execute(a),0);self.assertEqual(native.call_count,48)
                self.assertEqual(ar.analyze(a.output,root/'curated'),0)
                evidence=a.output/'00001.json';bad=json.loads(evidence.read_text());bad['result']['integrity']['checksum']='456'
                rb.save(evidence,bad);self.assertEqual(ar.analyze(a.output,root/'incomplete'),1)
                self.assertFalse(json.loads((root/'incomplete/summary.json').read_text())['complete'])
                evidence.unlink()
                with patch.object(rb,'run_stage',side_effect=ValueError('test failure')):
                    self.assertRaises(ValueError,rb.execute,a)
                self.assertEqual(json.loads(evidence.read_text())['stage'],'warmup')
                self.assertRaises(ValueError,rb.execute,a)

if __name__=='__main__':unittest.main()
