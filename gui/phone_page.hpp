// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// The phone remote page (served at http://<pc>:<port>/). Self-contained: no external files.
// All dynamic text is inserted with textContent – file and station names can't inject markup.
// Translations (filled in by PhoneRemote when it serves the page): {{id}} = HTML-escaped text, {{html:id}} = text
// with markup, {{lang}} = language code; texts for JavaScript come from tr("id"), its table replaces /*L10N*/{}.

static const char kPhonePage[] = R"HTML(<!doctype html>
<html lang="{{lang}}">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<meta name="theme-color" content="#120a1e">
<link rel="manifest" href="/manifest.json">
<title>VisualTV</title>
<style>
:root { --bg:#120a1e; --panel:rgba(255,255,255,.06); --border:rgba(255,255,255,.12); --text:#f3eefc; --dim:#a99cc0;
        --a1:#ff3fc5; --a2:#33e1ff; }
* { box-sizing:border-box; -webkit-tap-highlight-color:transparent; }
html,body { margin:0; background:radial-gradient(120% 80% at 10% 0%, #2a1146 0%, var(--bg) 55%) fixed; color:var(--text);
  font:15px/1.4 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif; }
body { padding:14px 14px calc(18px + env(safe-area-inset-bottom)); max-width:560px; margin:0 auto; }
header { display:flex; align-items:center; gap:10px; margin-bottom:12px; }
.logo { font-weight:800; font-size:20px; background:linear-gradient(90deg,var(--a1),var(--a2)); -webkit-background-clip:text;
  background-clip:text; color:transparent; }
.tv { color:var(--dim); font-size:13px; flex:1; overflow:hidden; text-overflow:ellipsis; white-space:nowrap; }
.card { background:var(--panel); border:1px solid var(--border); border-radius:18px; padding:14px; margin-bottom:12px; }
.screen { aspect-ratio:16/9; border-radius:12px; background:#05030a center/cover no-repeat; display:flex; align-items:center;
  justify-content:center; color:var(--dim); font-weight:700; letter-spacing:3px; margin-bottom:12px;
  box-shadow:0 0 30px rgba(255,63,197,.15); }
h2 { margin:0; font-size:17px; overflow:hidden; text-overflow:ellipsis; white-space:nowrap; }
.info { color:var(--dim); font-size:12px; margin-top:2px; overflow:hidden; text-overflow:ellipsis; white-space:nowrap; }
.times { display:flex; justify-content:space-between; color:var(--dim); font-size:12px; font-variant-numeric:tabular-nums; }
input[type=range] { width:100%; accent-color:var(--a1); height:28px; margin:6px 0 0; }
.controls { display:flex; justify-content:center; align-items:center; gap:14px; margin-top:8px; }
button { font:inherit; color:var(--text); background:var(--panel); border:1px solid var(--border); border-radius:14px;
  padding:10px 14px; cursor:pointer; }
button:active { transform:scale(.96); }
.round { width:54px; height:54px; border-radius:50%; font-size:20px; padding:0; }
.big { width:72px; height:72px; font-size:28px; border:none; background:linear-gradient(135deg,var(--a1),var(--a2));
  box-shadow:0 0 24px rgba(255,63,197,.45); }
.row { display:flex; align-items:center; gap:10px; }
.row input[type=range] { flex:1; margin:0; }
.switch { display:flex; justify-content:space-between; align-items:center; padding:4px 0; }
.toggle { width:52px; height:30px; border-radius:15px; background:rgba(255,255,255,.15); position:relative; border:none; padding:0; }
.toggle::after { content:""; position:absolute; top:3px; left:3px; width:24px; height:24px; border-radius:50%; background:#fff;
  transition:left .15s; }
.toggle.on { background:linear-gradient(90deg,var(--a1),var(--a2)); }
.toggle.on::after { left:25px; }
.tabs { display:flex; gap:6px; margin-bottom:10px; }
.tabs button { flex:1; padding:9px 4px; font-weight:600; color:var(--dim); }
.tabs button.sel { color:var(--text); border-color:var(--a1); }
ul { list-style:none; margin:0; padding:0; max-height:46vh; overflow:auto; }
li { padding:11px 12px; border-radius:12px; display:flex; gap:10px; align-items:center; cursor:pointer; }
li:nth-child(odd) { background:rgba(255,255,255,.03); }
li.cur { background:linear-gradient(90deg,rgba(255,63,197,.35),rgba(51,225,255,.15)); font-weight:700; }
li .ico { width:22px; text-align:center; opacity:.85; }
li .name { flex:1; overflow:hidden; text-overflow:ellipsis; white-space:nowrap; }
.muted { color:var(--dim); font-size:13px; padding:8px 4px; }
#pinbox { display:none; text-align:center; padding-top:12vh; }
.dpad { display:grid; grid-template-columns:repeat(3,1fr); gap:8px; max-width:280px; margin:4px auto 10px; }
.dpad button { height:58px; font-size:20px; }
.dpad .ok { background:linear-gradient(135deg,var(--a1),var(--a2)); border:none; font-weight:700; }
.row3 { display:grid; grid-template-columns:repeat(3,1fr); gap:8px; }
.apps { display:grid; grid-template-columns:repeat(3,1fr); gap:8px; margin-top:10px; }
.apps button { padding:12px 4px; font-size:13px; }
#pin { font-size:32px; letter-spacing:12px; text-align:center; width:200px; padding:10px; border-radius:14px;
  border:1px solid var(--border); background:rgba(0,0,0,.3); color:var(--text); }
#err { color:#ff6b8b; min-height:20px; margin-top:10px; }
.power { width:40px; height:40px; border-radius:50%; padding:0; font-size:18px; }
</style>
</head>
<body>
<div id="pinbox">
  <div class="logo" style="font-size:30px">VisualTV</div>
  <p class="muted">{{html:phone.page.pin_prompt}}</p>
  <input id="pin" inputmode="numeric" maxlength="8" autocomplete="off">
  <div><button id="pinok" style="margin-top:14px">{{phone.page.connect}}</button></div>
  <div id="err"></div>
</div>

<div id="app">
  <header>
    <div class="logo">VisualTV</div>
    <div class="tv" id="tv"></div>
    <button class="power" id="power" title="{{phone.page.power_tip}}">⏻</button>
  </header>

  <div class="card">
    <div class="screen" id="screen">{{phone.page.ready}}</div>
    <h2 id="title">{{phone.page.connecting}}</h2>
    <div class="info" id="info"></div>
    <input type="range" id="seek" min="0" max="1" step="1" value="0">
    <div class="times"><span id="t0">–</span><span id="t1">–</span></div>
    <div class="controls">
      <button class="round" id="prev">⏮</button>
      <button class="round" id="stop">⏹</button>
      <button class="round big" id="toggle">▶</button>
      <button class="round" id="next">⏭</button>
    </div>
  </div>

  <div class="card">
    <div class="row">
      <button id="mute" style="width:52px">🔊</button>
      <input type="range" id="vol" min="0" max="100" step="1">
      <span id="volv" style="width:30px;text-align:right;color:var(--dim)"></span>
    </div>
    <div class="switch" style="margin-top:8px"><span>{{phone.page.night}} <span class="muted">{{phone.page.night_hint}}</span></span>
      <button class="toggle" id="night"></button></div>
  </div>

  <div class="card">
    <div class="tabs">
      <button data-tab="pl" class="sel">{{phone.page.tab_playlist}}</button>
      <button data-tab="radio">{{phone.page.tab_radio}}</button>
      <button data-tab="fx">{{phone.page.tab_effects}}</button>
      <button data-tab="ftv" id="ftvtab" style="display:none">Fire TV</button>
    </div>
    <ul id="pl"></ul>
    <div id="radio" style="display:none">
      <ul id="radiolist"></ul>
      <button id="pcsound" style="width:100%;margin-top:10px">{{phone.page.pc_sound}}</button>
      <button id="screen" style="width:100%;margin-top:8px">{{phone.page.mirror_screen}}</button>
    </div>
    <ul id="fx" style="display:none"></ul>
    <div id="ftv" style="display:none">
      <div class="dpad">
        <span></span><button data-k="KEYCODE_DPAD_UP">▲</button><span></span>
        <button data-k="KEYCODE_DPAD_LEFT">◀</button><button data-k="KEYCODE_DPAD_CENTER" class="ok">OK</button><button data-k="KEYCODE_DPAD_RIGHT">▶</button>
        <span></span><button data-k="KEYCODE_DPAD_DOWN">▼</button><span></span>
      </div>
      <div class="row3">
        <button data-k="KEYCODE_BACK">{{firetv.key.back}}</button><button data-k="KEYCODE_HOME">{{firetv.key.home}}</button><button data-k="KEYCODE_MENU">{{firetv.key.menu}}</button>
        <button data-k="KEYCODE_MEDIA_REWIND">⏪</button><button data-k="KEYCODE_MEDIA_PLAY_PAUSE">⏯</button><button data-k="KEYCODE_MEDIA_FAST_FORWARD">⏩</button>
      </div>
      <div class="row" style="margin-top:10px"><input id="ftvtext" placeholder="{{phone.page.ftv_placeholder}}" style="flex:1;padding:10px;border-radius:12px;border:1px solid var(--border);background:rgba(0,0,0,.3);color:var(--text)">
        <button id="ftvsend">{{phone.page.search}}</button></div>
      <div id="ftvapps" class="apps"></div>
    </div>
  </div>
</div>

<script>
"use strict";
const $ = id => document.getElementById(id);
const L = /*L10N*/{};
const tr = id => L[id] || id;
let pin = localStorage.getItem("visualtv-pin") || "";
{ // link with ?pin=1234 (e.g. from a QR code): remember it and remove it from the address bar
  const q = new URLSearchParams(location.search).get("pin");
  if (q) { pin = q; localStorage.setItem("visualtv-pin", pin); history.replaceState(null, "", "/"); }
}
let state = null, dragging = false, volDrag = false, lastLists = "", tab = "pl";

function fmt(s) {
  if (!(s >= 0)) return "–";
  s = Math.floor(s);
  const h = Math.floor(s / 3600), m = Math.floor(s / 60) % 60, x = s % 60;
  return (h ? h + ":" + String(m).padStart(2, "0") : m) + ":" + String(x).padStart(2, "0");
}
async function api(path, body) {
  const r = await fetch(path, { method: body ? "POST" : "GET", headers: { "X-PIN": pin, "Content-Type": "application/json" },
                                body: body ? JSON.stringify(body) : undefined, cache: "no-store" });
  if (r.status === 401 || r.status === 429) {
    showPin(r.status === 429 ? tr("phone.js.too_many") : (pin ? tr("phone.js.wrong_pin") : ""));
    throw new Error("auth");
  }
  return r;
}
const cmd = (c, value) => api("/api/cmd", { cmd: c, value }).then(() => setTimeout(poll, 250)).catch(() => {});

function showPin(msg) {
  $("app").style.display = "none"; $("pinbox").style.display = "block"; $("err").textContent = msg || "";
}
$("pinok").onclick = () => { pin = $("pin").value.trim(); localStorage.setItem("visualtv-pin", pin); poll(); };
$("pin").addEventListener("keydown", e => { if (e.key === "Enter") $("pinok").click(); });

function item(icon, name, cur, onclick) {
  const li = document.createElement("li");
  if (cur) li.className = "cur";
  const i = document.createElement("span"); i.className = "ico"; i.textContent = icon;
  const n = document.createElement("span"); n.className = "name"; n.textContent = name;
  li.append(i, n); li.onclick = onclick;
  return li;
}
function renderLists(s) {
  const key = JSON.stringify([s.playlist, s.current, s.radio, s.viz.mode, s.viz.preset, s.viz.enabled]);
  if (key === lastLists) return;
  lastLists = key;
  const pl = $("pl"); pl.replaceChildren();
  if (!s.playlist.length) { const d = document.createElement("div"); d.className = "muted"; d.textContent = tr("phone.js.playlist_empty"); pl.append(d); }
  s.playlist.forEach((p, i) => pl.append(item(i === s.current ? "▶" : p.live ? "📻" : ["🖼", "🎬", "🎵"][p.kind] || "•", p.name,
                                               i === s.current, () => cmd("play", i))));
  const rl = $("radiolist"); rl.replaceChildren();
  if (!s.radio.length) { const d = document.createElement("div"); d.className = "muted"; d.textContent = tr("phone.js.no_favorites"); rl.append(d); }
  s.radio.forEach(r => rl.append(item("📻", r.name, false, () => cmd("radio", r.entry))));
  const fx = $("fx"); fx.replaceChildren();
  if (!s.viz.enabled) { const d = document.createElement("div"); d.className = "muted"; d.textContent = tr("phone.js.viz_off"); fx.append(d); }
  fx.append(item("🔀", tr("phone.js.cycle"), s.viz.mode !== "fixed", () => cmd("viz", "cycle")));
  s.viz.effects.forEach(e => fx.append(item("✦", e.name, s.viz.mode === "fixed" && s.viz.preset === e.id, () => cmd("viz", e.id))));
}
let lastFtv = "";
function renderFtv(s) {
  const f = s.ftv || {};
  $("ftvtab").style.display = f.name ? "" : "none";
  const key = JSON.stringify(f);
  if (key === lastFtv) return;
  lastFtv = key;
  const box = $("ftvapps"); box.replaceChildren();
  (f.apps || []).forEach(a => { const b = document.createElement("button"); b.textContent = a.name;
    b.onclick = () => cmd("ftv", { kind: "app", value: a.pkg }); box.append(b); });
}
function render(s) {
  renderFtv(s);
  $("pinbox").style.display = "none"; $("app").style.display = "block";
  $("tv").textContent = s.tv.name ? (s.tv.online ? s.tv.name : tr("phone.js.tv_off").replace("%1", () => s.tv.name)) : tr("phone.js.no_tv");
  $("power").style.display = s.tv.name ? "" : "none";
  const playing = s.state === "PLAYING", active = playing || s.state === "PAUSED_PLAYBACK" || s.state === "LOADING";
  $("title").textContent = active ? (s.title || "…") : (s.state === "OFFLINE" ? tr("phone.js.tv_unreachable") : tr("phone.js.nothing_playing"));
  $("info").textContent = active ? s.info : "";
  $("toggle").textContent = playing ? "⏸" : "▶";
  if (!active && !s.hasPreview) { $("screen").style.backgroundImage = ""; $("screen").textContent = s.state === "OFFLINE" ? tr("phone.js.screen_off") : tr("phone.page.ready"); }
  if (!dragging) {
    $("seek").max = s.dur > 0 ? Math.floor(s.dur) : 1;
    $("seek").value = s.pos > 0 ? Math.floor(s.pos) : 0;
    $("seek").disabled = !(s.dur > 0);
    $("t0").textContent = fmt(s.pos); $("t1").textContent = s.dur > 0 ? fmt(s.dur) : (active ? tr("phone.js.live") : "–");
  }
  if (!volDrag && s.volume >= 0) { $("vol").value = s.volume; $("volv").textContent = s.volume; }
  $("mute").textContent = s.muted ? "🔇" : "🔊";
  $("night").classList.toggle("on", s.night);
  renderLists(s);
}
async function poll() {
  try { state = await (await api("/api/state")).json(); render(state); } catch (e) {}
}
let shotUrl = null;
async function shot() {
  if (!state || !state.hasPreview || document.hidden) return;
  try {
    const r = await api("/api/screen.jpg");
    if (!r.ok) return;
    const u = URL.createObjectURL(await r.blob());
    $("screen").style.backgroundImage = "url(" + u + ")"; $("screen").textContent = "";
    if (shotUrl) URL.revokeObjectURL(shotUrl);
    shotUrl = u;
  } catch (e) {}
}

$("toggle").onclick = () => cmd("toggle");
$("stop").onclick = () => cmd("stop");
$("next").onclick = () => cmd("next");
$("prev").onclick = () => cmd("prev");
$("mute").onclick = () => cmd("mute");
$("power").onclick = () => { if (confirm(state && state.tv.online ? tr("phone.js.confirm_off") : tr("phone.js.confirm_on"))) cmd("power"); };
$("night").onclick = () => cmd("night", !(state && state.night));
$("pcsound").onclick = () => cmd("pcsound");
document.querySelectorAll("#ftv [data-k]").forEach(b => b.onclick = () => api("/api/cmd", { cmd: "ftv", value: { kind: "key", value: b.dataset.k } }).catch(() => {}));
$("ftvsend").onclick = () => { const t = $("ftvtext").value; if (t) cmd("ftv", { kind: "search", value: t }); $("ftvtext").value = ""; };
$("ftvtext").addEventListener("keydown", e => { if (e.key === "Enter") $("ftvsend").click(); });
$("screen").onclick = () => cmd("screen");
const seek = $("seek");
seek.oninput = () => { dragging = true; $("t0").textContent = fmt(+seek.value); };
seek.onchange = () => { cmd("seek", +seek.value); setTimeout(() => dragging = false, 1500); };
const vol = $("vol");
vol.oninput = () => { volDrag = true; $("volv").textContent = vol.value; };
vol.onchange = () => { cmd("volume", +vol.value); setTimeout(() => volDrag = false, 1500); };
document.querySelectorAll(".tabs button").forEach(b => b.onclick = () => {
  tab = b.dataset.tab;
  document.querySelectorAll(".tabs button").forEach(x => x.classList.toggle("sel", x === b));
  for (const id of ["pl", "radio", "fx", "ftv"]) $(id).style.display = id === tab ? "" : "none";
});

if (pin) poll(); else showPin("");
setInterval(poll, 1000);
setInterval(shot, 2000);
document.addEventListener("visibilitychange", () => { if (!document.hidden) { poll(); shot(); } });
</script>
</body>
</html>
)HTML";
