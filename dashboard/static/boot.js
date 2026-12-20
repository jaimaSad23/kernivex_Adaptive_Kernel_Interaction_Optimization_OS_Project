(()=>{
"use strict";
// Navigation, result-set picker, theme and start-up. Loaded last so every view has registered itself.
const KX = window.KX;
const h = KX.h;
const $ = id => document.getElementById(id);
const NEEDS_RESULTS = id => id !== "lab";
let token = 0;

KX.show = async (id, moved) => {
  const def = KX.views[id] || KX.views[KX.order[0]];
  id = KX.order.find(k => KX.views[k] === def);
  clearTimeout(KX.state.timer);
  KX.state.view = id;
  const mine = ++token;
  for (const a of $("nav").querySelectorAll("a")) {
    if (a.dataset.view === id) a.setAttribute("aria-current", "page"); else a.removeAttribute("aria-current");
  }
  $("title").textContent = def.title;
  $("lede").textContent = def.lede;
  document.title = def.title + " - KERNIVEX results desk";
  const wasFocused = document.activeElement && document.activeElement.id && !moved ? document.activeElement.id : null;
  const next = h("div", {class: "view-body"});
  $("view").setAttribute("aria-busy", "true");
  try {
    if (NEEDS_RESULTS(id) && !KX.state.run) {
      next.append(KX.empty("No curated results found", "Run scripts/run_final_evaluation.ps1 (or the earlier M18 evaluation) so results/curated holds a summary.json, then reload this page. The experiment lab works without results."));
    } else await def.render(next);
  } catch (err) {
    next.replaceChildren(KX.empty("This view could not be drawn", String(err && err.message ? err.message : err)));
  }
  if (mine !== token) return; // a newer request replaced this one
  $("view").replaceChildren(next);
  $("view").setAttribute("aria-busy", "false");
  if (moved) $("title").focus({preventScroll: true});
  else if (wasFocused && $(wasFocused)) $(wasFocused).focus({preventScroll: true});
};

const runMeta = run => Object.entries(run.profiles).map(([p, it]) => `${p} ${KX.fmt.int(it.accepted)} of ${KX.fmt.int(it.expected)}`).join(", ");
const fillRuns = () => {
  const sel = $("runsel");
  sel.replaceChildren(...KX.state.runs.map(r => h("option", {value: r.key, text: r.key})));
  if (!KX.state.runs.length) { sel.replaceChildren(h("option", {value: "", text: "No results found"})); sel.disabled = true; $("runmeta").textContent = "results/curated is empty."; return; }
  sel.value = KX.state.run.key;
  $("runmeta").textContent = runMeta(KX.state.run) + " accepted";
};

const setTheme = theme => {
  KX.state.theme = theme;
  if (theme) document.documentElement.dataset.theme = theme; else delete document.documentElement.dataset.theme;
  const dark = theme === "dark" || (!theme && window.matchMedia && window.matchMedia("(prefers-color-scheme: dark)").matches);
  $("theme").textContent = dark ? "Light theme" : "Dark theme";
  $("theme").setAttribute("aria-pressed", String(dark));
};

const start = async () => {
  let saved = null;
  try { saved = window.localStorage.getItem("kx-theme"); } catch (e) { saved = null; }
  setTheme(saved === "dark" || saved === "light" ? saved : null);
  $("theme").addEventListener("click", () => {
    const dark = $("theme").getAttribute("aria-pressed") === "true";
    const next = dark ? "light" : "dark";
    setTheme(next);
    try { window.localStorage.setItem("kx-theme", next); } catch (e) { /* storage may be blocked; the choice then lasts for this page only */ }
  });
  $("nav").replaceChildren(...KX.order.map(id => h("a", {href: "#" + id, "data-view": id}, h("span", {class: "node", "aria-hidden": "true"}), h("span", {text: KX.views[id].nav}))));
  try {
    KX.state.runs = KX.groupRuns(await KX.data.list());
  } catch (e) { KX.state.runs = []; }
  KX.state.run = KX.state.runs[0] || null;
  fillRuns();
  $("runsel").addEventListener("change", () => {
    KX.state.run = KX.state.runs.find(r => r.key === $("runsel").value) || KX.state.run;
    $("runmeta").textContent = runMeta(KX.state.run) + " accepted";
    KX.show(KX.state.view);
  });
  window.addEventListener("hashchange", () => KX.show(location.hash.slice(1), true));
  await KX.show(location.hash.slice(1) || KX.order[0]);
};
start();
})();
