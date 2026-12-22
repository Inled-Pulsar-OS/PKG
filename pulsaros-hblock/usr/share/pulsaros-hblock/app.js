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
const S = { ov: null, saved: null, draft: null, busy: false };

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
  if (on && label) $("#status").textContent = label;
}

/* ---------------- header ---------------- */
function relTime(epoch) {
  const diff = epoch - Date.now() / 1000;
  const rtf = new Intl.RelativeTimeFormat(LANG, { numeric: "auto" });
  const a = Math.abs(diff);
  if (a < 60) return rtf.format(Math.round(diff), "second");
  if (a < 3600) return rtf.format(Math.round(diff / 60), "minute");
  if (a < 86400) return rtf.format(Math.round(diff / 3600), "hour");
  return rtf.format(Math.round(diff / 86400), "day");
}

function renderHeader() {
  const o = S.ov;
  if (!o) return;
  const on = o.enabled;
  $("#switch").setAttribute("aria-checked", on ? "true" : "false");
  if (!S.busy) {
    $("#status").textContent = !o.installed ? t("hblock is not installed.")
      : !on ? t("Protection is off")
      : o.hosts_mtime ? t("{count} domains blocked \u00b7 updated {when}", { count: fmt(o.blocked), when: relTime(o.hosts_mtime) })
      : t("{count} domains are blocked on this computer.", { count: fmt(o.blocked) });
  }
  $("#btn-update").disabled = S.busy || !on;
  $("#switch").disabled = S.busy || !o.installed;
}

/* ---------------- lists ---------------- */
const XICON = `<svg viewBox="0 0 24 24" width="14" height="14" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round"><path d="M6 6l12 12M18 6L6 18"/></svg>`;

function statusCell(l) {
  if (l.isNew) return [t("Not applied yet"), "warn"];
  const s = l.status;
  if (!l.enabled || !s) return ["", ""];
  if (s.ok) return S.ov && S.ov.state_stale ? ["", ""] : [t("{count} domains", { count: fmt(s.count) }), ""];
  if (s.stale) return [t("Using the last good copy"), "warn"];
  return [errText(s.error), "err"];
}

function listRow(l, i) {
  const [st, cls] = statusCell(l);
  const del = l.builtin ? "" :
    `<button class="icon-btn" data-del="${i}" title="${esc(t("Remove"))}" aria-label="${esc(t("Remove"))}">${XICON}</button>`;
  return `<div class="row${l.enabled ? "" : " off"}">
    <button class="mini-switch" role="switch" aria-checked="${l.enabled}" data-tog="${i}" aria-label="${esc(l.name)}"><span></span></button>
    <div class="meta"><div class="nm" title="${esc(l.url)}">${esc(l.name)}</div>${st ? `<div class="sub ${cls}">${esc(st)}</div>` : ""}</div>${del}</div>`;
}

function renderLists() {
  if (!S.draft) return;
  const custom = [], builtin = [];
  S.draft.lists.forEach((l, i) => (l.builtin ? builtin : custom).push(listRow(l, i)));
  $("#custom-lists").innerHTML = custom.join("");
  $("#custom-lists").hidden = !custom.length;
  $("#builtin-lists").innerHTML = builtin.join("");
  $("#builtin-title").textContent = t("Default lists ({count})", { count: fmt(builtin.length) });
}

function renderRules() {
  const savedSet = new Set(S.saved ? S.saved.allow.map((d) => "allow:" + d).concat(S.saved.deny.map((d) => "deny:" + d)) : []);
  const rows = [];
  for (const kind of ["allow", "deny"]) {
    S.draft[kind].forEach((d, i) => rows.push(`<div class="row"><div class="meta"><div class="nm">${esc(d)}${savedSet.has(kind + ":" + d) ? "" : ' <span class="dot"></span>'}</div></div><span class="tag">${esc(t(kind === "allow" ? "Allow" : "Block"))}</span><button class="icon-btn" data-rm="${kind}:${i}" title="${esc(t("Remove"))}" aria-label="${esc(t("Remove"))}">${XICON}</button></div>`));
  }
  $("#rules").innerHTML = rows.join("");
  $("#rules").hidden = !rows.length;
  const n = S.draft.allow.length + S.draft.deny.length;
  $("#rules-title").textContent = n ? t("Exceptions ({count})", { count: fmt(n) }) : t("Exceptions");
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
  renderHeader();
  renderLists();
  renderRules();
  renderDirty();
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
  go.disabled = false; go.textContent = t("Add");
  if (!p.ok) { showMsg(msg, errText(p.error)); return; }
  S.draft.lists.unshift({ url: v.url, name: guessName(v.url), enabled: true, builtin: false, isNew: true });
  $("#add-url").value = "";
  renderAll();
  toast(t("Found {count} domains in this list.", { count: fmt(p.count) }));
}
function guessName(url) {
  try { const u = new URL(url); const tail = u.pathname.replace(/\/+$/, "").split("/").pop(); return tail ? u.hostname + "/" + tail : u.hostname; } catch (e) { return url; }
}

/* ---- rules ---- */
async function addRule(ev) {
  ev.preventDefault();
  const kind = $("#rule-kind").value, input = $("#rule-input"), msg = $("#rule-msg");
  showMsg(msg, "");
  const v = await call("validate_domain", { domain: input.value });
  if (!v.ok) { showMsg(msg, errText(v.error)); return; }
  if (S.draft.allow.includes(v.domain) || S.draft.deny.includes(v.domain)) { showMsg(msg, errText("domain_dup")); return; }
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
  if (!r.ok) { out.textContent = errText(r.error); return; }
  const on = r.lists.filter((l) => l.enabled).map((x) => x.name).join(", ");
  const off = r.lists.filter((l) => !l.enabled).map((x) => x.name).join(", ");
  let h = `<b>${esc(t(r.blocked ? "{domain} is blocked." : "{domain} is not blocked.", { domain: r.domain }))}</b>`;
  const more = [];
  if (r.blocked && on) more.push(t("Blocked by: {names}", { names: on }));
  if (r.blocked && r.denied) more.push(t("It is in your block exceptions."));
  if (!r.blocked && r.allowed) more.push(t("It is in your allow exceptions, so it is let through."));
  if (!r.blocked && off) more.push(t("It appears in a list that is currently turned off: {names}", { names: off }));
  if (!r.enabled) more.push(t("Protection is off, so nothing is blocked right now."));
  out.innerHTML = h + (more.length ? " " + more.map(esc).join(" ") : "");
}

/* ---------------- wiring ---------------- */
function init() {
  $$("[data-t]").forEach((e) => { e.textContent = t(e.dataset.t); });
  $$("[data-tp]").forEach((e) => { e.placeholder = t(e.dataset.tp); });
  document.documentElement.lang = LANG;

  $("#switch").addEventListener("click", toggleProtection);
  $("#btn-update").addEventListener("click", updateNow);
  $("#btn-apply").addEventListener("click", applyChanges);
  $("#btn-discard").addEventListener("click", () => { S.draft = clone(S.saved); renderAll(); });
  $("#add-form").addEventListener("submit", addList);
  $("#check-form").addEventListener("submit", checkDomain);
  $("#rule-form").addEventListener("submit", addRule);

  document.addEventListener("click", (e) => {
    const tog = e.target.closest("[data-tog]"), del = e.target.closest("[data-del]"), rm = e.target.closest("[data-rm]");
    if (tog && !S.busy) { const l = S.draft.lists[+tog.dataset.tog]; l.enabled = !l.enabled; renderAll(); }
    else if (del && !S.busy) { S.draft.lists.splice(+del.dataset.del, 1); renderAll(); }
    else if (rm && !S.busy) { const [k, i] = rm.dataset.rm.split(":"); S.draft[k].splice(+i, 1); renderAll(); }
  });

  /* Drag the window from any empty background; double click maximizes. */
  const INTERACTIVE = "button, input, textarea, select, a, summary, .group, .fold, .check-result, .dirtybar, .toast, [data-nodrag]";
  document.addEventListener("mousedown", (e) => {
    if (e.button !== 0 || e.target.closest(INTERACTIVE)) return;
    if (e.offsetX > document.documentElement.clientWidth - 14 && e.target.id === "main") return; // scrollbar
    post({ method: e.detail >= 2 ? "toggle_max" : "begin_move" });
  });

  reload();
}

document.addEventListener("DOMContentLoaded", init);
