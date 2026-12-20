(()=>{
"use strict";
// Charts for the results desk: inline SVG and HTML, no libraries (the page's content security policy allows only own scripts).
// Rules followed: thin marks, one axis, hairline grid, tooltips and keyboard focus on every mark, a table view for every chart,
// and all labels inserted as text (names come from result files and are never trusted as markup).
const KX = window.KX;
const h = KX.h;

// ---------- tooltip ----------
const tip = () => document.getElementById("tip");
KX.tip = {
  show(title, rows, x, y) {
    const el = tip();
    if (!el) return;
    el.replaceChildren(h("p", {class: "tip-title", text: title}),
      ...rows.map(([k, v]) => h("p", {class: "tip-row"}, h("span", {class: "tip-v", text: v}), h("span", {class: "tip-k", text: k}))));
    el.hidden = false;
    const w = el.offsetWidth || 180, hgt = el.offsetHeight || 60;
    const left = Math.min(Math.max(8, x + 14), Math.max(8, window.innerWidth - w - 8));
    const top = Math.min(Math.max(8, y + 14), Math.max(8, window.innerHeight - hgt - 8));
    el.style.setProperty("left", left + "px");
    el.style.setProperty("top", top + "px");
  },
  hide() { const el = tip(); if (el) el.hidden = true; }
};
const hover = (el, title, rows) => {
  const move = e => KX.tip.show(title, rows, e.clientX, e.clientY);
  el.addEventListener("pointerenter", move);
  el.addEventListener("pointermove", move);
  el.addEventListener("pointerleave", KX.tip.hide);
  el.addEventListener("focus", () => { const r = el.getBoundingClientRect(); KX.tip.show(title, rows, r.left + r.width / 2, r.top + r.height / 2); });
  el.addEventListener("blur", KX.tip.hide);
};

// ---------- scales ----------
const niceStep = raw => {
  const p = Math.pow(10, Math.floor(Math.log10(raw)));
  const f = raw / p;
  return (f <= 1 ? 1 : f <= 2 ? 2 : f <= 2.5 ? 2.5 : f <= 5 ? 5 : 10) * p;
};
KX.ticks = (max, count = 4) => {
  if (!(max > 0)) return [0, 1];
  const step = niceStep(max / count);
  const out = [];
  for (let v = 0; v < max + step * 0.999; v += step) out.push(Number(v.toPrecision(12)));
  return out;
};
const symlog = (x, c = 50) => Math.sign(x) * Math.log10(1 + Math.abs(x) / c);

// ---------- mounting (redraw on resize) ----------
KX.mount = (host, draw) => {
  let last = -1;
  const run = () => {
    const w = Math.floor(host.clientWidth);
    if (w < 240 || w === last) return;
    last = w;
    host.replaceChildren(draw(w));
  };
  if (typeof ResizeObserver === "function") new ResizeObserver(run).observe(host);
  else host.replaceChildren(draw(host.clientWidth > 240 ? host.clientWidth : 720));
  return host;
};

const S = (tag, attrs, ...kids) => h("svg:" + tag, attrs, ...kids);
const roundedEnd = (x, y, w, hgt, r) => { // bar that grows right from a square baseline, rounded data end
  const rr = Math.min(r, w, hgt / 2);
  return `M${x},${y}H${x + w - rr}Q${x + w},${y} ${x + w},${y + rr}V${y + hgt - rr}Q${x + w},${y + hgt} ${x + w - rr},${y + hgt}H${x}Z`;
};
const textWidth = (s, px = 12.5) => s.length * px * 0.56;

// ---------- horizontal bars with optional IQR whisker and reference line ----------
// rows: [{label, value, lo, hi, family, cls, tipRows}]. fmt formats the value. ref: {value, label}.
KX.chart = {};
KX.chart.bars = (host, {rows, fmt, ref, unitNote}) => KX.mount(host, width => {
  const rowH = 30, barH = 16;
  const padL = Math.min(200, Math.max(96, Math.max(...rows.map(r => textWidth(r.label))) + 14));
  const padR = Math.max(70, Math.max(...rows.map(r => textWidth(fmt(r.value)))) + 16);
  const padT = ref ? 22 : 6, padB = 26;
  const maxV = Math.max(...rows.map(r => Math.max(r.hi || 0, r.value || 0)), 0) * 1.02;
  const ticks = KX.ticks(maxV, width < 560 ? 3 : 5);
  const top = ticks[ticks.length - 1] || 1;
  const x = v => padL + (v / top) * (width - padL - padR);
  const height = padT + rows.length * rowH + padB;
  const svg = S("svg", {class: "chart", width, height, viewBox: `0 0 ${width} ${height}`, role: "img", "aria-label": unitNote || "Bar chart"});
  for (const t of ticks) {
    svg.append(S("line", {class: "grid", x1: x(t), x2: x(t), y1: padT, y2: height - padB}));
    svg.append(S("text", {class: "axis-text", x: x(t), y: height - 8, "text-anchor": "middle", text: t === 0 ? "0" : fmt(t)}));
  }
  svg.append(S("line", {class: "base", x1: padL, x2: padL, y1: padT, y2: height - padB}));
  rows.forEach((r, i) => {
    const y = padT + i * rowH;
    const g = S("g", {class: "mark", tabindex: 0, role: "img", "aria-label": `${r.label}: ${fmt(r.value)}`});
    g.append(S("rect", {class: "hit", x: 0, y, width, height: rowH}));
    g.append(S("text", {class: "row-label", x: padL - 8, y: y + rowH / 2 + 4, "text-anchor": "end", text: r.label}));
    const w = Math.max(1.5, x(r.value || 0) - padL);
    g.append(S("path", {class: "bar f-" + (r.family || "adaptive"), d: roundedEnd(padL, y + (rowH - barH) / 2, w, barH, 4)}));
    let end = padL + w;
    if (Number.isFinite(r.lo) && Number.isFinite(r.hi)) {
      const cy = y + rowH / 2;
      g.append(S("line", {class: "whisker", x1: x(r.lo), x2: x(r.hi), y1: cy, y2: cy}));
      g.append(S("line", {class: "whisker", x1: x(r.lo), x2: x(r.lo), y1: cy - 4, y2: cy + 4}));
      g.append(S("line", {class: "whisker", x1: x(r.hi), x2: x(r.hi), y1: cy - 4, y2: cy + 4}));
      end = Math.max(end, x(r.hi));
    }
    g.append(S("text", {class: "value-label", x: end + 8, y: y + rowH / 2 + 4, text: fmt(r.value)}));
    hover(g, r.label, r.tipRows || [[unitNote || "value", fmt(r.value)]]);
    svg.append(g);
  });
  if (ref && Number.isFinite(ref.value)) {
    svg.append(S("line", {class: "ref", x1: x(ref.value), x2: x(ref.value), y1: padT - 4, y2: height - padB}));
    const anchor = x(ref.value) > width * 0.7 ? "end" : "start";
    svg.append(S("text", {class: "ref-text", x: x(ref.value) + (anchor === "end" ? -5 : 5), y: 11, "text-anchor": anchor, text: ref.label}));
  }
  return svg;
});

// ---------- forest plot for paired P99 differences (symmetric-log axis) ----------
// rows: [{label, med, lo, hi, verdict, n}]
KX.chart.forest = (host, {rows}) => KX.mount(host, width => {
  const rowH = 30;
  const padL = Math.min(270, Math.max(110, Math.max(...rows.map(r => textWidth(r.label))) + 14)), padR = 128, padT = 8, padB = 44;
  const all = rows.flatMap(r => [r.lo, r.hi, r.med, 0]);
  const tMin = symlog(Math.min(...all)) * 1.06, tMax = symlog(Math.max(...all)) * 1.06;
  const span = (tMax - tMin) || 1;
  const x = v => padL + ((symlog(v) - tMin) / span) * (width - padL - padR);
  const height = padT + rows.length * rowH + padB;
  const svg = S("svg", {class: "chart", width, height, viewBox: `0 0 ${width} ${height}`, role: "img", "aria-label": "Paired P99 differences with 95% intervals"});
  const marks = [-1e6, -1e5, -1e4, -1e3, -100, 0, 100, 1e3, 1e4, 1e5, 1e6].filter(v => symlog(v) >= tMin && symlog(v) <= tMax);
  for (const t of marks) {
    svg.append(S("line", {class: "grid", x1: x(t), x2: x(t), y1: padT, y2: height - padB}));
    svg.append(S("text", {class: "axis-text", x: x(t), y: height - padB + 16, "text-anchor": "middle", text: t === 0 ? "0" : (t > 0 ? "+" : "−") + KX.fmt.us(Math.abs(t))}));
  }
  svg.append(S("text", {class: "axis-text", x: padL, y: height - 6, text: "← treatment has lower P99 (better)"}));
  svg.append(S("text", {class: "axis-text", x: width - padR, y: height - 6, "text-anchor": "end", text: "treatment has higher P99 (worse) →"}));
  svg.append(S("line", {class: "ref", x1: x(0), x2: x(0), y1: padT, y2: height - padB}));
  rows.forEach((r, i) => {
    const y = padT + i * rowH, cy = y + rowH / 2;
    const g = S("g", {class: "mark", tabindex: 0, role: "img", "aria-label": `${r.label}: median ${KX.fmt.us(r.med)}, ${r.verdict}`});
    g.append(S("rect", {class: "hit", x: 0, y, width, height: rowH}));
    g.append(S("text", {class: "row-label", x: padL - 8, y: cy + 4, "text-anchor": "end", text: r.label}));
    g.append(S("line", {class: "ci v-" + r.verdict, x1: x(r.lo), x2: x(r.hi), y1: cy, y2: cy}));
    g.append(S("circle", {class: "dot v-" + r.verdict + (r.verdict === "inconclusive" ? " hollow" : ""), cx: x(r.med), cy, r: 5}));
    const glyph = r.verdict === "better" ? "✓ better" : r.verdict === "worse" ? "✕ worse" : "– inconclusive";
    g.append(S("text", {class: "value-label", x: width - padR + 14, y: cy + 4, text: glyph}));
    hover(g, r.label, [["median difference", (r.med > 0 ? "+" : "") + KX.fmt.us(r.med)], ["95% interval", `${KX.fmt.us(r.lo)} to ${KX.fmt.us(r.hi)}`], ["paired seeds", String(r.n)], ["verdict", r.verdict]]);
    svg.append(g);
  });
  return svg;
});

// ---------- latency ladder: P50, P95 and P99 per row (ordinal shades of one hue) ----------
KX.chart.ladder = (host, {rows}) => KX.mount(host, width => {
  const rowH = 30;
  const padL = Math.min(200, Math.max(96, Math.max(...rows.map(r => textWidth(r.label))) + 14)), padR = 84, padT = 6, padB = 26;
  const ticks = KX.ticks(Math.max(...rows.map(r => r.p99 || 0)) * 1.02, width < 560 ? 3 : 5);
  const top = ticks[ticks.length - 1] || 1;
  const x = v => padL + (v / top) * (width - padL - padR);
  const height = padT + rows.length * rowH + padB;
  const svg = S("svg", {class: "chart", width, height, viewBox: `0 0 ${width} ${height}`, role: "img", "aria-label": "P50, P95 and P99 latency per policy"});
  for (const t of ticks) {
    svg.append(S("line", {class: "grid", x1: x(t), x2: x(t), y1: padT, y2: height - padB}));
    svg.append(S("text", {class: "axis-text", x: x(t), y: height - 8, "text-anchor": "middle", text: t === 0 ? "0" : KX.fmt.us(t)}));
  }
  rows.forEach((r, i) => {
    const y = padT + i * rowH, cy = y + rowH / 2;
    const g = S("g", {class: "mark", tabindex: 0, role: "img", "aria-label": `${r.label}: P50 ${KX.fmt.us(r.p50)}, P95 ${KX.fmt.us(r.p95)}, P99 ${KX.fmt.us(r.p99)}`});
    g.append(S("rect", {class: "hit", x: 0, y, width, height: rowH}));
    g.append(S("text", {class: "row-label", x: padL - 8, y: cy + 4, "text-anchor": "end", text: r.label}));
    g.append(S("line", {class: "stem", x1: x(r.p50), x2: x(r.p99), y1: cy, y2: cy}));
    for (const k of ["p99", "p95", "p50"]) g.append(S("circle", {class: "dot m-" + k, cx: x(r[k]), cy, r: 5}));
    g.append(S("text", {class: "value-label", x: x(r.p99) + 10, y: cy + 4, text: KX.fmt.us(r.p99)}));
    hover(g, r.label, [["P50", KX.fmt.us(r.p50)], ["P95", KX.fmt.us(r.p95)], ["P99", KX.fmt.us(r.p99)]]);
    svg.append(g);
  });
  return svg;
});

// ---------- grouped bars: several thin bars per row, one per series key ----------
// defs: [{key, label, cls}]; rows: [{label, values: {key: number|null}}]
KX.chart.groups = (host, {rows, defs, fmt}) => KX.mount(host, width => {
  const barH = 10, gap = 2, pad = 10;
  const rowH = defs.length * (barH + gap) + pad * 2;
  const padL = Math.min(200, Math.max(96, Math.max(...rows.map(r => textWidth(r.label))) + 14)), padR = 70, padT = 4, padB = 26;
  const ticks = KX.ticks(Math.max(...rows.flatMap(r => defs.map(d => r.values[d.key] || 0))) * 1.02, width < 560 ? 3 : 5);
  const top = ticks[ticks.length - 1] || 1;
  const x = v => padL + (v / top) * (width - padL - padR);
  const height = padT + rows.length * rowH + padB;
  const svg = S("svg", {class: "chart", width, height, viewBox: `0 0 ${width} ${height}`, role: "img", "aria-label": "Grouped bars"});
  for (const t of ticks) {
    svg.append(S("line", {class: "grid", x1: x(t), x2: x(t), y1: padT, y2: height - padB}));
    svg.append(S("text", {class: "axis-text", x: x(t), y: height - 8, "text-anchor": "middle", text: t === 0 ? "0" : fmt(t)}));
  }
  rows.forEach((r, i) => {
    const y = padT + i * rowH;
    const g = S("g", {class: "mark", tabindex: 0, role: "img", "aria-label": r.label + ": " + defs.map(d => `${d.label} ${fmt(r.values[d.key])}`).join(", ")});
    g.append(S("rect", {class: "hit", x: 0, y, width, height: rowH}));
    g.append(S("text", {class: "row-label", x: padL - 8, y: y + rowH / 2 + 4, "text-anchor": "end", text: r.label}));
    defs.forEach((d, j) => {
      const v = r.values[d.key];
      if (!Number.isFinite(v)) return;
      const by = y + pad + j * (barH + gap);
      g.append(S("path", {class: "bar " + d.cls, d: roundedEnd(padL, by, Math.max(1.5, x(v) - padL), barH, 4)}));
    });
    hover(g, r.label, defs.map(d => [d.label, fmt(r.values[d.key])]));
    svg.append(g);
  });
  svg.append(S("line", {class: "base", x1: padL, x2: padL, y1: padT, y2: height - padB}));
  return svg;
});

// ---------- heat table: rows x columns, colour = position inside the column ----------
// cells: Map "row|col" -> value. better: "low" | "high" | "none" decides which cell per column is outlined.
KX.chart.heat = ({rows, cols, cells, fmt, better, colLabel, onRowTip}) => {
  const table = h("table", {class: "heat"});
  table.append(h("thead", null, h("tr", null, h("th", {scope: "col", text: "Policy"}), ...cols.map(c => h("th", {scope: "col", text: colLabel ? colLabel(c) : c})))));
  const stats = {};
  for (const c of cols) {
    const vals = rows.map(r => cells.get(r + "|" + c)).filter(Number.isFinite);
    stats[c] = vals.length ? {min: Math.min(...vals), max: Math.max(...vals)} : null;
  }
  const body = h("tbody");
  for (const r of rows) {
    const tr = h("tr", null, h("th", {scope: "row", class: "heat-row f-text-" + KX.family(r), text: r}));
    for (const c of cols) {
      const v = cells.get(r + "|" + c);
      const s = stats[c];
      if (!Number.isFinite(v) || !s) { tr.append(h("td", {class: "heat-na", text: "n/a"})); continue; }
      const t = s.max > s.min ? (v - s.min) / (s.max - s.min) : 0;
      const best = better === "low" ? v === s.min : better === "high" ? v === s.max : false;
      tr.append(h("td", {class: "heat-cell" + (t > 0.65 ? " hi" : t > 0.55 ? " mid" : "") + (best ? " best" : ""), css: {"--t": t.toFixed(3)}, tabindex: 0, text: fmt(v),
        "aria-label": `${r}, ${colLabel ? colLabel(c) : c}: ${fmt(v)}${best ? ", best in column" : ""}`}));
    }
    body.append(tr);
  }
  table.append(body);
  return h("div", {class: "heat-wrap"}, table);
};

// ---------- tables, legend, panel ----------
KX.table = ({cols, rows, caption}) => {
  const t = h("table", {class: "data"});
  if (caption) t.append(h("caption", {class: "sr", text: caption}));
  t.append(h("thead", null, h("tr", null, cols.map(c => h("th", {scope: "col", class: c.num ? "num" : "", text: c.label})))));
  t.append(h("tbody", null, rows.map(r => h("tr", null, cols.map((c, i) => h(i === 0 ? "th" : "td", {scope: i === 0 ? "row" : null, class: c.num ? "num" : "", text: r[i]}))))));
  return h("div", {class: "table-wrap"}, t);
};
KX.legend = items => h("ul", {class: "legend"}, items.map(([cls, label, shape]) => h("li", null, h("span", {class: "key " + (shape || "sq") + " " + cls}), h("span", {text: label}))));
KX.familyLegend = () => KX.legend(KX.FAMILIES.map(([f, label]) => ["f-" + f, label]));

// A panel holds one chart (or any node) plus its table twin. title is plain text, note explains how to read it.
KX.panel = ({title, note, legend, chart, table, wide}) => {
  const body = h("div", {class: "panel-chart"}, chart);
  const tbl = h("div", {class: "panel-table", hidden: true}, table || h("p", {class: "fine", text: "No table for this panel."}));
  const bChart = h("button", {type: "button", "aria-pressed": "true", text: "Chart"});
  const bTable = h("button", {type: "button", "aria-pressed": "false", text: "Table"});
  const set = showTable => {
    body.hidden = showTable; tbl.hidden = !showTable;
    bChart.setAttribute("aria-pressed", String(!showTable)); bTable.setAttribute("aria-pressed", String(showTable));
    if (!showTable) window.dispatchEvent(new Event("resize"));
  };
  bChart.addEventListener("click", () => set(false));
  bTable.addEventListener("click", () => set(true));
  return h("section", {class: "panel" + (wide ? " wide" : "")},
    h("div", {class: "panel-head"},
      h("div", null, h("h2", {text: title}), note ? h("p", {class: "note", text: note}) : null),
      table ? h("div", {class: "seg", role: "group", "aria-label": title + " display"}, bChart, bTable) : null),
    legend || null, body, tbl);
};
KX.empty = (title, text) => h("div", {class: "empty"}, h("h2", {text: title}), h("p", {text}));
KX.field = (id, label, control, hint) => h("div", {class: "field"}, h("label", {for: id, text: label}), control, hint ? h("p", {class: "fine", text: hint}) : null);
KX.select = (id, options, value, onchange) => {
  const el = h("select", {id}, options.map(o => { const [v, t] = Array.isArray(o) ? o : [o, o]; return h("option", {value: v, text: t}); }));
  el.value = value;
  if (onchange) el.addEventListener("change", () => onchange(el.value));
  return el;
};
KX.filterRow = (...fields) => h("div", {class: "filters"}, fields);
})();
