(()=>{
"use strict";
// Core of the KERNIVEX results desk: DOM helper, number formats, metric catalogue and the data layer.
// Everything shared lives on window.KX. Every script is wrapped in a function so classic scripts never clash.
const KX = window.KX = {views: {}, order: [], state: {run: null, runs: [], theme: null}};
const SVGNS = "http://www.w3.org/2000/svg";

// h("div", {class:"x", text:"hi", onclick:fn, css:{"--t":"0.4"}}, child, ...). Text always goes in as text, never as markup.
KX.h = (tag, attrs, ...kids) => {
  const svg = tag.startsWith("svg:");
  const el = svg ? document.createElementNS(SVGNS, tag.slice(4)) : document.createElement(tag);
  for (const [k, v] of Object.entries(attrs || {})) {
    if (v === null || v === undefined || v === false) continue;
    if (k === "text") el.textContent = v;
    else if (k === "css") for (const [p, val] of Object.entries(v)) el.style.setProperty(p, String(val));
    else if (k.startsWith("on") && typeof v === "function") el.addEventListener(k.slice(2), v);
    else el.setAttribute(k, v === true ? "" : String(v));
  }
  for (const kid of kids.flat(Infinity)) {
    if (kid === null || kid === undefined || kid === false) continue;
    el.append(kid.nodeType ? kid : document.createTextNode(String(kid)));
  }
  return el;
};
const h = KX.h;
KX.clear = el => { el.replaceChildren(); return el; };

// ---------- number formats ----------
const sig = (n, digits = 3) => {
  if (!Number.isFinite(n)) return "n/a";
  if (n === 0) return "0";
  const a = Math.abs(n);
  const d = a >= 100 ? 0 : a >= 10 ? 1 : a >= 1 ? 2 : 3;
  return Number(n.toFixed(Math.max(d, 0))).toLocaleString("en-US", {maximumFractionDigits: 3});
};
const compact = n => {
  if (!Number.isFinite(n)) return "n/a";
  const a = Math.abs(n);
  if (a >= 1e9) return sig(n / 1e9) + "G";
  if (a >= 1e6) return sig(n / 1e6) + "M";
  if (a >= 1e4) return sig(n / 1e3) + "K";
  return sig(n);
};
KX.fmt = {
  sig, compact,
  int: n => Number.isFinite(n) ? Math.round(n).toLocaleString("en-US") : "n/a",
  us: n => !Number.isFinite(n) ? "n/a" : Math.abs(n) >= 1e6 ? sig(n / 1e6) + " s" : Math.abs(n) >= 1e3 ? sig(n / 1e3) + " ms" : sig(n) + " µs",
  ms: n => Number.isFinite(n) ? sig(n) + " ms" : "n/a",
  s: n => Number.isFinite(n) ? sig(n) + " s" : "n/a",
  bytes: n => !Number.isFinite(n) ? "n/a" : n >= 1048576 ? sig(n / 1048576) + " MiB" : n >= 1024 ? sig(n / 1024) + " KiB" : sig(n) + " B",
  pct: n => Number.isFinite(n) ? sig(n) + "%" : "n/a",
  rate: n => Number.isFinite(n) ? compact(n) + "/s" : "n/a",
  per: n => Number.isFinite(n) ? sig(n) : "n/a",
  count: n => Number.isFinite(n) ? compact(n) : "n/a",
  ratio: n => Number.isFinite(n) ? sig(n) + "×" : "n/a",
  text: v => v === null || v === undefined || v === "" ? "n/a" : String(v)
};

// ---------- metric catalogue (names come from the analyzer's summary.json) ----------
// better: "low" or "high" says which direction is an improvement; "none" means the number is descriptive.
KX.METRICS = {
  p50_us: {label: "P50 latency", fmt: KX.fmt.us, better: "low", group: "Latency"},
  p95_us: {label: "P95 latency", fmt: KX.fmt.us, better: "low", group: "Latency"},
  p99_us: {label: "P99 latency", fmt: KX.fmt.us, better: "low", group: "Latency"},
  max_us: {label: "Maximum latency", fmt: KX.fmt.us, better: "low", group: "Latency"},
  miss_pct: {label: "Deadline misses", fmt: KX.fmt.pct, better: "low", group: "Latency"},
  throughput_msgs_s: {label: "Throughput", fmt: KX.fmt.rate, better: "high", group: "Throughput"},
  cpu_ms: {label: "CPU time", fmt: KX.fmt.ms, better: "low", group: "Resources"},
  buffer_peak_bytes: {label: "Buffer peak", fmt: KX.fmt.bytes, better: "low", group: "Resources"},
  submissions_per_msg: {label: "Submissions per message", fmt: KX.fmt.per, better: "low", group: "Communication"},
  notifications_per_msg: {label: "Notifications per message", fmt: KX.fmt.per, better: "low", group: "Communication"},
  win32_calls_per_msg: {label: "Win32 calls per message", fmt: KX.fmt.per, better: "low", group: "Communication"},
  decisions: {label: "Controller decisions", fmt: KX.fmt.count, better: "none", group: "Decisions"},
  migrations: {label: "IPC migrations", fmt: KX.fmt.count, better: "none", group: "Decisions"},
  rollbacks: {label: "Migration rollbacks", fmt: KX.fmt.count, better: "low", group: "Decisions"},
  migration_pause_us: {label: "Migration pause", fmt: KX.fmt.us, better: "low", group: "Decisions"},
  controller_us: {label: "Controller time", fmt: KX.fmt.us, better: "low", group: "Decisions"},
  controller_us_per_decision: {label: "Controller time per decision", fmt: KX.fmt.us, better: "low", group: "Decisions"},
  feedback_us: {label: "Feedback time", fmt: KX.fmt.us, better: "low", group: "Decisions"},
  forecast_mae_msgs_s: {label: "Forecast error (MAE)", fmt: KX.fmt.rate, better: "low", group: "Forecast"},
  forecast_coverage: {label: "Forecast interval coverage", fmt: v => Number.isFinite(v) ? sig(v * 100) + "%" : "n/a", better: "none", group: "Forecast"}
};
KX.metricInfo = key => KX.METRICS[key] || {label: key, fmt: KX.fmt.sig || sig, better: "none", group: "Other"};

// ---------- variants ----------
const CANON = ["static-pipe", "static-socket", "static-shm", "fixed-calibrated", "fixed-iocp-pipe", "fixed-iocp-socket", "queue-adaptive",
  "threshold-migration", "drab", "camo", "independent", "jaco", "predictive", "jaco-x"];
KX.variantRank = v => {
  const base = v.split("@")[0];
  const i = CANON.indexOf(base);
  return (i >= 0 ? i : CANON.length + (base.startsWith("jaco-x") ? 1 : 0)) * 10 + (v.includes("@") ? 1 : 0);
};
KX.sortVariants = list => [...list].sort((a, b) => KX.variantRank(a) - KX.variantRank(b) || a.localeCompare(b));
// Three roles, always the same colours: baseline, adaptive policy, full system.
KX.family = v => {
  const base = v.split("@")[0];
  if (base.startsWith("jaco-x")) return "proposed";
  if (/^(static|fixed|queue-adaptive|threshold)/.test(base)) return "baseline";
  return "adaptive";
};
KX.FAMILIES = [["baseline", "Baseline (static, fixed, queue-adaptive, threshold)"], ["adaptive", "Adaptive policy"], ["proposed", "Full system (jaco-x and its ablations)"]];

// ---------- data layer ----------
const cache = new Map();
KX.api = async (path, options) => {
  const res = await fetch(path, options);
  let body = null;
  try { body = await res.json(); } catch (e) { body = null; }
  if (!res.ok) throw new Error((body && body.error) || ("request failed (" + res.status + ")"));
  return body;
};
const cached = (key, make) => { if (!cache.has(key)) cache.set(key, make().catch(err => { cache.delete(key); throw err; })); return cache.get(key); };
KX.data = {
  list: () => cached("results", () => KX.api("/api/results")),
  summary: name => cached("s:" + name, () => KX.api("/api/results/" + name)),
  demos: () => cached("demos", () => KX.api("/api/demos")),
  demo: name => cached("d:" + name, () => KX.api("/api/demos/" + name)),
  platform: () => cached("platform", () => KX.api("/api/platform")),
  forget: () => cache.clear()
};

// Group the flat result list into runs: curated/<run>/<profile> (Stage D2) or a single curated/<run> folder.
KX.groupRuns = list => {
  const runs = new Map();
  for (const item of list) {
    const key = item.group;
    if (!runs.has(key)) runs.set(key, {key, profiles: {}, accepted: 0, expected: 0});
    const run = runs.get(key);
    const profile = item.profile || item.leaf || "standard";
    run.profiles[profile] = item;
    run.accepted += item.accepted || 0;
    run.expected += item.expected || 0;
  }
  const rank = r => (/^D2-/.test(r.key) ? 0 : 1);
  return [...runs.values()].sort((a, b) => rank(a) - rank(b) || (a.key < b.key ? 1 : -1));
};
KX.profileSummary = async profile => {
  const run = KX.state.run;
  const item = run && run.profiles[profile];
  return item ? KX.data.summary(item.name) : null;
};

// Index a summary.json: fast lookups plus the lists of variants, workloads, sizes and metrics it contains.
KX.index = summary => {
  const map = new Map();
  const sets = {variants: new Set(), workloads: new Set(), sizes: new Set(), metrics: new Set()};
  for (const g of summary.groups) {
    map.set([g.metric, g.variant, g.workload, g.size].join("|"), g);
    sets.variants.add(g.variant); sets.workloads.add(g.workload); sets.sizes.add(g.size); sets.metrics.add(g.metric);
  }
  const median = a => { const s = a.filter(Number.isFinite).sort((x, y) => x - y); return s.length ? (s.length % 2 ? s[(s.length - 1) / 2] : (s[s.length / 2 - 1] + s[s.length / 2]) / 2) : null; };
  return {
    get: (metric, variant, workload, size) => map.get([metric, variant, workload, size].join("|")),
    variants: KX.sortVariants(sets.variants),
    workloads: [...sets.workloads].sort(),
    sizes: [...sets.sizes].sort((a, b) => a - b),
    metrics: [...sets.metrics],
    median,
    // Value for one variant: a single workload, or the median of the per-workload medians ("*").
    value(metric, variant, workload, size) {
      if (workload !== "*") { const g = map.get([metric, variant, workload, size].join("|")); return g ? {v: g.median, lo: g.q1, hi: g.q3, n: g.n} : null; }
      const vals = [];
      for (const w of this.workloads) { const g = map.get([metric, variant, w, size].join("|")); if (g) vals.push(g.median); }
      return vals.length ? {v: median(vals), lo: null, hi: null, n: vals.length} : null;
    }
  };
};
// A paired p99 comparison is "better" when the whole 95% interval is below zero (treatment has the lower P99).
KX.verdict = p => (p.ci95_high < 0 ? "better" : p.ci95_low > 0 ? "worse" : "inconclusive");
KX.tally = pairs => {
  const t = {better: 0, worse: 0, inconclusive: 0, total: pairs.length};
  for (const p of pairs) t[KX.verdict(p)] += 1;
  return t;
};
KX.sizeLabel = s => (s >= 1024 ? s / 1024 + " KiB" : s + " B") + " payload";

// ---------- view registry ----------
KX.register = (id, def) => { KX.views[id] = def; KX.order.push(id); };
})();
