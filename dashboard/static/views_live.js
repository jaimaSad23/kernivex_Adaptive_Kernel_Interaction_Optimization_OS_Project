(()=>{
"use strict";
// Views that are not built from the analyzer's summaries: the live experiment lab, the log-processing app and the evidence page.
const KX = window.KX;
const h = KX.h;

// ---------- experiment lab ----------
// These lists must match dashboard/runner.py; a unit test compares them.
const MODES = ["static", "fixed", "queue-adaptive", "drab", "threshold-migration", "camo", "independent", "jaco", "predictive", "jaco-x"];
const TRANSPORTS = ["pipe", "socket", "shm"];
const WORKLOADS = ["steady", "bursty", "mixed", "alternating", "deadline", "slow-consumer"];
const CONTENTION = ["none", "cpu", "memory"];
const ABLATIONS = ["none", "no-notify", "no-uncertainty", "no-prediction", "no-migration", "no-hysteresis"];
const MODE_NOTES = {
  "static": "Fixed transport, one message per submission. The baseline every other policy is compared with.",
  "fixed": "Fixed batch size and maximum wait time.",
  "queue-adaptive": "Batch size follows how many messages are waiting. No timer, so the wait time is forced to 0.",
  "drab": "Adaptive batching policy.",
  "threshold-migration": "Moves to another IPC transport when load crosses a threshold.",
  "camo": "Model-based batching that uses the calibration table.",
  "independent": "Batching and transport are chosen by separate controllers.",
  "jaco": "Chooses transport, batch size, dispatch timing and queue depth together.",
  "predictive": "Joint control plus a workload forecast.",
  "jaco-x": "Predictive control plus uncertainty estimates. The only policy that supports ablations."
};
const NUM = {messages: [1000, 200000, 20000], size: [1, 16344, 256], seed: [0, 1000000, 1], batch: [1, 128, 16], max_wait_us: [0, 100000, 500], lines: [1000, 200000, 20000]};
const lab = KX.state.lab = {kind: "bench", mode: "static", transport: "pipe", workload: "steady", contention: "none", ablation: "none",
  messages: 20000, size: 256, seed: 1, batch: 16, max_wait_us: 500, lines: 20000};

const stat = (label, value, wide) => h("div", {class: "stat" + (wide ? " wide" : "")}, h("dd", {text: value}), h("dt", {text: label}));
const resultGroups = r => {
  const f = KX.fmt;
  const throughput = r.throughput_msgs_per_s ?? r.throughput_lines_per_s;
  const unit = r.throughput_lines_per_s !== undefined && r.throughput_msgs_per_s === undefined ? "lines" : "messages";
  return [
    ["Latency", [["P50", f.us(r.p50)], ["P95", f.us(r.p95)], ["P99", f.us(r.p99)], ["Maximum", f.us(r.max)], ["Deadline misses", f.int(r.deadline_misses)]]],
    ["Throughput", [[unit + " per second", f.compact(throughput)], ["Elapsed", f.s(r.elapsed_s)], [unit + " delivered", f.int(r.messages)]]],
    ["Resource consumption", [["CPU time", f.ms(r.cpu_ms)], ["Buffer peak", f.bytes(r.buffer_peak_bytes)]]],
    ["Communication", [["Submissions per message", f.per(r.submissions_per_msg)], ["Notifications per message", f.per(r.notifications_per_msg)], ["Win32 calls per message", f.per(r.win32_calls_per_msg)], ["Mean batch", f.per(r.mean_batch_messages)]]],
    ["Optimization decisions", [["Controller decisions", f.int(r.decisions)], ["Final batch size", f.int(r.final_batch)], ["Final wait", f.us(r.final_wait_us)], ["Controller time", f.us(r.controller_us)],
      ["Deadline guard flushes", f.int(r.deadline_guard_flushes)], ["Migrations", f.int(r.migrations)], ["Rollbacks", f.int(r.rollbacks)], ["Migration pause", f.us(r.migration_pause_us)], ["Transport at end", f.text(r.transport_end)]]]
  ];
};

KX.register("lab", {
  nav: "Run an experiment", title: "Run an experiment",
  lede: "Start one native benchmark or one log-processing run on this machine and read its latency, resource use, communication counts and controller decisions. One run at a time; every field is checked against a fixed list.",
  async render(host) {
    const ctl = {};
    const sel = (id, list, key) => { ctl[key] = KX.select(id, list, lab[key], v => { lab[key] = v; apply(); }); return ctl[key]; };
    const num = (id, key) => { const [lo, hi] = NUM[key];
      ctl[key] = h("input", {id, type: "number", min: lo, max: hi, step: 1, value: lab[key], inputmode: "numeric"});
      ctl[key].addEventListener("input", () => { lab[key] = ctl[key].value === "" ? NaN : Number(ctl[key].value); });
      return ctl[key]; };
    const kindBtn = (v, text) => h("button", {type: "button", "data-kind": v, "aria-pressed": String(lab.kind === v), text, onclick: () => { lab.kind = v; apply(); }});
    const kindSeg = h("div", {class: "seg", role: "group", "aria-label": "Program", id: "r_kind"}, kindBtn("bench", "Benchmark"), kindBtn("demo", "Log processing"));
    const note = h("p", {class: "mode-note", id: "r_note"});
    const status = h("p", {id: "r_status", class: "run-status", role: "status", "aria-live": "polite", text: "Ready."});
    const start = h("button", {type: "button", id: "r_start", class: "primary", text: "Start run"});
    const cancel = h("button", {type: "button", id: "r_cancel", class: "ghost", text: "Cancel run", disabled: true});
    const fields = {
      mode: KX.field("r_mode", "Policy", sel("r_mode", MODES, "mode")),
      transport: KX.field("r_transport", "IPC transport", sel("r_transport", TRANSPORTS, "transport")),
      workload: KX.field("r_workload", "Workload", sel("r_workload", WORKLOADS, "workload")),
      size: KX.field("r_size", "Payload size (bytes)", num("r_size", "size")),
      messages: KX.field("r_messages", "Messages", num("r_messages", "messages")),
      lines: KX.field("r_lines", "Log lines", num("r_lines", "lines")),
      batch: KX.field("r_batch", "Batch size", num("r_batch", "batch")),
      wait: KX.field("r_max_wait_us", "Maximum wait (µs)", num("r_max_wait_us", "max_wait_us")),
      seed: KX.field("r_seed", "Seed", num("r_seed", "seed")),
      contention: KX.field("r_contention", "System load", sel("r_contention", CONTENTION, "contention")),
      ablation: KX.field("r_ablation", "Ablation", sel("r_ablation", ABLATIONS, "ablation"), "Only with jaco-x.")
    };
    const apply = () => {
      if (lab.mode !== "jaco-x") { lab.ablation = "none"; ctl.ablation.value = "none"; }
      ctl.ablation.disabled = lab.mode !== "jaco-x";
      ctl.batch.disabled = lab.mode === "static";
      ctl.max_wait_us.disabled = lab.mode === "static" || lab.mode === "queue-adaptive";
      for (const k of ["workload", "size", "messages"]) fields[k].hidden = lab.kind === "demo";
      fields.lines.hidden = lab.kind !== "demo";
      kindSeg.querySelectorAll("button").forEach(b => b.setAttribute("aria-pressed", String(b.dataset.kind === lab.kind)));
      note.textContent = MODE_NOTES[lab.mode] || "";
    };
    const form = h("form", {id: "runform", class: "lab-form", onsubmit: e => e.preventDefault()},
      h("div", {class: "form-grid"}, kindSeg, fields.mode, fields.transport, fields.workload, fields.size, fields.messages, fields.lines, fields.batch, fields.wait, fields.seed, fields.contention, fields.ablation),
      note, h("div", {class: "actions"}, start, cancel), status);
    ctl.max_wait_us = ctl.max_wait_us || ctl.wait;
    // controls are keyed by payload name; the wait field was created under "max_wait_us"
    apply();
    const live = h("div", {class: "live", id: "live"});
    const history = h("div", {class: "history", id: "r_history"});
    host.append(h("div", {class: "lab"}, h("section", {class: "panel"}, h("div", {class: "panel-head"}, h("h2", {text: "Settings"})), form), live), history);

    const payload = () => {
      const body = {kind: lab.kind, mode: lab.mode, transport: lab.transport, contention: lab.contention, ablation: lab.ablation};
      const keys = lab.kind === "demo" ? ["seed", "batch", "max_wait_us", "lines"] : ["seed", "batch", "max_wait_us", "size", "messages"];
      for (const k of keys) body[k] = Number(lab[k]);
      if (lab.kind === "bench") body.workload = lab.workload;
      return body;
    };
    const validate = () => {
      const keys = lab.kind === "demo" ? ["seed", "batch", "max_wait_us", "lines"] : ["seed", "batch", "max_wait_us", "size", "messages"];
      for (const k of keys) { const v = Number(lab[k]); const [lo, hi] = NUM[k];
        if (!Number.isInteger(v) || v < lo || v > hi) return `${k.replace(/_/g, " ")} must be a whole number from ${lo} to ${hi}.`; }
      return null;
    };
    const paint = snap => {
      const running = snap.state === "running";
      start.disabled = running; cancel.disabled = !running;
      if (running) status.textContent = `Run #${snap.id} is running (${snap.request.mode}, ${snap.request.transport}). Runs stop after five minutes.`;
      else if (snap.state === "done") status.textContent = `Run #${snap.id} finished. Integrity check passed.`;
      else if (snap.state === "failed") status.textContent = `Run #${snap.id} failed: ${snap.error}`;
      else if (snap.state === "cancelled") status.textContent = `Run #${snap.id} was cancelled.`;
      status.classList.toggle("error", snap.state === "failed");
      KX.clear(live);
      if (snap.state === "done" && snap.result) {
        live.append(h("section", {class: "panel measures"}, h("div", {class: "panel-head"}, h("div", null, h("h2", {text: `Result of run #${snap.id}`}),
          h("p", {class: "note", text: `${snap.request.mode} on ${snap.request.transport}` + (snap.request.workload ? `, ${snap.request.workload}` : ", log processing") + `, seed ${snap.request.seed}`}))),
          resultGroups(snap.result).map(([title, items]) => h("div", {class: "m-group"}, h("h3", {text: title}), h("dl", {class: "stats"}, items.map(([k, v]) => stat(k, v)))))));
      } else if (snap.state === "running") {
        live.append(h("section", {class: "panel waiting"}, h("h2", {text: "Measuring"}), h("p", {class: "note", text: "The native program is running. Results appear here when it finishes."})));
      } else if (snap.state === "failed") {
        live.append(h("section", {class: "panel waiting"}, h("h2", {text: "The run did not complete"}), h("p", {class: "note", text: snap.error || "Unknown error."})));
      } else {
        live.append(h("section", {class: "panel waiting"}, h("h2", {text: "No result yet"}), h("p", {class: "note", text: "Choose settings and start a run. Results show latency, CPU, buffer memory, calls per message and what the controller decided."})));
      }
      const done = (snap.history || []).filter(r => r.state === "done" && r.result && Number.isFinite(r.result.p99));
      KX.clear(history);
      if (done.length) {
        const rows = done.map(r => ({label: `#${r.id} ${r.request.mode}, ${r.request.transport}`, value: r.result.p99, family: KX.family(r.request.mode === "static" ? "static-" + r.request.transport : r.request.mode),
          tipRows: [["P99", KX.fmt.us(r.result.p99)], ["throughput", KX.fmt.compact(r.result.throughput_msgs_per_s ?? r.result.throughput_lines_per_s) + "/s"], ["kind", r.kind]]}));
        history.append(KX.panel({title: "Recent runs", note: "P99 latency of the last finished runs in this session. Lower is better. Different workloads and sizes are not comparable with each other.",
          chart: KX.chart.bars(h("div", {class: "chart-host"}), {rows, fmt: KX.fmt.us, unitNote: "P99 latency"}),
          table: KX.table({cols: [{label: "Run"}, {label: "Program"}, {label: "Policy"}, {label: "Workload"}, {label: "P99", num: true}, {label: "Per second", num: true}],
            rows: done.map(r => [`#${r.id}`, r.kind, r.request.mode + " on " + r.request.transport, r.request.workload || "log lines", KX.fmt.us(r.result.p99), KX.fmt.compact(r.result.throughput_msgs_per_s ?? r.result.throughput_lines_per_s)]), caption: "Recent runs"}), wide: true}));
      }
    };
    const poll = async () => {
      try {
        const snap = await KX.api("/api/run");
        paint(snap);
        if (snap.state === "running") KX.state.timer = setTimeout(poll, 700);
      } catch (e) { status.textContent = "Cannot reach the dashboard server: " + e.message; status.classList.add("error"); }
    };
    start.addEventListener("click", async () => {
      const problem = validate();
      if (problem) { status.textContent = problem; status.classList.add("error"); return; }
      status.classList.remove("error"); status.textContent = "Starting…"; start.disabled = true;
      try {
        await KX.api("/api/run", {method: "POST", headers: {"Content-Type": "application/json", "X-Kernivex-Request": "1"}, body: JSON.stringify(payload())});
        poll();
      } catch (e) { start.disabled = false; status.textContent = e.message; status.classList.add("error"); }
    });
    cancel.addEventListener("click", async () => {
      try { await KX.api("/api/run/cancel", {method: "POST", headers: {"Content-Type": "application/json", "X-Kernivex-Request": "1"}, body: "{}"}); } catch (e) { status.textContent = e.message; }
      poll();
    });
    poll();
  }
});

// ---------- log-processing application (RQ5) ----------
const verdictText = v => (v === "better" ? "✓ better" : v === "worse" ? "✕ worse" : "– inconclusive");
KX.register("app", {
  nav: "Log-processing app", title: "Log-processing application",
  lede: "The same web-server log analysis run through each static transport and each adaptive policy. The application's answers are identical every time; only time and message latency change.",
  async render(host) {
    const list = await KX.data.demos().catch(() => []);
    if (!list.length) { host.append(KX.empty("No application comparison stored", "Run scripts/run_final_evaluation.ps1 to produce results/curated/<run>/RQ5-demo/summary.json, then reload.")); return; }
    const run = KX.state.run;
    const item = list.find(d => d.group === run.key) || list[0];
    const d = await KX.data.demo(item.name);
    const names = KX.sortVariants(Object.keys(d.variants));
    host.append(h("p", {class: "fine", text: `Source: ${item.name}` + (item.group !== run.key ? " (not from the selected result set)" : "") + `. ${Array.isArray(d.seeds) ? d.seeds.length : d.seeds} seeds per variant.`}));
    host.append(KX.familyLegend());
    const mk = (title, note, key, fmt, better) => {
      const rows = names.map(n => ({label: n, value: d.variants[n][key], family: KX.family(n), tipRows: [[title, fmt(d.variants[n][key])], ["runs", String(d.variants[n].runs)]]}))
        .filter(r => Number.isFinite(r.value)).sort((a, b) => better === "low" ? a.value - b.value : b.value - a.value);
      return KX.panel({title, note, chart: KX.chart.bars(h("div", {class: "chart-host"}), {rows, fmt, unitNote: title}),
        table: KX.table({cols: [{label: "Variant"}, {label: title, num: true}, {label: "Runs", num: true}], rows: rows.map(r => [r.label, fmt(r.value), String(r.tipRows[1][1])]), caption: title})});
    };
    host.append(h("div", {class: "grid2"},
      mk("Time to process the log", "Median over seeds. Lower is better.", "elapsed_s", KX.fmt.s, "low"),
      mk("P99 message latency", "Median over seeds. Lower is better.", "p99_us", KX.fmt.us, "low"),
      mk("Lines per second", "Median over seeds. Higher is better.", "lines_per_s", KX.fmt.compact, "high")));
    const order = (a, b) => KX.variantRank(a.baseline) - KX.variantRank(b.baseline) || KX.variantRank(a.treatment) - KX.variantRank(b.treatment);
    const comps = [...d.comparisons].sort(order);
    const cell = c => c ? `${verdictText(c.verdict)}, ${KX.fmt.ratio(c.median_ratio)} (${KX.fmt.ratio(c.ci_low)} to ${KX.fmt.ratio(c.ci_high)})` : "n/a";
    host.append(h("section", {class: "panel wide"}, h("div", {class: "panel-head"}, h("div", null, h("h2", {text: "Treatment against baseline"}),
      h("p", {class: "note", text: "A ratio below 1× means the treatment is faster or has lower P99 latency. Verdicts come from the stored 95% interval: better or worse only when the interval stays on one side of 1×."}))),
      KX.table({cols: [{label: "Treatment"}, {label: "Baseline"}, {label: "Paired seeds", num: true}, {label: "Time"}, {label: "P99 latency"}],
        rows: comps.map(c => [c.treatment, c.baseline, String(c.pairs), cell(c.elapsed_s), cell(c.p99_us)]), caption: "Paired comparisons"})));
    if (typeof d.note === "string") host.append(h("p", {class: "fine", text: "Note stored with the result: " + d.note}));
  }
});

// ---------- platform and evidence ----------
const shortHash = s => (typeof s === "string" ? s.slice(0, 16) + "…" : "n/a");
KX.register("evidence", {
  nav: "Platform and evidence", title: "Platform and evidence",
  lede: "The machine and Windows features the results depend on, what could not be measured, and the fingerprints that tie each result file to one build and one calibration.",
  async render(host) {
    const p = await KX.data.platform().catch(() => ({}));
    const sys = p.capabilities && p.capabilities.system;
    if (sys) host.append(h("div", {class: "facts"},
      h("div", {class: "fact"}, h("p", {class: "fact-v", text: `Windows ${sys.windows_display_version || ""} build ${sys.windows_build}`}), h("p", {class: "fact-k", text: "operating system"})),
      h("div", {class: "fact"}, h("p", {class: "fact-v", text: String(sys.logical_processors)}), h("p", {class: "fact-k", text: "logical processors"})),
      h("div", {class: "fact"}, h("p", {class: "fact-v", text: KX.fmt.bytes(sys.total_physical_memory_bytes)}), h("p", {class: "fact-k", text: "physical memory"})),
      h("div", {class: "fact"}, h("p", {class: "fact-v", text: sys.elevated ? "Administrator" : "Standard user"}), h("p", {class: "fact-k", text: "rights used for measuring"}))));
    if (p.capabilities) {
      const probes = p.capabilities.probes || [];
      host.append(KX.panel({title: "Windows features probed", note: "Each feature the runtime uses was tried on this machine before measuring. Optional features can be absent without stopping the project.",
        chart: h("ul", {class: "probes"}, probes.map(x => h("li", {class: "probe " + (x.status === "supported" ? "ok" : "bad")}, h("span", {class: "mark-icon", "aria-hidden": "true", text: x.status === "supported" ? "✓" : "✕"}),
          h("span", {text: x.title || x.id}), h("span", {class: "fine", text: x.status + (x.optional ? " (optional)" : "")})))),
        table: KX.table({cols: [{label: "Feature"}, {label: "Status"}, {label: "Optional"}], rows: probes.map(x => [x.title || x.id, x.status, x.optional ? "yes" : "no"]), caption: "Capability probes"}), wide: true}));
    }
    const etw = p.etw;
    host.append(h("section", {class: "panel wide limit"}, h("div", {class: "panel-head"}, h("div", null, h("h2", {text: "What could not be measured"}),
      h("p", {class: "note", text: etw ? `Kernel event tracing (ETW) status: ${etw.status}. The trace session could not start at the "${etw.stage}" step (Windows error ${etw.win32_code}, access denied).` : "No ETW report is stored with this result set."}))),
      h("p", {text: "System-call and context-switch counts need a kernel trace session, and Windows only starts one for administrators. This project runs without administrator rights by design, so those two counters are reported as unavailable. Communication cost is reported with the Win32 calls the runtime makes itself, submissions per message and notifications per message instead."})));
    const run = KX.state.run;
    const rows = [];
    for (const [profile, itemInfo] of Object.entries(run.profiles)) {
      const s = await KX.data.summary(itemInfo.name).catch(() => null);
      if (!s) continue;
      const n = x => (Array.isArray(x) ? x.length : x === undefined ? "n/a" : String(x));
      rows.push([profile, `${s.accepted} of ${s.expected}`, s.complete ? "yes" : "no", n(s.issues), n(s.interrupted_attempts), shortHash(s.executable_sha256), shortHash(s.calibration_sha256), String(s.power_mode ?? "n/a")]);
    }
    if (rows.length) host.append(KX.panel({title: "Result provenance", note: "Hashes are the start of the SHA-256 of the benchmark executable and the calibration table used for the runs. Equal hashes mean the same build and the same calibration.",
      chart: KX.table({cols: [{label: "Profile"}, {label: "Accepted"}, {label: "Complete"}, {label: "Issues", num: true}, {label: "Interrupted attempts", num: true}, {label: "Executable"}, {label: "Calibration"}, {label: "Power mode"}], rows, caption: "Provenance"}), wide: true}));
  }
});
})();
