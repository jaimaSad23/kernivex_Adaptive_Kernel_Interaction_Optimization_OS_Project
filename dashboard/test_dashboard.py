import json
import tempfile
import unittest
from pathlib import Path
from app import create_app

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
        for path in ("/","/static/app.js","/static/style.css"):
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

if __name__ == "__main__":
    unittest.main()
