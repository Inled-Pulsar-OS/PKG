"use strict";
/* Pulsar HBlock - page logic. All data comes from the Python side through
   window.webkit.messageHandlers.pulsar; nothing here is simulated. */

const P = window.PULSAR || { strings: {}, errors: {}, lang: "en" };
const LANG = P.lang || "en";

function t(key, vars) {
  let s = Object.prototype.hasOwnProperty.call(P.strings, key) ? P.strings[key] : key;
  if (vars) s = s.replace(/\{(\w+)\}/g, (m, n) => (n in vars ? vars[n] : m));
  return s;
}
function errText(code, data) {
  data = data || {};
  const E = P.errors || {};
  const m = /^http_(\d+)$/.exec(code || "");
  if (m && code !== "http_404") return (E.http_x || "{code}").replace("{code}", m[1]);
  if (code === "timeout" && data.op) return E.timeout_op || E.timeout;
  const s = E[code];
  if (s) return s.replace("{detail}", data.detail || "");
  return (E.generic || "{code}").replace("{code}", code || "?");
}
const nf = new Intl.NumberFormat(LANG);
const fmt = (n) => nf.format(n || 0);
const esc = (s) => String(s).replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
const $ = (s, r) => (r || document).querySelector(s);
const $$ = (s, r) => Array.from((r || document).querySelectorAll(s));

/* ---------------- bridge ---------------- */
let rid = 0;
const pending = {};
function post(o) {
  const h = window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.pulsar;
  if (h) h.postMessage(JSON.stringify(o));
}
function call(method, params) {
  return new Promise((res) => {
    const id = ++rid;
    pending[id] = res;
    post({ method, id, params: params || {} });
  });
}
window.__reply = (id, r) => { const f = pending[id]; delete pending[id]; if (f) f(r); };
window.__setTheme = (theme, accent, win) => {
  document.documentElement.dataset.theme = theme;
  if (win) document.documentElement.style.setProperty("--win", win);
  if (accent) document.documentElement.style.setProperty("--accent", accent);
};

/* ---------------- state ---------------- */
const S = { ov: null, saved: null, draft: null, tab: "overview", busy: false, search: "" };

function clone(o) { return JSON.parse(JSON.stringify(o)); }

function toast(text, isErr) {
  const el = document.createElement("div");
  el.className = "toast" + (isErr ? " err" : "");
  el.textContent = text;
  $("#toasts").appendChild(el);
  setTimeout(() => el.remove(), isErr ? 7000 : 4200);
}

function setBusy(on, label) {
  S.busy = on;
  $("#progress").hidden = !on;
  $$("button, input").forEach((e) => { if (!e.closest("#toasts")) e.disabled = on || e.dataset.keepDisabled === "1"; });
  if (!on) renderAll();
  if (on && label) $("#hero-sub").textContent = label;
}

/* ---------------- overview ---------------- */
function relTime(epoch) {
  const diff = epoch - Date.now() / 1000;
  const rtf = new Intl.RelativeTimeFormat(LANG, { numeric: "auto" });
  const a = Math.abs(diff);
  if (a < 60) return rtf.format(Math.round(diff), "second");
  if (a < 3600) return rtf.format(Math.round(diff / 60), "minute");
  if (a < 86400) return rtf.format(Math.round(diff / 3600), "hour");
  return rtf.format(Math.round(diff / 86400), "day");
}
const dtf = () => new Intl.DateTimeFormat(LANG, { day: "numeric", month: "short", hour: "2-digit", minute: "2-digit" });
const dtfDay = () => new Intl.DateTimeFormat(LANG, { day: "numeric", month: "short" });

function renderOverview() {
  const o = S.ov;
  if (!o) return;
  const on = o.enabled;
  $("#hero").classList.toggle("on", on);
  $("#switch").setAttribute("aria-checked", on ? "true" : "false");
  $("#hero-title").textContent = t(on ? "Protection is on" : "Protection is off");
  if (!S.busy) {
    $("#hero-sub").textContent = !o.installed ? t("hblock is not installed.")
      : on ? t("{count} domains are blocked on this computer.", { count: fmt(o.blocked) })
           : t("Turn it on to block ads, trackers and malicious domains in every app.");
  }
  $("#shield-mark").style.opacity = on ? 1 : 0;
  $("#st-blocked").textContent = on ? fmt(o.blocked) : "—";
  $("#st-lists").textContent = t("{active} of {total}", { active: fmt(o.lists_active), total: fmt(o.lists_total) });
  if (on && o.hosts_mtime) {
    $("#st-last").textContent = relTime(o.hosts_mtime);
    $("#st-last-abs").textContent = dtf().format(new Date(o.hosts_mtime * 1000));
  } else {
    $("#st-last").textContent = on ? t("Never") : "—";
    $("#st-last-abs").textContent = "";
  }
  $("#st-next").textContent = o.next_run ? dtf().format(new Date(o.next_run * 1000)) : t("Not scheduled");
  $("#btn-update").disabled = S.busy || !on;
  $("#switch").disabled = S.busy || !o.installed;
  $("#dedupe").textContent = on && o.raw_total && o.has_state
    ? t("{raw} entries in the lists became {total} unique domains.", { raw: fmt(o.raw_total), total: fmt(o.blocked) }) : "";
  $("#stale-note").hidden = !o.state_stale;
  renderBars(o.top_lists);
  renderChart(o.history);
}

function renderBars(rows) {
  const el = $("#bars");
  if (!rows || !rows.length) { el.innerHTML = `<div class="empty">${esc(t("Update once to see how many domains each list provides."))}</div>`; return; }
  const max = rows[0].count || 1;
  el.innerHTML = rows.map((r) =>
    `<div class="bar-row"><span class="nm" title="${esc(r.name)}">${esc(r.name)}</span><span class="tr"><i style="width:${Math.max(2, (r.count / max) * 100)}%"></i></span><span class="n">${fmt(r.count)}</span></div>`).join("");
}

function renderChart(hist) {
  const el = $("#chart");
  if (!hist || hist.length < 2) { el.innerHTML = `<div class="empty">${esc(t("The history grows with every update. At least two updates are needed."))}</div>`; return; }
  const W = 400, H = 150, pl = 6, pr = 6, pt = 14, pb = 22;
  const xs = hist.map((h) => h.t), ys = hist.map((h) => h.total);
  const x0 = Math.min(...xs), x1 = Math.max(...xs);
  let y0 = Math.min(...ys), y1 = Math.max(...ys);
  const hi = y1;
  // keep tiny changes looking tiny: show at least a 2% range
  const minRange = Math.max(hi * 0.02, 2);
  if (y1 - y0 < minRange) { const mid = (y0 + y1) / 2; y0 = mid - minRange / 2; y1 = mid + minRange / 2; }
  const padY = (y1 - y0) * 0.12; y0 -= padY; y1 += padY;
  const X = (v) => pl + ((v - x0) / (x1 - x0 || 1)) * (W - pl - pr);
  const Y = (v) => pt + (1 - (v - y0) / (y1 - y0)) * (H - pt - pb);
  const pts = hist.map((h) => [X(h.t), Y(h.total)]);
  const line = pts.map((p, i) => (i ? "L" : "M") + p[0].toFixed(1) + " " + p[1].toFixed(1)).join(" ");
  const area = line + ` L${pts[pts.length - 1][0].toFixed(1)} ${H - pb} L${pts[0][0].toFixed(1)} ${H - pb} Z`;
  const dots = pts.map((p) => `<circle cx="${p[0].toFixed(1)}" cy="${p[1].toFixed(1)}" r="3" fill="var(--accent)"/>`).join("");
  const d = dtfDay();
  el.innerHTML = `<svg viewBox="0 0 ${W} ${H}" role="img">
    <defs><linearGradient id="ag" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="var(--accent)" stop-opacity=".28"/><stop offset="1" stop-color="var(--accent)" stop-opacity="0"/></linearGradient></defs>
    <line x1="${pl}" x2="${W - pr}" y1="${H - pb}" y2="${H - pb}" stroke="var(--line)"/>
    <path d="${area}" fill="url(#ag)"/><path d="${line}" fill="none" stroke="var(--accent)" stroke-width="2" stroke-linejoin="round"/>${dots}
    <text x="${pl}" y="${H - 6}">${esc(d.format(new Date(x0 * 1000)))}</text>
    <text x="${W - pr}" y="${H - 6}" text-anchor="end">${esc(d.format(new Date(x1 * 1000)))}</text>
    <text x="${pts[0][0].toFixed(1)}" y="${(pts[0][1] - 8).toFixed(1)}">${esc(fmt(ys[0]))}</text>
    <text x="${pts[pts.length - 1][0].toFixed(1)}" y="${(pts[pts.length - 1][1] - 8).toFixed(1)}" text-anchor="end">${esc(fmt(ys[ys.length - 1]))}</text>
  </svg>`;
}

/* ---------------- lists ---------------- */
function statusCell(l) {
  if (l.isNew) return [t("Not applied yet"), "warn"];
  const s = l.status;
  if (!l.enabled) return ["", ""];
  if (!s) return [t("Not downloaded yet"), ""];
  if (s.ok) return [t("{count} domains", { count: fmt(s.count) }), ""];
  if (s.stale) return [t("Using the last good copy"), "warn"];
  return [errText(s.error), "err"];
}

function listRow(l, i) {
  const [st, cls] = statusCell(l);
  const del = l.builtin ? "" :
    `<button class="icon-btn" data-del="${i}" title="${esc(t("Remove"))}" aria-label="${esc(t("Remove"))}"><svg viewBox="0 0 24 24" width="16" height="16" fill="none" stroke="currentColor" stroke-width="1.9" stroke-linecap="round" stroke-linejoin="round"><path d="M4 7h16M10 11v6M14 11v6M6 7l1 12a2 2 0 002 2h6a2 2 0 002-2l1-12M9 7V4h6v3"/></svg></button>`;
  return `<div class="li${l.enabled ? "" : " off"}">
    <button class="mini-switch" role="switch" aria-checked="${l.enabled}" data-tog="${i}" aria-label="${esc(l.name)}"><span></span></button>
    <div class="meta"><div class="nm">${esc(l.name)}</div><div class="url" title="${esc(l.url)}">${esc(l.url)}</div></div>
    <div class="st ${cls}" title="${esc(st)}">${esc(st)}</div>${del}</div>`;
}

function renderLists() {
  if (!S.draft) return;
  const q = S.search.trim().toLowerCase();
  const match = (l) => !q || l.name.toLowerCase().includes(q) || l.url.toLowerCase().includes(q);
  const L = S.draft.lists;
  const custom = [], builtin = [];
  L.forEach((l, i) => (l.builtin ? builtin : custom).push([l, i]));
  const fill = (el, rows, emptyKey) => {
    const html = rows.filter(([l]) => match(l)).map(([l, i]) => listRow(l, i)).join("");
    el.innerHTML = html || `<div class="empty">${esc(t(q ? "No lists match your search." : emptyKey))}</div>`;
  };
  fill($("#custom-lists"), custom, "You have not added any list yet.");
  fill($("#builtin-lists"), builtin, "No lists match your search.");
}

function renderRules() {
  for (const kind of ["allow", "deny"]) {
    const savedSet = new Set(S.saved ? S.saved[kind] : []);
    const items = S.draft[kind];
    $("#rules-" + kind).innerHTML = items.length
      ? items.map((d, i) => `<span class="chip${savedSet.has(d) ? "" : " new"}">${esc(d)}<button data-rm="${kind}:${i}" aria-label="${esc(t("Remove"))}"><svg viewBox="0 0 24 24" width="12" height="12" fill="none" stroke="currentColor" stroke-width="2.4" stroke-linecap="round"><path d="M6 6l12 12M18 6L6 18"/></svg></button></span>`).join("")
      : `<div class="empty" style="flex:1">${esc(t("No domains yet."))}</div>`;
  }
}

function diffCount() {
  if (!S.saved || !S.draft) return 0;
  let n = 0;
  const sm = new Map(S.saved.lists.map((l) => [l.url, l]));
  const dm = new Map(S.draft.lists.map((l) => [l.url, l]));
  for (const [u, l] of dm) { const s = sm.get(u); if (!s || s.enabled !== l.enabled) n++; }
  for (const u of sm.keys()) if (!dm.has(u)) n++;
  for (const k of ["allow", "deny"]) {
    const a = new Set(S.saved[k]), b = new Set(S.draft[k]);
    for (const x of b) if (!a.has(x)) n++;
    for (const x of a) if (!b.has(x)) n++;
  }
  return n;
}

function renderDirty() {
  const n = diffCount();
  $("#dirtybar").hidden = n === 0;
  $("#dirty-count").textContent = t("{count} unapplied changes", { count: fmt(n) });
  $("#btn-apply").disabled = S.busy;
  $("#btn-discard").disabled = S.busy;
}

function renderAll() {
  renderOverview();
  renderLists();
  renderRules();
  renderDirty();
  $("#btn-addopen").disabled = S.busy;
}

/* ---------------- data loading ---------------- */
async function loadOverview() { S.ov = await call("overview"); }
async function loadConfig() {
  const c = await call("config");
  S.saved = clone(c);
  S.draft = clone(c);
}
async function reload() { await Promise.all([loadOverview(), loadConfig()]); renderAll(); }

/* ---------------- actions ---------------- */
async function toggleProtection() {
  const turnOn = !S.ov.enabled;
  setBusy(true, turnOn ? t("The first update downloads about 50 lists and can take a minute.") : t("Working..."));
  const r = await call("toggle", { on: turnOn });
  await reload();
  setBusy(false);
  if (r.ok) toast(turnOn ? t("Protection turned on: {total} domains blocked.", { total: fmt(r.data.total) }) : t("Protection turned off."));
  else toast(errText(r.code, r.data), true);
}

async function updateNow() {
  setBusy(true, t("Updating lists..."));
  const r = await call("update");
  await reload();
  setBusy(false);
  if (r.ok) {
    toast(t("Updated: {total} domains from {lists} lists.", { total: fmt(r.data.total), lists: fmt(r.data.lists - r.data.failed) }));
    if (r.data.failed) setTimeout(() => toast(t("{failed} lists could not be downloaded.", { failed: r.data.failed }), true), 400);
  } else toast(errText(r.code, r.data), true);
}

async function applyChanges() {
  const cfg = { lists: S.draft.lists.map((l) => ({ url: l.url, name: l.name, enabled: l.enabled })), allow: S.draft.allow, deny: S.draft.deny };
  setBusy(true, t("Updating lists..."));
  const r = await call("apply", { config: cfg });
  if (r.ok) {
    await reload();
    setBusy(false);
    if (r.data.updated) {
      toast(t("Applied. {count} domains are blocked.", { count: fmt(r.data.total) }));
      if (r.data.failed) setTimeout(() => toast(t("{failed} lists could not be downloaded.", { failed: r.data.failed }), true), 400);
    } else toast(t("Saved. The changes will be used the next time protection is turned on."));
  } else {
    setBusy(false);
    let msg = errText(r.code, r.data);
    if (r.code === "validation" && r.data.errors && r.data.errors[0]) msg = errText(r.data.errors[0].code) + " " + r.data.errors[0].value;
    toast(msg, true);
  }
}

/* ---- add list ---- */
function showMsg(el, text, ok) { el.hidden = !text; el.textContent = text || ""; el.classList.toggle("ok", !!ok); }

async function addList(ev) {
  ev.preventDefault();
  const msg = $("#add-msg"), go = $("#add-go");
  showMsg(msg, "");
  const v = await call("validate_url", { url: $("#add-url").value });
  if (!v.ok) { showMsg(msg, errText(v.error)); return; }
  if (S.draft.lists.some((l) => l.url === v.url)) { showMsg(msg, errText("dup")); return; }
  go.disabled = true; go.textContent = t("Checking...");
  const p = await call("preview", { url: v.url });
  go.disabled = false; go.textContent = t("Check and add");
  if (!p.ok) { showMsg(msg, errText(p.error)); return; }
  const name = $("#add-name").value.trim() || guessName(v.url);
  S.draft.lists.unshift({ url: v.url, name, enabled: true, builtin: false, isNew: true });
  $("#add-form").hidden = true;
  $("#add-url").value = ""; $("#add-name").value = "";
  showMsg(msg, "");
  renderAll();
  toast(t("Found {count} domains in this list.", { count: fmt(p.count) }));
}
function guessName(url) {
  try { const u = new URL(url); const tail = u.pathname.replace(/\/+$/, "").split("/").pop(); return tail ? u.hostname + "/" + tail : u.hostname; } catch (e) { return url; }
}

/* ---- rules ---- */
async function addRule(ev) {
  ev.preventDefault();
  const form = ev.target.closest("form"), kind = form.dataset.kind;
  const input = $("input", form), msg = $(".msg", form.parentElement);
  showMsg(msg, "");
  const v = await call("validate_domain", { domain: input.value });
  if (!v.ok) { showMsg(msg, errText(v.error)); return; }
  if (S.draft[kind].includes(v.domain)) { showMsg(msg, errText("domain_dup")); return; }
  S.draft[kind].push(v.domain);
  input.value = "";
  renderAll();
}

/* ---- check domain ---- */
async function checkDomain(ev) {
  ev.preventDefault();
  const out = $("#check-result");
  const r = await call("check", { domain: $("#check-input").value });
  out.hidden = false;
  if (!r.ok) { out.innerHTML = esc(errText(r.error)); return; }
  const names = (arr) => arr.map((x) => esc(x.name)).join(", ");
  const on = r.lists.filter((l) => l.enabled), off = r.lists.filter((l) => !l.enabled);
  let h = r.blocked
    ? `<b class="bad">${esc(t("{domain} is blocked.", { domain: r.domain }))}</b>`
    : `<b class="good">${esc(t("{domain} is not blocked.", { domain: r.domain }))}</b>`;
  if (r.blocked && on.length) h += "<br>" + esc(t("Blocked by: {names}", { names: "\u0001" })).replace("\u0001", names(on));
  if (r.blocked && r.denied) h += "<br>" + esc(t("It is in your \"Always block\" rules."));
  if (!r.blocked && r.allowed) h += "<br>" + esc(t("It is in your \"Always allow\" rules, so it is let through."));
  if (!r.blocked && off.length) h += "<br>" + esc(t("It appears in a list that is currently turned off: {names}", { names: "\u0001" })).replace("\u0001", names(off));
  if (!r.enabled) h += "<br>" + esc(t("Protection is off, so nothing is blocked right now."));
  else if (r.blocked && !r.cache_available) h += "<br>" + esc(t("The lists have not been downloaded yet, so the source cannot be shown."));
  out.innerHTML = h;
}

/* ---------------- wiring ---------------- */
function showTab(name) {
  S.tab = name;
  $$(".seg button").forEach((b) => { const on = b.dataset.tab === name; b.classList.toggle("on", on); b.setAttribute("aria-selected", on); });
  $$(".page").forEach((p) => (p.hidden = p.id !== "p-" + name));
  $("#main").scrollTop = 0;
}

function init() {
  $$("[data-t]").forEach((e) => { e.textContent = t(e.dataset.t); });
  $$("[data-tp]").forEach((e) => { e.placeholder = t(e.dataset.tp); });
  document.documentElement.lang = LANG;

  $$(".seg button").forEach((b) => b.addEventListener("click", () => showTab(b.dataset.tab)));
  $("#switch").addEventListener("click", toggleProtection);
  $("#btn-update").addEventListener("click", updateNow);
  $("#btn-apply").addEventListener("click", applyChanges);
  $("#btn-discard").addEventListener("click", () => { S.draft = clone(S.saved); renderAll(); });
  $("#btn-addopen").addEventListener("click", () => { const f = $("#add-form"); f.hidden = !f.hidden; if (!f.hidden) $("#add-url").focus(); });
  $("#add-cancel").addEventListener("click", () => { $("#add-form").hidden = true; showMsg($("#add-msg"), ""); });
  $("#add-form").addEventListener("submit", addList);
  $("#check-form").addEventListener("submit", checkDomain);
  $$(".rule-form").forEach((f) => f.addEventListener("submit", addRule));
  $("#search").addEventListener("input", (e) => { S.search = e.target.value; renderLists(); });

  document.addEventListener("click", (e) => {
    const tog = e.target.closest("[data-tog]"), del = e.target.closest("[data-del]"), rm = e.target.closest("[data-rm]");
    if (tog && !S.busy) { const l = S.draft.lists[+tog.dataset.tog]; l.enabled = !l.enabled; renderAll(); }
    else if (del && !S.busy) { S.draft.lists.splice(+del.dataset.del, 1); renderAll(); }
    else if (rm && !S.busy) { const [k, i] = rm.dataset.rm.split(":"); S.draft[k].splice(+i, 1); renderAll(); }
  });

  /* Drag the window from any empty background; double click maximizes. */
  const INTERACTIVE = "button, input, textarea, select, a, summary, .card, .dirtybar, .toast, .chip, [data-nodrag]";
  document.addEventListener("mousedown", (e) => {
    if (e.button !== 0 || e.target.closest(INTERACTIVE)) return;
    if (e.offsetX > document.documentElement.clientWidth - 14 && e.target.id === "main") return; // scrollbar
    post({ method: e.detail >= 2 ? "toggle_max" : "begin_move" });
  });

  reload();
}

document.addEventListener("DOMContentLoaded", init);
