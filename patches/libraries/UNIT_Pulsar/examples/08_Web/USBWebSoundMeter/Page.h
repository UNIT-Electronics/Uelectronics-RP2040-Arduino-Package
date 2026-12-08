/*
  UNIT Electronics - Pulsar RP2350A
  USB Web Sound Meter: Page.h

  Author: Adrián Rabadán Ortiz
  Copyright (c) 2026 UNIT Electronics
  Released under the MIT License: you may copy, modify and use
  this example in your own projects, commercial or not.
*/

#pragma once

// The page served at http://192.168.7.1/, drawn like a handheld sound
// level meter: microphone on top, LCD with seven-segment digits, bar
// graph and a 30 s trace, and keys below. It asks the Pulsar for
// /level eight times per second; FAST/SLOW, MAX/MIN hold and Leq are
// worked out here in the page.

const char PAGE[] = R"rawliteral(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Pulsar Sound Level Meter</title>
<style>
  :root { --lcd:#aab59a; --lcd2:#c3cdb2; --seg:#1c2417; --ghost:rgba(28,36,23,.09);
          --body1:#2b2f36; --body2:#17191d; --key:#3a3f47; --accent:#f05a28; }
  body.lit { --lcd:#8fd0c9; --lcd2:#b9efe6; --seg:#062a2a; --ghost:rgba(6,42,42,.10); }
  * { box-sizing:border-box; }
  body { margin:0; min-height:100vh; display:flex; flex-direction:column; align-items:center;
         background:radial-gradient(900px 600px at 50% 0%, #3a3f48 0%, #121418 70%);
         font:15px/1.4 system-ui, -apple-system, "Segoe UI", Roboto, sans-serif; color:#d9dde4; }
  .device { width:380px; max-width:94vw; margin:26px 0 18px; display:flex; flex-direction:column; align-items:center;
            filter:drop-shadow(0 30px 40px rgba(0,0,0,.55)); }
  /* Microphone with foam windscreen */
  .mic { width:120px; height:118px; display:block; margin-bottom:-6px; }
  /* Instrument body */
  .body { width:100%; border-radius:46px 46px 34px 34px; padding:22px 22px 26px;
          background:linear-gradient(180deg, #343941 0%, var(--body1) 18%, var(--body2) 100%);
          box-shadow:inset 0 2px 0 rgba(255,255,255,.10), inset 0 -3px 0 rgba(0,0,0,.4),
                     inset 6px 0 10px rgba(255,255,255,.03), inset -6px 0 10px rgba(0,0,0,.25); }
  .brand { display:flex; justify-content:space-between; align-items:baseline; margin:0 4px 12px;
           letter-spacing:.14em; font-size:11px; color:#9aa2ae; text-transform:uppercase; }
  .brand b { color:#fff; letter-spacing:.2em; font-size:12px; }
  .brand b span { color:var(--accent); }
  /* LCD */
  .bezel { border-radius:14px; padding:10px; background:linear-gradient(180deg, #0c0d0f, #23262b);
           box-shadow:inset 0 2px 6px rgba(0,0,0,.8), 0 1px 0 rgba(255,255,255,.08); }
  .lcd { position:relative; border-radius:6px; padding:10px 12px 8px; color:var(--seg);
         background:linear-gradient(170deg, var(--lcd2) 0%, var(--lcd) 60%);
         box-shadow:inset 0 0 18px rgba(0,0,0,.25); transition:background .3s; overflow:hidden;
         font-family:"Segoe UI", Arial, sans-serif; }
  body.lit .lcd { box-shadow:inset 0 0 18px rgba(0,0,0,.15), 0 0 24px rgba(120,230,220,.35); }
  .ind { display:flex; gap:8px; font-size:11px; font-weight:700; letter-spacing:.06em; }
  .ind span { opacity:.12; transition:opacity .1s; }
  .ind span.on { opacity:1; }
  .ind .sp { flex:1; opacity:1; }
  .main { display:flex; align-items:flex-end; justify-content:flex-end; gap:6px; margin:4px 0 2px; }
  .digits { height:84px; }
  .unit { display:flex; flex-direction:column; align-items:flex-start; padding-bottom:6px; font-weight:800; }
  .unit .db { font-size:22px; line-height:1; }
  .unit .w { font-size:15px; line-height:1.2; }
  .bars { display:flex; gap:1.5px; height:14px; margin-top:6px; }
  .bars i { flex:1; background:var(--ghost); border-radius:1px; }
  .bars i.on { background:var(--seg); }
  .bars i.hold { background:var(--seg); opacity:.55; }
  .bscale { display:flex; justify-content:space-between; font-size:9px; font-weight:700; margin-top:2px; }
  canvas { display:block; width:100%; height:58px; margin-top:6px; border-top:1px solid var(--ghost); }
  .stats { display:flex; justify-content:space-between; font-size:12px; font-weight:700;
           font-variant-numeric:tabular-nums; margin-top:4px; }
  .stats em { font-style:normal; font-weight:600; opacity:.65; margin-right:3px; }
  /* Keys */
  .keys { display:grid; grid-template-columns:repeat(3, 1fr); gap:12px 14px; margin-top:20px; }
  .key { position:relative; border:0; border-radius:14px; padding:11px 4px 9px; cursor:pointer;
         font:700 12px/1.15 system-ui, sans-serif; letter-spacing:.08em; color:#e9edf2;
         background:linear-gradient(180deg, #4a5059, var(--key) 55%, #2c3036);
         box-shadow:0 3px 0 #111316, 0 5px 8px rgba(0,0,0,.45), inset 0 1px 0 rgba(255,255,255,.14); }
  .key small { display:block; font-weight:600; font-size:9.5px; color:#9aa2ae; letter-spacing:.06em; margin-top:2px; }
  .key:active { transform:translateY(2px); box-shadow:0 1px 0 #111316, 0 2px 4px rgba(0,0,0,.4), inset 0 1px 0 rgba(255,255,255,.1); }
  .key.orange { background:linear-gradient(180deg, #ff7a45, var(--accent) 55%, #c8441b); color:#fff; }
  .key.orange small { color:#ffe1d4; }
  .key:disabled { opacity:.35; cursor:default; }
  .foot { display:flex; justify-content:space-between; margin:18px 6px 0; font-size:10px; color:#7d8592;
          letter-spacing:.12em; text-transform:uppercase; }
  .led { display:inline-block; width:7px; height:7px; border-radius:50%; background:#5b1d14; margin-right:6px;
         vertical-align:1px; box-shadow:inset 0 1px 1px rgba(0,0,0,.6); }
  .led.on { background:#47e06a; box-shadow:0 0 8px #47e06a; }
  /* Help below the device */
  .info { width:380px; max-width:94vw; margin:0 0 30px; background:rgba(255,255,255,.04);
          border:1px solid rgba(255,255,255,.07); border-radius:16px; padding:16px 18px; font-size:13px; color:#b5bcc7; }
  .info h2 { font-size:12px; letter-spacing:.14em; text-transform:uppercase; color:#8d95a2; margin:0 0 8px; }
  .info table { width:100%; border-collapse:collapse; }
  .info td { padding:4px 0; border-bottom:1px solid rgba(255,255,255,.06); }
  .info td:first-child { width:70px; font-weight:700; color:#e3e7ee; font-variant-numeric:tabular-nums; }
  .info tr.now td { color:var(--accent); }
  .info p { margin:10px 0 0; }
</style>
</head>
<body>
<div class="device">
  <svg class="mic" viewBox="0 0 120 118" aria-hidden="true">
    <defs>
      <radialGradient id="foam" cx="38%" cy="32%" r="70%">
        <stop offset="0" stop-color="#5a5f68"/><stop offset=".55" stop-color="#2c3036"/><stop offset="1" stop-color="#121417"/>
      </radialGradient>
      <pattern id="pores" width="5" height="5" patternUnits="userSpaceOnUse">
        <circle cx="1.5" cy="1.5" r="1" fill="rgba(0,0,0,.35)"/><circle cx="4" cy="3.8" r=".7" fill="rgba(255,255,255,.05)"/>
      </pattern>
      <linearGradient id="neck" x1="0" x2="1">
        <stop offset="0" stop-color="#1b1d21"/><stop offset=".45" stop-color="#4b515b"/><stop offset="1" stop-color="#1b1d21"/>
      </linearGradient>
    </defs>
    <rect x="44" y="70" width="32" height="48" rx="6" fill="url(#neck)"/>
    <rect x="40" y="96" width="40" height="22" rx="4" fill="url(#neck)"/>
    <circle cx="60" cy="48" r="44" fill="url(#foam)"/>
    <circle cx="60" cy="48" r="44" fill="url(#pores)"/>
    <ellipse cx="44" cy="30" rx="14" ry="8" fill="rgba(255,255,255,.07)"/>
  </svg>

  <div class="body">
    <div class="brand"><b><span>PULSAR</span> SLM</b><span>Sound level meter</span></div>
    <div class="bezel"><div class="lcd" id="lcd">
      <div class="ind">
        <span id="iA" class="on">A</span><span id="iZ">Z</span>
        <span id="iF" class="on">FAST</span><span id="iS">SLOW</span>
        <span id="iMax">MAX</span><span id="iMin">MIN</span><span id="iCal">CAL</span>
        <span class="sp"></span><span id="iOver">OVER</span><span id="iUsb">USB</span>
      </div>
      <div class="main">
        <svg class="digits" id="digits" viewBox="0 0 252 104"></svg>
        <div class="unit"><span class="db">dB</span><span class="w" id="wUnit">A</span></div>
      </div>
      <div class="bars" id="bars"></div>
      <div class="bscale"><span>30</span><span>50</span><span>70</span><span>90</span><span>110</span><span>130</span></div>
      <canvas id="trace"></canvas>
      <div class="stats">
        <span><em>Leq</em><b id="leq">---.-</b></span>
        <span><em>MAX</em><b id="max">---.-</b></span>
        <span><em>MIN</em><b id="min">---.-</b></span>
      </div>
    </div></div>

    <div class="keys">
      <button class="key" id="kW">A / Z<small>weighting</small></button>
      <button class="key" id="kT">FAST / SLOW<small>response</small></button>
      <button class="key" id="kH">MAX / MIN<small>hold</small></button>
      <button class="key" id="kL">&#9788;<small>light</small></button>
      <button class="key" id="kC">CAL<small>calibrate</small></button>
      <button class="key orange" id="kR">RESET<small>Leq, max, min</small></button>
      <button class="key" id="kDn" disabled>&#9660;<small>cal &minus;0.5</small></button>
      <span></span>
      <button class="key" id="kUp" disabled>&#9650;<small>cal +0.5</small></button>
    </div>
    <div class="foot"><span><i class="led" id="led"></i><span id="st">connecting</span></span><span>Pulsar RP2350A</span></div>
  </div>
</div>

<div class="info">
  <h2>Typical levels</h2>
  <table id="refs"></table>
  <p>Long exposure above 85 dBA can damage hearing. <b>dBA</b> hears like a person (it ignores low rumble);
     <b>dBZ</b> counts every frequency the same. <b>FAST</b> follows changes in 1/8 s, <b>SLOW</b> averages about 1 s.
     <b>Leq</b> is the average energy since the last RESET.</p>
  <p>Approximate meter. To calibrate, put a sound meter app on your phone next to the board, press <b>CAL</b> and
     use &#9650;&#9660; until both agree. Then write the value in CAL_DB in the sketch.</p>
</div>

<script>
const $ = id => document.getElementById(id);
const LOW = 30, HIGH = 130, NBARS = 50, SPAN = 240;   // bar graph 30..130 dB; trace = 30 s at 8 readings/s
const REFS = [[30, 'Quiet bedroom at night'], [40, 'Library'], [50, 'Quiet office'], [60, 'Normal conversation'],
              [70, 'Vacuum cleaner, busy street'], [85, 'Limit for many hours'], [100, 'Concert, motorbike nearby'],
              [120, 'Pain threshold']];

// ---- Seven-segment digits (SVG) ----
const SEGS = { 0:'abcdef', 1:'bc', 2:'abged', 3:'abgcd', 4:'fgbc', 5:'afgcd', 6:'afgedc', 7:'abc', 8:'abcdefg', 9:'abcdfg', '-':'g', ' ':'' };
const H = y => `10,${y} 15,${y-5} 45,${y-5} 50,${y} 45,${y+5} 15,${y+5}`;
const V = (x, a, b) => `${x},${a} ${x+5},${a+5} ${x+5},${b-5} ${x},${b} ${x-5},${b-5} ${x-5},${a+5}`;
const SHAPE = { a:H(7), g:H(52), d:H(97), f:V(7,10,50), b:V(53,10,50), e:V(7,54,94), c:V(53,54,94) };
const DIGIT_X = [0, 62, 124, 192];   // hundreds, tens, units | decimal
(function buildDigits() {
  let s = '';
  DIGIT_X.forEach((x, i) => {
    s += `<g transform="translate(${x},0) skewX(-7)">`;
    for (const k in SHAPE) s += `<polygon id="d${i}${k}" points="${SHAPE[k]}"/>`;
    s += '</g>';
  });
  s += '<circle id="dp" cx="183" cy="97" r="5"/>';
  $('digits').innerHTML = s;
})();
function setDigits(text) {   // text like "063.4", " --.-"
  const chars = text.replace('.', '').padStart(4, ' ').slice(-4).split('');
  chars.forEach((ch, i) => {
    const on = SEGS[ch] || '';
    for (const k in SHAPE) $('d' + i + k).style.fill = on.includes(k) ? 'var(--seg)' : 'var(--ghost)';
  });
  $('dp').style.fill = text.includes('.') ? 'var(--seg)' : 'var(--ghost)';
}
const fmt = db => {
  const v = Math.max(0, Math.min(199.9, db));
  const t = v.toFixed(1);
  return v < 100 ? ' ' + t : t;
};

// ---- Bar graph ----
$('bars').innerHTML = '<i></i>'.repeat(NBARS);
const bars = [...$('bars').children];
const barIndex = db => Math.round((db - LOW) / (HIGH - LOW) * NBARS);
function setBars(db, hold) {
  const n = barIndex(db), h = barIndex(hold) - 1;
  bars.forEach((b, i) => b.className = i < n ? 'on' : i === h ? 'hold' : '');
}

// ---- State ----
let weight = 'a', slow = false, holdMode = 0, calMode = false;   // holdMode: 0 off, 1 MAX, 2 MIN
let lastN = -1, cal = null, slowE = { a: null, z: null };
let stats = null, trace = [], peakHold = 0, peakAt = 0, alive = 0;
function resetStats() { stats = { a: { e: 0, n: 0, max: -1e9, min: 1e9 }, z: { e: 0, n: 0, max: -1e9, min: 1e9 } }; }
resetStats();

$('refs').innerHTML = REFS.map(([d, t]) => `<tr data-db="${d}"><td>${d} dB</td><td>${t}</td></tr>`).join('');
const ind = (id, on) => $(id).classList.toggle('on', on);

function render(level) {
  const s = stats[weight];
  let shown = level;
  if (holdMode === 1 && s.n) shown = s.max;
  if (holdMode === 2 && s.n) shown = s.min;
  setDigits(calMode ? fmt(cal) : fmt(shown));
  const now = performance.now();
  if (level >= peakHold || now - peakAt > 2000) { peakHold = level; peakAt = now; }
  setBars(level, peakHold);
  $('leq').textContent = s.n ? (10 * Math.log10(s.e / s.n)).toFixed(1) : '---.-';
  $('max').textContent = s.n ? s.max.toFixed(1) : '---.-';
  $('min').textContent = s.n ? s.min.toFixed(1) : '---.-';
  $('wUnit').textContent = weight.toUpperCase();
  ind('iA', weight === 'a'); ind('iZ', weight === 'z');
  ind('iF', !slow); ind('iS', slow);
  ind('iMax', holdMode === 1); ind('iMin', holdMode === 2); ind('iCal', calMode);
  let ref = REFS[0];
  for (const r of REFS) if (level >= r[0] - 2.5) ref = r;
  document.querySelectorAll('#refs tr').forEach(tr => tr.className = +tr.dataset.db === ref[0] ? 'now' : '');
  drawTrace();
}

function drawTrace() {
  const c = $('trace'), r = devicePixelRatio || 1;
  c.width = c.clientWidth * r; c.height = c.clientHeight * r;
  const g = c.getContext('2d'), W = c.width, Hh = c.height;
  const cs = getComputedStyle(document.body);
  const y = db => Hh - Math.max(0, Math.min(1, (db - LOW) / (HIGH - LOW))) * Hh;
  g.fillStyle = cs.getPropertyValue('--ghost');
  for (const d of [50, 70, 90, 110]) g.fillRect(0, y(d), W, r);
  if (trace.length < 2) return;
  g.beginPath();
  trace.forEach((p, i) => { const x = W - (trace.length - 1 - i) * W / (SPAN - 1), v = p[weight]; i ? g.lineTo(x, y(v)) : g.moveTo(x, y(v)); });
  g.strokeStyle = cs.getPropertyValue('--seg'); g.lineWidth = 1.6 * r; g.stroke();
}

// SLOW: energy average with a 1 s time constant over the 1/8 s readings
const K = 1 - Math.exp(-0.125 / 1.0);
function smooth(w, db) {
  const e = Math.pow(10, db / 10);
  slowE[w] = slowE[w] === null ? e : slowE[w] + (e - slowE[w]) * K;
  return slow ? 10 * Math.log10(slowE[w]) : db;
}

async function tick(extra = '') {
  try {
    const r = await fetch('/level' + extra, { cache: 'no-store' });
    const j = await r.json();
    cal = j.cal; alive = performance.now();
    if (j.n !== lastN) {
      lastN = j.n;
      const p = { a: smooth('a', j.a), z: smooth('z', j.z) };
      for (const w of ['a', 'z']) {
        const s = stats[w];
        s.e += Math.pow(10, p[w] / 10); s.n++;
        s.max = Math.max(s.max, p[w]); s.min = Math.min(s.min, p[w]);
      }
      trace.push(p); if (trace.length > SPAN) trace.shift();
      ind('iOver', j.peak > -0.5);
      ind('iUsb', true);
      render(p[weight]);
    } else if (calMode) {
      setDigits(fmt(cal));
    }
    $('led').className = 'led on';
    $('st').textContent = j.mic ? 'measuring' : 'microphone failed';
  } catch (e) {
    ind('iUsb', false);
    setDigits(' --.-');
    $('led').className = 'led';
    $('st').textContent = 'Pulsar not responding';
  }
}

function loop() { tick().finally(() => setTimeout(loop, 110)); }
const redraw = () => trace.length && render(trace[trace.length - 1][weight]);
$('kW').onclick = () => { weight = weight === 'a' ? 'z' : 'a'; redraw(); };
$('kT').onclick = () => { slow = !slow; redraw(); };
$('kH').onclick = () => { holdMode = (holdMode + 1) % 3; redraw(); };
$('kL').onclick = () => document.body.classList.toggle('lit');
$('kC').onclick = () => { calMode = !calMode; $('kUp').disabled = $('kDn').disabled = !calMode; redraw(); if (calMode && cal !== null) setDigits(fmt(cal)); };
$('kR').onclick = () => { resetStats(); trace = []; redraw(); drawTrace(); };
$('kUp').onclick = () => cal !== null && tick('?cal=' + (cal + 0.5));
$('kDn').onclick = () => cal !== null && tick('?cal=' + (cal - 0.5));
addEventListener('resize', drawTrace);
setDigits(' --.-');
loop();
</script>
</body>
</html>
)rawliteral";
