import json
import tempfile
import unittest
from pathlib import Path
import threading
from app import create_app
import runner
from runner import RunManager, RequestError, parse_request, build_command

class DashboardTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)/"curated"
        self.root.mkdir()
        folder = self.root/"M18-standard-test"
        folder.mkdir()
        self.summary = {"schema":"kernivex.analysis.v1","profile":"standard","complete":True,
                        "accepted":720,"expected":720,"groups":[{"variant":"jaco-x","workload":"alternating",
                        "size":256,"metric":"p99_us","median":123,"q1":100,"q3":150,"n":5}],
                        "paired_p99":[]}
        (folder/"summary.json").write_text(json.dumps(self.summary),encoding="utf-8")
        self.client = create_app(self.root).test_client()

    def tearDown(self):
        self.temp.cleanup()

    def test_pages(self):
        for path in ("/","/static/kx.js","/static/style.css"):
            with self.client.get(path) as res:
                self.assertEqual(res.status_code,200)
                self.assertIn("default-src 'self'",res.headers["Content-Security-Policy"])
        self.assertEqual(self.client.get("/api/results").json[0]["accepted"],720)
        self.assertEqual(self.client.get("/api/results/M18-standard-test").json,self.summary)

    def test_read_only(self):
        self.assertEqual(self.client.post("/api/results").status_code,405)
        for path in ("/api/results/..","/api/results/../outside","/api/results/missing","/api/results/%5C.."):
            self.assertEqual(self.client.get(path).status_code,404)
        (self.root/"invalid").mkdir()
        (self.root/"invalid"/"summary.json").write_text('{"schema":"wrong"}')
        self.assertEqual(len(self.client.get("/api/results").json),1)

BENCH_JSON=json.dumps(dict(schema="kernivex.bench.v1",status="ok",latency_us=dict(p50=10,p95=20,p99=30,max=40),
    throughput_msgs_per_s=1234.5,elapsed_s=1.5,integrity=dict(received=5000,checksum_ok=True),counts=dict(submissions=300,win32_calls=900),
    migration=dict(count=2),contention=dict(kind="cpu")))
HEADERS={"X-Kernivex-Request":"1"}

SCRIPTS = ("kx.js", "charts.js", "views_results.js", "views_live.js", "boot.js")

class StaticScriptTests(unittest.TestCase):
    def setUp(self):
        self.static = Path(__file__).parent / "static"

    def test_every_script_is_referenced_in_order_and_has_its_own_scope(self):
        # Classic scripts share ONE global scope: a top-level "const $" in two files stops the second one
        # (that once left every drop-down empty). Each file must therefore live inside its own function.
        page = (self.static / "index.html").read_text(encoding="utf-8")
        positions = [page.index("/static/" + name) for name in SCRIPTS]
        self.assertEqual(positions, sorted(positions))
        self.assertEqual(sorted(p.name for p in self.static.glob("*.js")), sorted(SCRIPTS))
        for name in SCRIPTS:
            code = (self.static / name).read_text(encoding="utf-8").strip()
            self.assertIn("(()=>{", code[:20], name + " must run inside its own function scope")
            self.assertTrue(code.endswith("})();"), name + " must close its function scope")

    def test_page_obeys_content_security_policy(self):
        page = (self.static / "index.html").read_text(encoding="utf-8")
        self.assertNotIn("style=", page)
        self.assertNotIn("<style", page)
        self.assertNotIn("http://", page.replace("http://www.w3.org", ""))
        for name in SCRIPTS:
            code = (self.static / name).read_text(encoding="utf-8")
            self.assertNotIn("innerHTML", code, name)
            self.assertNotIn("insertAdjacentHTML", code, name)
            self.assertNotIn("eval(", code, name)
            self.assertNotIn('setAttribute("style"', code, name)

    def test_lab_lists_match_the_runner_whitelist(self):
        code = (self.static / "views_live.js").read_text(encoding="utf-8")
        for group in (runner.MODES, runner.TRANSPORTS, runner.WORKLOADS, runner.CONTENTION):
            for value in group:
                self.assertIn('"' + value + '"', code)
        for value in runner.ABLATIONS:
            if value != "no-depth":  # refused by the runner (needs file input), so not offered
                self.assertIn('"' + value + '"', code)
        for name, (low, high, default) in runner.INTEGERS.items():
            self.assertIn(f"{name}: [{low}, {high}, {default}]", code)

class NestedResultTests(unittest.TestCase):
    """Stage D2 layout: curated/<run>/<profile>/summary.json and curated/<run>/RQ5-demo/summary.json."""
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name) / "curated"
        base = {"schema": "kernivex.analysis.v1", "complete": True, "expected": 4, "accepted": 4,
                "groups": [], "paired_p99": []}
        for profile in ("standard", "ablation"):
            folder = self.root / "D2-20260101-000000" / profile
            folder.mkdir(parents=True)
            (folder / "summary.json").write_text(json.dumps({**base, "profile": profile}), encoding="utf-8")
        demo = self.root / "D2-20260101-000000" / "RQ5-demo"
        demo.mkdir()
        self.demo = {"schema": "kernivex.demo_comparison.v1", "seeds": [1, 2], "variants": {"jaco-x": {"elapsed_s": 1.0, "p99_us": 2.0, "lines_per_s": 3.0, "runs": 2}},
                     "comparisons": [], "note": "n"}
        (demo / "summary.json").write_text(json.dumps(self.demo), encoding="utf-8")
        evidence = self.root / "evidence"
        evidence.mkdir()
        (evidence / "M19-etw-report.json").write_text(json.dumps({"schema": "kernivex.etw.v1", "status": "blocked", "stage": "StartTrace", "win32_code": 5, "pid": 4242, "tid": 99}), encoding="utf-8-sig")
        (evidence / "M01_capabilities.json").write_text(json.dumps({"schema": "kernivex.capabilities.v1",
            "system": {"windows_build": "1", "logical_processors": 8, "total_physical_memory_bytes": 1, "elevated": False, "process_id": 4242, "computer_name": "SECRET-PC"},
            "summary": {"core_total": 1}, "probes": [{"id": "iocp", "title": "IOCP", "optional": False, "status": "supported", "detail": "C:\\Users\\someone\\x", "win32_error": 0}]}), encoding="utf-8-sig")
        self.client = create_app(self.root).test_client()

    def tearDown(self):
        self.temp.cleanup()

    def test_lists_profiles_of_one_run(self):
        entries = self.client.get("/api/results").json
        self.assertEqual(sorted(e["name"] for e in entries), ["D2-20260101-000000/ablation", "D2-20260101-000000/standard"])
        self.assertTrue(all(e["group"] == "D2-20260101-000000" for e in entries))
        self.assertEqual(self.client.get("/api/results/D2-20260101-000000/standard").json["profile"], "standard")

    def test_demo_summary_is_listed_and_served(self):
        self.assertEqual(self.client.get("/api/demos").json[0]["name"], "D2-20260101-000000/RQ5-demo")
        self.assertEqual(self.client.get("/api/demos/D2-20260101-000000/RQ5-demo").json, self.demo)
        # a demo summary is not an analysis summary and vice versa
        self.assertEqual(self.client.get("/api/results/D2-20260101-000000/RQ5-demo").status_code, 404)
        self.assertEqual(self.client.get("/api/demos/D2-20260101-000000/standard").status_code, 404)

    def test_bad_names_are_rejected(self):
        for name in ("a/b/c", "D2-20260101-000000/..", "../curated/D2-20260101-000000/standard", "D2-20260101-000000//standard", ".hidden/x", "evidence/M19-etw-report.json"):
            self.assertEqual(self.client.get("/api/results/" + name).status_code, 404, name)

    def test_platform_whitelists_fields(self):
        body = self.client.get("/api/platform").json
        self.assertEqual(body["etw"], {"status": "blocked", "stage": "StartTrace", "win32_code": 5})
        text = json.dumps(body)
        for secret in ("4242", "SECRET-PC", "someone", "process_id", "detail"):
            self.assertNotIn(secret, text)
        self.assertEqual(body["capabilities"]["probes"], [{"id": "iocp", "title": "IOCP", "optional": False, "status": "supported"}])
        self.assertEqual(body["capabilities"]["system"]["logical_processors"], 8)

    def test_platform_without_evidence(self):
        empty = Path(self.temp.name) / "empty"
        empty.mkdir()
        self.assertEqual(create_app(empty).test_client().get("/api/platform").json, {"capabilities": None, "etw": None})

class SummaryTests(unittest.TestCase):
    def test_bench_summary_carries_resources_communication_and_decisions(self):
        full = json.dumps(dict(status="ok", latency_us=dict(p50=1, p95=2, p99=3, max=4), throughput_msgs_per_s=10.0, elapsed_s=2.0,
            integrity=dict(received=1000, checksum_ok=True), counts=dict(submissions=100, notifications=50, win32_calls=300),
            cpu_ms=dict(producer=10, consumer=20), memory=dict(app_buffer_peak_bytes=4096), deadline_misses=1, batching=dict(mean_batch_messages=10.0),
            migration=dict(count=2, rollbacks=1, pause_us_total=5.5, transport_end="shm"), controller=dict(decisions=7, overhead_us_total=9.0, final_batch=8, final_wait_us=100, deadline_guard_flushes=0),
            contention=dict(kind="none"), pid=1234, secret="x" * 50))
        out = runner.summarize_output("bench", full)
        self.assertEqual((out["submissions_per_msg"], out["notifications_per_msg"], out["win32_calls_per_msg"]), (0.1, 0.05, 0.3))
        self.assertEqual((out["cpu_ms"], out["buffer_peak_bytes"], out["decisions"], out["rollbacks"], out["transport_end"]), (30, 4096, 7, 1, "shm"))
        self.assertNotIn("pid", out)
        self.assertNotIn("secret", out)

    def test_missing_sections_become_null_not_errors(self):
        out = runner.summarize_output("bench", json.dumps(dict(status="ok", latency_us=dict(p50=1, p95=2, p99=3, max=4), integrity=dict(received=0, checksum_ok=True))))
        self.assertIsNone(out["submissions_per_msg"])
        self.assertIsNone(out["decisions"])

class RunTests(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory()
        self.root=Path(self.temp.name)
        for folder,name in (("build","kernivex_bench.exe"),("build","kernivex_demo.exe")):
            (self.root/folder).mkdir(exist_ok=True);(self.root/folder/name).write_bytes(b"")
        (self.root/"benchmarks"/"calibration").mkdir(parents=True);(self.root/"benchmarks"/"calibration"/"default.json").write_text("{}")
        self.commands=[];self.gate=threading.Event();self.gate.set()
        def launcher(command,timeout,register):
            self.commands.append(command);self.gate.wait(10)
            return self.output
        self.output=(0,BENCH_JSON,"")
        self.manager=RunManager(self.root,launcher)
        self.client=create_app(self.root/"none",self.manager).test_client()
    def tearDown(self):
        self.gate.set()
        if self.manager.thread:self.manager.thread.join(5)
        self.temp.cleanup()
    def post(self,body,headers=HEADERS,path="/api/run"):
        return self.client.post(path,json=body,headers=headers)
    def finish(self):
        self.manager.thread.join(5)
        return self.client.get("/api/run").json

    def test_valid_run_builds_whitelisted_command_and_reports_result(self):
        res=self.post(dict(mode="jaco-x",transport="socket",workload="bursty",messages=5000,size=512,contention="cpu",ablation="no-prediction"))
        self.assertEqual(res.status_code,202)
        state=self.finish()
        self.assertEqual(state["state"],"done")
        self.assertEqual(state["result"]["p99"],30);self.assertEqual(state["result"]["migrations"],2);self.assertTrue(state["result"]["integrity_ok"])
        cmd=self.commands[0]
        self.assertTrue(cmd[0].endswith("kernivex_bench.exe"))
        for pair in (("--mode","jaco-x"),("--transport","socket"),("--workload","bursty"),("--messages","5000"),("--size","512"),("--contention","cpu"),("--ablation","no-prediction")):
            self.assertEqual(cmd[cmd.index(pair[0])+1],pair[1])
        self.assertIn("--calibration",cmd);self.assertIn("--json",cmd)
        self.assertEqual(len(self.client.get("/api/run").json["history"]),1)

    def test_default_ablation_none_is_not_sent_and_real_ablation_needs_jaco_x(self):
        self.post(dict(mode="fixed",transport="pipe"));self.finish()
        self.assertNotIn("--ablation",self.commands[0])
        self.assertEqual(self.post(dict(mode="fixed",ablation="no-prediction")).status_code,400)

    def test_queue_adaptive_gets_zero_wait_and_no_depth_is_refused(self):
        self.post(dict(mode="queue-adaptive",max_wait_us=500));self.finish()
        cmd=self.commands[0];self.assertEqual(cmd[cmd.index("--max-wait-us")+1],"0")
        self.assertEqual(self.post(dict(mode="jaco-x",ablation="no-depth")).status_code,400)

    def test_static_mode_has_no_batching_arguments(self):
        self.post(dict(mode="static"));self.finish()
        self.assertNotIn("--batch",self.commands[0]);self.assertNotIn("--calibration",self.commands[0])

    def test_demo_run(self):
        self.output=(0,json.dumps(dict(status="ok",checksum_ok=True,summary_match=True,lines=3000,ipc_latency_us=dict(p50=1,p95=2,p99=3,max=4),
                       throughput_lines_per_s=99.0,elapsed_ns=2000000000,migration=dict(count=0),contention=dict(kind="none"))),"")
        self.assertEqual(self.post(dict(kind="demo",mode="fixed",lines=3000)).status_code,202)
        state=self.finish()
        self.assertEqual(state["state"],"done");self.assertEqual(state["result"]["elapsed_s"],2.0)
        self.assertTrue(self.commands[0][0].endswith("kernivex_demo.exe"));self.assertIn("--generate-lines",self.commands[0])
        self.assertNotIn("--workload",self.commands[0])

    def test_rejects_anything_outside_the_whitelist(self):
        bad=[dict(mode="rm -rf"),dict(transport="udp"),dict(messages=999),dict(messages=200001),dict(messages="5000"),dict(messages=True),dict(size=0),
             dict(batch=129),dict(seed=-1),dict(extra="x"),dict(command="calc.exe"),dict(path="C:/Windows"),dict(kind="other"),dict(kind="demo",workload="steady"),
             dict(kind="bench",lines=5000),dict(mode=["static"]),dict(contention="disk")]
        for body in bad:
            self.assertEqual(self.post(body).status_code,400,body)
        self.assertEqual(self.client.post("/api/run",data="[1]",headers=HEADERS,content_type="application/json").status_code,400)
        self.assertEqual(self.commands,[])

    def test_browser_protection(self):
        self.assertEqual(self.post(dict(mode="static"),headers={}).status_code,403)
        self.assertEqual(self.client.post("/api/run",data="{}",headers=HEADERS,content_type="text/plain").status_code,403)
        self.assertEqual(self.client.post("/api/run",json={},headers=dict(HEADERS,Host="evil.example.com")).status_code,403)
        self.assertEqual(self.client.get("/api/run",headers={"Host":"evil.example.com"}).status_code,403)
        self.assertEqual(self.client.post("/api/run",data="x"*5000,headers=HEADERS,content_type="application/json").status_code,413)
        self.assertEqual(self.commands,[])

    def test_one_run_at_a_time_and_cancel(self):
        self.gate.clear()
        self.assertEqual(self.post(dict(mode="static")).status_code,202)
        self.assertEqual(self.client.get("/api/run").json["state"],"running")
        self.assertEqual(self.post(dict(mode="static")).status_code,409)
        self.assertTrue(self.post({},path="/api/run/cancel").json["cancelled"])
        self.gate.set()
        self.assertEqual(self.finish()["state"],"cancelled")
        self.assertFalse(self.post({},path="/api/run/cancel").json["cancelled"])
        self.assertEqual(self.post(dict(mode="static")).status_code,202)
        self.assertEqual(self.finish()["state"],"done")

    def test_failures_are_reported_not_hidden(self):
        for output,text in (((3,"","integrity failure"),"exited with code 3"),((None,"","timed out"),"timed out"),
                            ((0,BENCH_JSON.replace('"checksum_ok": true','"checksum_ok": false').replace('"checksum_ok":true','"checksum_ok":false'),""),"integrity")):
            self.output=output
            self.post(dict(mode="static"));state=self.finish()
            self.assertEqual(state["state"],"failed");self.assertIn(text,state["error"])
        self.output=(0,"not json","")
        self.post(dict(mode="static"));self.assertEqual(self.finish()["state"],"failed")

    def test_missing_program_or_calibration(self):
        (self.root/"build"/"kernivex_bench.exe").unlink()
        self.assertEqual(self.post(dict(mode="static")).status_code,503)
        (self.root/"build"/"kernivex_bench.exe").write_bytes(b"")
        (self.root/"benchmarks"/"calibration"/"default.json").unlink()
        self.assertEqual(self.post(dict(mode="camo")).status_code,503)
        self.assertEqual(self.post(dict(mode="static")).status_code,202)

if __name__ == "__main__":
    unittest.main()
