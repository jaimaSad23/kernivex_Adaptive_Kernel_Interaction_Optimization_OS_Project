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
import run_demo_comparison as dc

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
        camo=dict(model='jaco-x-m17'),
        contention=dict(kind=args.get('contention','none')),
        joint_policy=dict(ablation=args.get('ablation','none'),weight=args.get('weight','default')))

class ExperimentTests(unittest.TestCase):
    def test_plan(self):
        fixed=('pipe',16,'kernel',500)
        for profile,count in [('smoke',24),('standard',720),('full',3600),('ablation',420),('contention',270)]:
            repeats=rb.PROFILES[profile]['repeats']
            plan=rb.plan(profile,repeats,fixed)
            self.assertEqual(len(plan),count)
            self.assertEqual(plan,rb.plan(profile,repeats,fixed))
            self.assertEqual(len({(c['variant'],c['args']['workload'],c['args']['size'],c['args']['seed']) for c in plan}),count)

    def test_stage_b_profiles_are_verifiable(self):
        fixed=('pipe',16,'kernel',500)
        plan=rb.plan('ablation',5,fixed)
        self.assertEqual({c['variant'] for c in plan},{'fixed-calibrated','jaco-x','jaco-x-no-prediction','jaco-x-no-uncertainty',
            'jaco-x-no-notify','jaco-x-no-migration','jaco-x-no-hysteresis'})
        plan+=rb.plan('contention',5,fixed)
        for cell in plan:
            rb.verify(observation(cell['args']),cell['args'])
        kinds={(c['variant'].split('@')[1],c['args']['contention']) for c in rb.plan('contention',5,fixed)}
        self.assertEqual(kinds,{('none','none'),('cpu','cpu'),('memory','memory')})
        # A mismatched contention kind in the native record must be rejected.
        cell=next(c for c in plan if c['args'].get('contention')=='cpu')
        bad=observation(cell['args']);bad['contention']['kind']='none'
        self.assertRaises(ValueError,rb.verify,bad,cell['args'])

    def test_contention_and_overhead_metrics(self):
        def row(p99,decisions):
            return dict(p99_us=p99,controller_us_per_decision=None if not decisions else 2.0)
        rows=[(v,'steady',256,i,row(i+d,3)) for v,d in [('jaco-x@none',3),('jaco-x@cpu',9),('fixed-calibrated@cpu',4),('jaco-x-no-migration',5),('jaco-x',3)] for i in (1,2,3)]
        s,p=ar.summarize(rows)
        pairs={(c['treatment'],c['baseline']):c['median_p99_delta_us'] for c in p}
        self.assertEqual(pairs[('jaco-x@cpu','jaco-x@none')],6)
        self.assertEqual(pairs[('jaco-x@cpu','fixed-calibrated@cpu')],5)
        self.assertEqual(pairs[('jaco-x-no-migration','jaco-x')],2)
        r=observation(dict(mode='jaco-x',transport='pipe',messages=10,workload='steady',size=256,seed=1))
        r['controller']=dict(overhead_us_total=30,feedback_us_total=0,decisions=6)
        self.assertEqual(ar.metrics(r)['controller_us_per_decision'],5)
        r['controller']['decisions']=0
        self.assertIsNone(ar.metrics(r)['controller_us_per_decision'])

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

def demo_result(args,elapsed_ms,p99,seed_tag='A'):
    n=args['generate-lines']
    return dict(schema='kernivex.demo.v1',status='ok',checksum_ok=True,summary_match=True,mode=args['mode'],transport=args['transport'],
        lines=n,bytes=n*80,checksum='99'+seed_tag,severity=dict(DEBUG=1,INFO=n-3,WARN=1,ERROR=1,unknown=0),
        top_status_codes=[dict(code=200,count=n)],unknown_status=0,logged_latency_us=dict(samples=n,mean=1.5,max=9),
        ipc_latency_us=dict(p50=1,p95=2,p99=p99,max=p99,samples=n),elapsed_ns=int(elapsed_ms*1e6),throughput_lines_per_s=n*1000/elapsed_ms,
        controller=dict(decisions=4),migration=dict(count=0))

class DemoComparisonTests(unittest.TestCase):
    FIXED=('pipe',16,'kernel',500)
    def records(self,fast='jaco-x'):
        cells=dc.plan_demo(self.FIXED,3,10000)
        out=[]
        for cell in cells:
            ms=100.0+cell['args']['seed']
            if cell['variant']==fast:ms=50.0+cell['args']['seed']
            out.append(dict(cell=cell,result=demo_result(cell['args'],ms,ms*2)))
        return out
    def test_plan(self):
        cells=dc.plan_demo(self.FIXED,5,200000)
        self.assertEqual(len(cells),5*8)
        self.assertEqual({c['variant'] for c in cells},{'static-pipe','static-socket','static-shm','fixed-calibrated','drab','camo','independent','jaco-x'})
        for seed in range(1,6):
            self.assertEqual(len([c for c in cells if c['args']['seed']==seed]),8)
        self.assertEqual({c['args']['generate-lines'] for c in cells},{200000})
    def test_verify_rejects_bad_runs(self):
        args=dc.plan_demo(self.FIXED,1,1000)[0]['args']
        dc.verify_demo(demo_result(args,10,5),args)
        for key,value in (('summary_match',False),('checksum_ok',False),('lines',999),('mode','other')):
            bad=demo_result(args,10,5);bad[key]=value
            self.assertRaises(ValueError,dc.verify_demo,bad,args)
    def test_equivalence_detects_different_application_result(self):
        recs=self.records()
        dc.check_equivalence(recs)
        recs[3]['result']['severity']['ERROR']=7
        self.assertRaises(ValueError,dc.check_equivalence,recs)
    def test_summary_verdicts(self):
        s=dc.summarize_demo(self.records('jaco-x'))
        self.assertEqual(s['variants']['jaco-x']['runs'],3)
        row=next(c for c in s['comparisons'] if c['treatment']=='jaco-x' and c['baseline']=='static-pipe')
        self.assertEqual(row['elapsed_s']['verdict'],'better')
        self.assertLess(row['elapsed_s']['median_ratio'],1)
        slow=dc.summarize_demo(self.records('static-pipe'))
        row=next(c for c in slow['comparisons'] if c['treatment']=='jaco-x' and c['baseline']=='static-pipe')
        self.assertEqual(row['elapsed_s']['verdict'],'worse')
        same=dc.summarize_demo(self.records('none'))
        row=next(c for c in same['comparisons'] if c['treatment']=='camo' and c['baseline']=='fixed-calibrated')
        self.assertIn(row['elapsed_s']['verdict'],('inconclusive','better','worse'))
        self.assertIn('RQ5',dc.report(s))

if __name__=='__main__':unittest.main()
