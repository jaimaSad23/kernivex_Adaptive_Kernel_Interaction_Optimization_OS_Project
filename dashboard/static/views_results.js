(()=>{
"use strict";
// Views built from curated results: overview, policy comparison, paired tests, resources and communication, decisions.
const KX = window.KX;
const h = KX.h;

const filters = KX.state.filters = {metric: "p99_us", workload: "*", size: null, pair: null, profile: "standard"};
const fixFilters = idx => {
  if (!idx.metrics.includes(filters.metric)) filters.metric = idx.metrics.includes("p99_us") ? "p99_us" : idx.metrics[0];
  if (filters.workload !== "*" && !idx.workloads.includes(filters.workload)) filters.workload = "*";
  if (!idx.sizes.includes(filters.size)) filters.size = idx.sizes[0];
};
const noData = text => KX.empty("No data for this view", text || "This result set has no matching summary. Choose another result set at the top right.");
const refresh = () => KX.show(KX.state.view);
const metricOptions = idx => Object.keys(KX.METRICS).filter(k => idx.metrics.includes(k)).map(k => [k, KX.METRICS[k].label]);
const workloadOptions = idx => [["*", "All workloads"], ...idx.workloads.map(w => [w, w])];
const sizeOptions = idx => idx.sizes.map(s => [String(s), KX.sizeLabel(s)]);
const topFilters = (idx, {metric = true, workload = true, size = true} = {}) => KX.filterRow(
  metric ? KX.field("f_metric", "Metric", KX.select("f_metric", metricOptions(idx), filters.metric, v => { filters.metric = v; refresh(); })) : null,
  workload ? KX.field("f_workload", "Workload", KX.select("f_workload", workloadOptions(idx), filters.workload, v => { filters.workload = v; refresh(); })) : null,
  size ? KX.field("f_size", "Payload size", KX.select("f_size", sizeOptions(idx), String(filters.size), v => { filters.size = Number(v); refresh(); })) : null);
const direction = better => better === "low" ? "Lower is better." : better === "high" ? "Higher is better." : "Descriptive count or ratio; no better direction.";
const scope = () => (filters.workload === "*" ? "Median of the per-workload medians" : `${filters.workload} workload, median of seeds with the middle half (Q1 to Q3) as a whisker`)
  + ` at ${KX.sizeLabel(filters.size)}.`;

// One bar panel for one metric over every policy in the result set.
const metricPanel = (idx, metric, {only, refVariant = "fixed-calibrated", title} = {}) => {
  const info = KX.metricInfo(metric);
  let list = idx.variants.filter(v => !only || only(v)).map(v => ({v, r: idx.value(metric, v, filters.workload, filters.size)})).filter(x => x.r && Number.isFinite(x.r.v));
  if (!list.length) return null;
  if (info.better !== "none") list.sort((a, b) => info.better === "low" ? a.r.v - b.r.v : b.r.v - a.r.v);
  const rows = list.map(({v, r}) => ({label: v, value: r.v, lo: r.lo, hi: r.hi, family: KX.family(v),
    tipRows: [["median", info.fmt(r.v)], ...(Number.isFinite(r.lo) ? [["middle half", `${info.fmt(r.lo)} to ${info.fmt(r.hi)}`]] : []), [filters.workload === "*" ? "workloads" : "seeds", String(r.n)]]}));
  const ref = list.find(x => x.v === refVariant);
  const chart = KX.chart.bars(h("div", {class: "chart-host"}), {rows, fmt: info.fmt, unitNote: info.label, ref: ref && refVariant && list.length > 3 ? {value: ref.r.v, label: refVariant} : null});
  const table = KX.table({cols: [{label: "Policy"}, {label: info.label, num: true}, {label: "Q1", num: true}, {label: "Q3", num: true}, {label: filters.workload === "*" ? "Workloads" : "Seeds", num: true}],
    rows: list.map(({v, r}) => [v, info.fmt(r.v), Number.isFinite(r.lo) ? info.fmt(r.lo) : "n/a", Number.isFinite(r.hi) ? info.fmt(r.hi) : "n/a", String(r.n)]), caption: info.label});
  return KX.panel({title: title || info.label, note: direction(info.better), chart, table});
};

const tallyBar = (t, soft) => {
  const seg = (n, cls, label) => n ? h("span", {class: "seg-" + cls, css: {"flex-grow": n}, title: `${n} ${label}`}) : null;
  return h("div", {class: "tally" + (soft ? " soft" : ""), role: "img", "aria-label": `${t.better} better, ${t.worse} worse, ${t.inconclusive} inconclusive of ${t.total}`},
    seg(t.better, "better", "better"), seg(t.inconclusive, "inconclusive", "inconclusive"), seg(t.worse, "worse", "worse"));
};
const badge = t => {
  if (!t.total) return h("span", {class: "badge none", text: "No data"});
  if (t.better && !t.worse) return h("span", {class: "badge better", text: "✓ Better in some cells"});
  if (t.worse && !t.better) return h("span", {class: "badge worse", text: "✕ Worse in some cells"});
  if (t.worse && t.better) return h("span", {class: "badge mixed", text: "± Mixed"});
  return h("span", {class: "badge inconclusive", text: "– No clear difference"});
};
const counts = t => h("dl", {class: "counts"}, ...[["better", t.better], ["worse", t.worse], ["inconclusive", t.inconclusive]].map(([k, n]) =>
  h("div", {class: "c-" + k}, h("dd", {text: String(n)}), h("dt", {text: k}))));

// ---------- overview ----------
const LEDGER = [
  {rq: "RQ1", q: "Does batching cut submissions per message?", t: "fixed-calibrated", b: "static-pipe", metric: "submissions_per_msg", note: "Point estimates per cell; no confidence interval."},
  {rq: "RQ2", q: "Does moving between IPC transports beat staying on one?", t: "threshold-migration", b: "static-pipe", metric: "p99_us", note: "Point estimates per cell; no confidence interval."},
  {rq: "RQ3", q: "Does joint control beat independent control?", t: "jaco", b: "independent", paired: true},
  {rq: "RQ4", q: "Does workload prediction help?", t: "predictive", b: "jaco", paired: true},
  {rq: "RQ4", q: "Does uncertainty estimation help?", t: "jaco-x", b: "predictive", paired: true},
  {rq: "All", q: "Does the full system beat a calibrated fixed setting?", t: "jaco-x", b: "fixed-calibrated", paired: true}
];
const ledgerTally = (s, idx, row) => {
  if (row.paired) return {t: KX.tally(s.paired_p99.filter(p => p.treatment === row.t && p.baseline === row.b)), soft: false};
  const t = {better: 0, worse: 0, inconclusive: 0, total: 0};
  for (const w of idx.workloads) for (const size of idx.sizes) {
    const a = idx.get(row.metric, row.t, w, size), b = idx.get(row.metric, row.b, w, size);
    if (!a || !b) continue;
    t.total += 1;
    t[a.median < b.median ? "better" : a.median > b.median ? "worse" : "inconclusive"] += 1;
  }
  return {t, soft: true};
};
const fact = (value, label) => h("div", {class: "fact"}, h("p", {class: "fact-v", text: value}), h("p", {class: "fact-k", text: label}));

KX.register("overview", {
  nav: "Overview", title: "Overview",
  lede: "What was measured and what the paired statistics say about each research question in the proposal. Every count is computed from the analyzer's summary files.",
  async render(host) {
    const run = KX.state.run;
    const std = await KX.profileSummary("standard");
    if (!std) { host.append(noData("The selected result set has no standard profile.")); return; }
    const idx = KX.index(std);
    const [platform, demos] = await Promise.all([KX.data.platform().catch(() => null), KX.data.demos().catch(() => [])]);
    const profileFacts = Object.entries(run.profiles).map(([p, it]) => `${p} ${KX.fmt.int(it.accepted)} of ${KX.fmt.int(it.expected)}`).join(", ");
    host.append(h("div", {class: "facts"},
      fact(`${KX.fmt.int(run.accepted)} of ${KX.fmt.int(run.expected)}`, "accepted runs (" + profileFacts + ")"),
      fact(String(idx.variants.length), "policies and baselines in the standard profile"),
      fact(`${idx.workloads.length} × ${idx.sizes.length}`, "workloads × payload sizes per policy"),
      fact(std.power_mode || "unrecorded", "Windows power mode recorded for the run"),
      fact(platform && platform.etw ? platform.etw.status : "not recorded", "ETW kernel counters (syscalls, context switches)")));

    const demoItem = demos.find(d => d.group === run.key) || null;
    const demo = demoItem ? await KX.data.demo(demoItem.name).catch(() => null) : null;
    const rows = LEDGER.map(row => {
      const {t, soft} = ledgerTally(std, idx, row);
      return h("li", {class: "ledger-row"},
        h("p", {class: "rq", text: row.rq}),
        h("div", {class: "q"}, h("p", {class: "q-text", text: row.q}), h("p", {class: "q-sub", text: `${row.t} compared with ${row.b}` + (row.note ? ". " + row.note : ". Paired by seed, 95% interval on the P99 difference.")})),
        h("div", {class: "bar-cell"}, tallyBar(t, soft), counts(t)),
        badge(t));
    });
    if (demo) {
      const t = {better: 0, worse: 0, inconclusive: 0, total: 0};
      for (const c of demo.comparisons.filter(c => c.treatment === "jaco-x")) for (const k of ["elapsed_s", "p99_us"]) {
        const v = c[k] && c[k].verdict; t.total += 1; t[v === "better" || v === "worse" ? v : "inconclusive"] += 1;
      }
      rows.push(h("li", {class: "ledger-row"}, h("p", {class: "rq", text: "RQ5"}),
        h("div", {class: "q"}, h("p", {class: "q-text", text: "Does it help a real application?"}),
          h("p", {class: "q-sub", text: "jaco-x against each static transport and fixed-calibrated, in the log-processing demo; time and P99 each count once. Details in the Log-processing app view."})),
        h("div", {class: "bar-cell"}, tallyBar(t, false), counts(t)), badge(t)));
    } else {
      rows.push(h("li", {class: "ledger-row"}, h("p", {class: "rq", text: "RQ5"}), h("div", {class: "q"}, h("p", {class: "q-text", text: "Does it help a real application?"}),
        h("p", {class: "q-sub", text: "No log-processing comparison is stored with this result set."})), h("div", {class: "bar-cell"}), badge({total: 0})));
    }
    host.append(h("section", {class: "ledger"},
      h("div", {class: "ledger-head"}, h("h2", {text: "Research questions and evidence"}),
        h("p", {class: "note", text: "Each bar counts the workload and payload-size cells of the standard profile. A cell is better or worse only when its whole 95% interval lies on one side of zero. Bars with a lighter tone are point estimates, not statistical tests."})),
      h("ol", {class: "ledger-rows"}, rows)));
    host.append(h("section", {class: "plain"}, h("h2", {text: "How to read this"}),
      h("p", {text: "Latency here means the time a message spends between the producer's send and the consumer's receive. Lower is better. P99 is the slowest one percent of messages, which is where batching delays show up first."}),
      h("p", {text: "These results are measured on one Windows machine without administrator rights. Kernel-level counters are unavailable (see Platform and evidence), so communication cost is reported with the Win32 calls the runtime itself makes."})));
  }
});

// ---------- policy comparison ----------
KX.register("policies", {
  nav: "Policy comparison", title: "Policy comparison",
  lede: "Every static, fixed and adaptive policy side by side for one metric, workload and payload size.",
  async render(host) {
    const s = await KX.profileSummary("standard");
    if (!s) { host.append(noData()); return; }
    const idx = KX.index(s);
    fixFilters(idx);
    host.append(topFilters(idx));
    const info = KX.metricInfo(filters.metric);
    host.append(KX.familyLegend());
    const bars = metricPanel(idx, filters.metric, {title: info.label});
    if (bars) { bars.querySelector(".note").textContent += " " + scope() + " The dashed line marks fixed-calibrated."; host.append(bars); }
    // heat table: policy x workload
    const cells = new Map();
    for (const v of idx.variants) for (const w of idx.workloads) { const g = idx.get(filters.metric, v, w, filters.size); if (g) cells.set(v + "|" + w, g.median); }
    const heat = KX.chart.heat({rows: idx.variants, cols: idx.workloads, cells, fmt: info.fmt, better: info.better});
    host.append(KX.panel({title: `${info.label} by workload`, note: `${direction(info.better)} A stronger colour means a larger number within the column. Outlined cells are the best value in their column. Median of seeds at ${KX.sizeLabel(filters.size)}.`, chart: heat,
      table: KX.table({cols: [{label: "Policy"}, ...idx.workloads.map(w => ({label: w, num: true}))], rows: idx.variants.map(v => [v, ...idx.workloads.map(w => cells.has(v + "|" + w) ? info.fmt(cells.get(v + "|" + w)) : "n/a")]), caption: info.label}), wide: true}));
  }
});

// ---------- paired tests ----------
const PAIR_NAMES = {"jaco|independent": "joint against independent control", "predictive|jaco": "prediction against joint control", "jaco-x|predictive": "uncertainty against prediction", "jaco-x|fixed-calibrated": "full system against calibrated fixed batching"};
const pairLabel = (t, b) => `${t} against ${b}` + (PAIR_NAMES[t + "|" + b] ? ` (${PAIR_NAMES[t + "|" + b]})` : "");
KX.register("paired", {
  nav: "Paired tests", title: "Paired tests",
  lede: "How much the P99 latency of one policy differs from another when both run the same seeds, with a 95% interval for every workload and payload size.",
  async render(host) {
    const run = KX.state.run;
    const available = ["standard", "ablation", "contention"].filter(p => run.profiles[p]);
    if (!available.length) { host.append(noData()); return; }
    if (!available.includes(filters.profile)) filters.profile = available[0];
    const s = await KX.profileSummary(filters.profile);
    const pairs = s.paired_p99;
    const keys = [...new Set(pairs.map(p => p.treatment + "|" + p.baseline))];
    if (!keys.length) { host.append(KX.filterRow(KX.field("f_profile", "Profile", KX.select("f_profile", available, filters.profile, v => { filters.profile = v; refresh(); }))), noData("This profile has no paired comparisons.")); return; }
    if (!keys.includes(filters.pair)) filters.pair = keys[0];
    const [t, b] = filters.pair.split("|");
    const pairField = KX.field("f_pair", "Comparison", KX.select("f_pair", keys.map(k => { const [x, y] = k.split("|"); return [k, pairLabel(x, y)]; }), filters.pair, v => { filters.pair = v; refresh(); }));
    pairField.classList.add("pairfield");
    host.append(KX.filterRow(
      KX.field("f_profile", "Profile", KX.select("f_profile", available, filters.profile, v => { filters.profile = v; filters.pair = null; refresh(); })),
      pairField));
    // every comparison at a glance
    const glance = keys.map(k => { const [x, y] = k.split("|"); const tl = KX.tally(pairs.filter(p => p.treatment === x && p.baseline === y));
      return h("li", {class: "ledger-row compact"}, h("div", {class: "q"}, h("p", {class: "q-text", text: x + " against " + y})), h("div", {class: "bar-cell"}, tallyBar(tl, false), counts(tl)), badge(tl)); });
    host.append(h("section", {class: "ledger"}, h("div", {class: "ledger-head"}, h("h2", {text: `All comparisons in the ${filters.profile} profile`}),
      h("p", {class: "note", text: "Each bar counts workload and payload-size cells. Better means the treatment's whole 95% interval is below zero."})), h("ol", {class: "ledger-rows"}, glance)));
    const sel = pairs.filter(p => p.treatment === t && p.baseline === b).sort((x, y) => x.workload.localeCompare(y.workload) || x.size - y.size);
    const rows = sel.map(p => ({label: `${p.workload}, ${p.size} B`, med: p.median_p99_delta_us, lo: p.ci95_low, hi: p.ci95_high, verdict: KX.verdict(p), n: p.n}));
    host.append(KX.panel({title: pairLabel(t, b), note: "P99 of the treatment minus P99 of the baseline, paired by seed. The axis is symmetric-logarithmic so small and large differences fit together; the dashed line is no difference.",
      legend: KX.legend([["v-better", "Better: interval below zero", "dot"], ["v-worse", "Worse: interval above zero", "dot"], ["v-inconclusive", "Inconclusive: interval crosses zero", "ring"]]),
      chart: KX.chart.forest(h("div", {class: "chart-host"}), {rows}),
      table: KX.table({cols: [{label: "Cell"}, {label: "Median difference", num: true}, {label: "95% low", num: true}, {label: "95% high", num: true}, {label: "Seeds", num: true}, {label: "Verdict"}],
        rows: rows.map(r => [r.label, KX.fmt.us(r.med), KX.fmt.us(r.lo), KX.fmt.us(r.hi), String(r.n), r.verdict]), caption: "Paired P99 differences"}), wide: true}));
  }
});

// ---------- resources and communication ----------
KX.register("resources", {
  nav: "Resources and communication", title: "Resources and communication",
  lede: "What each policy costs the machine and how often it calls Windows: latency percentiles, throughput, CPU time, buffer memory and calls per message.",
  async render(host) {
    const s = await KX.profileSummary("standard");
    if (!s) { host.append(noData()); return; }
    const idx = KX.index(s);
    fixFilters(idx);
    host.append(topFilters(idx, {metric: false}));
    host.append(KX.familyLegend());
    // latency ladder
    const lad = idx.variants.map(v => ({v, a: idx.value("p50_us", v, filters.workload, filters.size), b: idx.value("p95_us", v, filters.workload, filters.size), c: idx.value("p99_us", v, filters.workload, filters.size)}))
      .filter(x => x.a && x.b && x.c).sort((x, y) => x.c.v - y.c.v);
    if (lad.length) {
      const rows = lad.map(x => ({label: x.v, p50: x.a.v, p95: x.b.v, p99: x.c.v}));
      host.append(KX.panel({title: "Latency percentiles", note: "Lower is better. Each row shows P50, P95 and P99; the line runs from the typical message to the slow tail. " + (filters.workload === "*" ? "Median of the per-workload medians" : filters.workload + " workload, median of seeds") + ` at ${KX.sizeLabel(filters.size)}.`,
        legend: KX.legend([["m-p50", "P50", "dot"], ["m-p95", "P95", "dot"], ["m-p99", "P99", "dot"]]),
        chart: KX.chart.ladder(h("div", {class: "chart-host"}), {rows}),
        table: KX.table({cols: [{label: "Policy"}, {label: "P50", num: true}, {label: "P95", num: true}, {label: "P99", num: true}], rows: rows.map(r => [r.label, KX.fmt.us(r.p50), KX.fmt.us(r.p95), KX.fmt.us(r.p99)]), caption: "Latency percentiles"}), wide: true}));
    }
    const grid = h("div", {class: "grid2"});
    for (const m of ["throughput_msgs_s", "cpu_ms", "buffer_peak_bytes", "submissions_per_msg", "notifications_per_msg", "win32_calls_per_msg", "miss_pct"]) {
      const p = idx.metrics.includes(m) ? metricPanel(idx, m) : null;
      if (p) grid.append(p);
    }
    host.append(h("h2", {class: "group-title", text: "Throughput, resources and communication"}), grid);
  }
});

// ---------- optimization decisions ----------
const baseOf = v => v.split("@")[0];
KX.register("decisions", {
  nav: "Optimization decisions", title: "Optimization decisions",
  lede: "What the controllers did during the runs: transport migrations, rollbacks, how much time deciding cost, how good the forecasts were, and what happens when a part of the controller is switched off or the machine is loaded.",
  async render(host) {
    const run = KX.state.run;
    const s = await KX.profileSummary("standard");
    if (!s) { host.append(noData()); return; }
    const idx = KX.index(s);
    fixFilters(idx);
    host.append(topFilters(idx, {metric: false}));
    host.append(KX.familyLegend());
    host.append(h("p", {class: "fine", text: "Values are totals per run (median over seeds). Policies that never take the decision in question are left out."}));
    const active = (metric, v) => idx.workloads.some(w => idx.sizes.some(z => { const g = idx.get(metric, v, w, z); return g && g.median > 0; }));
    const exists = (metric, v) => idx.workloads.some(w => idx.sizes.some(z => idx.get(metric, v, w, z)));
    const section = (title, metrics, only, emptyText) => {
      const grid = h("div", {class: "grid2"});
      for (const m of metrics) { if (!idx.metrics.includes(m)) continue; const p = metricPanel(idx, m, {only, refVariant: null}); if (p) grid.append(p); }
      host.append(h("h2", {class: "group-title", text: title}), grid.children.length ? grid : h("p", {class: "fine", text: emptyText}));
    };
    section("Transport migration", ["migrations", "rollbacks", "migration_pause_us"], v => active("migrations", v), "No policy in this result set changed its transport.");
    section("Controller work", ["decisions", "controller_us_per_decision", "controller_us", "feedback_us"], v => active("decisions", v) || active("controller_us", v), "No controller decision counts or timings were recorded in this result set.");
    section("Forecast quality", ["forecast_mae_msgs_s", "forecast_coverage"], v => exists("forecast_mae_msgs_s", v), "No forecast statistics were recorded.");

    // ablation
    if (run.profiles.ablation) {
      const a = await KX.profileSummary("ablation");
      const ai = KX.index(a);
      const w = filters.workload === "*" || ai.workloads.includes(filters.workload) ? filters.workload : "*";
      const size = ai.sizes.includes(filters.size) ? filters.size : ai.sizes[0];
      const list = ai.variants.map(v => ({v, r: ai.value("p99_us", v, w, size)})).filter(x => x.r).sort((x, y) => x.r.v - y.r.v);
      const info = KX.metricInfo("p99_us");
      const rows = list.map(({v, r}) => ({label: v, value: r.v, lo: r.lo, hi: r.hi, family: KX.family(v), tipRows: [["median P99", info.fmt(r.v)], ["seeds", String(r.n)]]}));
      host.append(h("h2", {class: "group-title", text: "Ablation: switching off one part of jaco-x"}),
        KX.panel({title: "P99 with one controller part removed", note: `Lower is better. ${w === "*" ? "Median of the per-workload medians" : w + " workload"} at ${KX.sizeLabel(size)}. jaco-x-no-… rows run the full controller minus the named part.`,
          chart: KX.chart.bars(h("div", {class: "chart-host"}), {rows, fmt: info.fmt, unitNote: "P99 latency", ref: null}),
          table: KX.table({cols: [{label: "Variant"}, {label: "P99", num: true}, {label: "Seeds", num: true}], rows: rows.map(r => [r.label, info.fmt(r.value), String(r.tipRows[1][1])]), caption: "Ablation P99"}), wide: true}));
      const pairs = a.paired_p99.filter(p => p.baseline === "jaco-x" && p.workload && ai.sizes.includes(p.size));
      if (pairs.length) {
        const fr = pairs.filter(p => p.size === size && (w === "*" || p.workload === w)).sort((x, y) => x.treatment.localeCompare(y.treatment) || x.workload.localeCompare(y.workload))
          .map(p => ({label: `${p.treatment}, ${p.workload}`, med: p.median_p99_delta_us, lo: p.ci95_low, hi: p.ci95_high, verdict: KX.verdict(p), n: p.n}));
        if (fr.length) host.append(KX.panel({title: "Ablation against the full jaco-x, paired", note: "Positive means removing the part made P99 worse. The dashed line is no difference; the axis is symmetric-logarithmic.",
          legend: KX.legend([["v-better", "Removal helped", "dot"], ["v-worse", "Removal hurt", "dot"], ["v-inconclusive", "Inconclusive", "ring"]]),
          chart: KX.chart.forest(h("div", {class: "chart-host"}), {rows: fr}),
          table: KX.table({cols: [{label: "Variant and workload"}, {label: "Median difference", num: true}, {label: "95% low", num: true}, {label: "95% high", num: true}, {label: "Verdict"}], rows: fr.map(r => [r.label, KX.fmt.us(r.med), KX.fmt.us(r.lo), KX.fmt.us(r.hi), r.verdict]), caption: "Ablation pairs"}), wide: true}));
      }
    }
    // contention
    if (run.profiles.contention) {
      const c = await KX.profileSummary("contention");
      const ci = KX.index(c);
      const w = filters.workload === "*" || ci.workloads.includes(filters.workload) ? filters.workload : "*";
      const size = ci.sizes.includes(filters.size) ? filters.size : ci.sizes[0];
      const kinds = [["none", "No load", "c-none"], ["cpu", "CPU load", "c-cpu"], ["memory", "Memory load", "c-mem"]];
      const bases = [...new Set(ci.variants.map(baseOf))];
      const rows = bases.map(b => ({label: b, values: Object.fromEntries(kinds.map(([k]) => { const r = ci.value("p99_us", b + "@" + k, w, size); return [k, r ? r.v : null]; }))}))
        .filter(r => Object.values(r.values).some(Number.isFinite));
      const info = KX.metricInfo("p99_us");
      if (rows.length) host.append(h("h2", {class: "group-title", text: "System load"}),
        KX.panel({title: "P99 with a helper process loading the machine", note: `Lower is better. A separate process adds CPU or memory pressure while the policy runs. ${w === "*" ? "Median of the per-workload medians" : w + " workload"} at ${KX.sizeLabel(size)}.`,
          legend: KX.legend(kinds.map(([, label, cls]) => [cls, label])),
          chart: KX.chart.groups(h("div", {class: "chart-host"}), {rows, defs: kinds.map(([key, label, cls]) => ({key, label, cls})), fmt: info.fmt}),
          table: KX.table({cols: [{label: "Policy"}, ...kinds.map(([, l]) => ({label: l, num: true}))], rows: rows.map(r => [r.label, ...kinds.map(([k]) => info.fmt(r.values[k]))]), caption: "P99 under load"}), wide: true}));
    }
  }
});
})();
