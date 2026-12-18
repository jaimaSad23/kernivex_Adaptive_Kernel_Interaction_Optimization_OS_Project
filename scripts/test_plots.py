import json
import tempfile
import unittest
from pathlib import Path

import plot_results as pr

def summary():
    groups, pairs = [], []
    variants = ['static-pipe', 'fixed-calibrated', 'jaco-x', 'jaco-x-no-prediction', 'jaco-x-no-migration',
                'static-pipe@none', 'static-pipe@cpu', 'static-pipe@memory', 'jaco-x@none', 'jaco-x@cpu', 'jaco-x@memory']
    for w in ('steady', 'bursty'):
        for s in (256, 4096):
            for i, v in enumerate(variants):
                groups.append(dict(variant=v, workload=w, size=s, metric='p99_us', n=5, median=100 + 10 * i, q1=90 + 10 * i, q3=120 + 10 * i))
                groups.append(dict(variant=v, workload=w, size=s, metric='p50_us', n=5, median=5, q1=4, q3=6))
            pairs.append(dict(treatment='jaco-x', baseline='fixed-calibrated', workload=w, size=s, n=5, median_p99_delta_us=-5, ci95_low=-9, ci95_high=-1))
            pairs.append(dict(treatment='jaco-x', baseline='static-pipe', workload=w, size=s, n=5, median_p99_delta_us=3, ci95_low=-4, ci95_high=8))
            pairs.append(dict(treatment='drab', baseline='static-pipe', workload=w, size=s, n=1, median_p99_delta_us=3, ci95_low=None, ci95_high=None))
    return dict(schema='kernivex.analysis.v1', profile='test', complete=True, accepted=10, expected=10, groups=groups, paired_p99=pairs)

class PlotTests(unittest.TestCase):
    def write(self, data):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        folder = Path(self.temp.name)
        (folder / 'summary.json').write_text(json.dumps(data), encoding='utf-8')
        return folder

    def test_all_figures_are_real_png_files(self):
        folder = self.write(summary())
        files = pr.make_plots(folder)
        names = {f.name for f in files}
        self.assertEqual(names, {'p99_policies_256B.png', 'p99_policies_4096B.png', 'paired_p99_256B.png', 'paired_p99_4096B.png',
                                 'contention_p99.png', 'ablation_p99.png'})
        for f in files:
            self.assertEqual(f.read_bytes()[:8], b'\x89PNG\r\n\x1a\n')
            self.assertGreater(f.stat().st_size, 3000)
        self.assertTrue((folder / 'plots' / 'README.txt').is_file())

    def test_optional_figures_are_skipped_when_data_is_absent(self):
        data = summary()
        data['groups'] = [g for g in data['groups'] if '@' not in g['variant'] and 'no-' not in g['variant']]
        data['paired_p99'] = []
        files = pr.make_plots(self.write(data))
        self.assertEqual({f.name for f in files}, {'p99_policies_256B.png', 'p99_policies_4096B.png'})

    def test_rejects_wrong_schema_and_empty_data(self):
        data = summary(); data['schema'] = 'other'
        self.assertRaises(ValueError, pr.make_plots, self.write(data))
        data = summary(); data['groups'] = []
        self.assertRaises(ValueError, pr.make_plots, self.write(data))
        self.assertEqual(pr.main.__name__, 'main')

if __name__ == '__main__':
    unittest.main()
