#pragma once
#include <pgmspace.h>

static const char kDashboardHtml[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html lang="id"><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<title>SUARA Instrumen Pemantau Kebisingan</title>
<style>
:root{
  --paper:#f4f2ed;--paper2:#ebe8e0;--paper3:#e2ded4;
  --ink:#101113;--ink2:#5b5e64;--ink3:#656970;--rule:#d8d4cb;
  --view:#14161a;--view2:#1d2026;--view3:#2a2e36;
  --amber:#dd5a1e;--amber-ink:#b0400f;--amber-soft:#f0a06a;
  --teal:#0e7a6b;--teal-bg:#e3f3f0;--warn-bg:#fdf0e7;--err:#c92a2a;--err-bg:#fdeaea;
}
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
html,body{margin:0;padding:0;background:var(--paper);color:var(--ink);font-family:Tahoma,Verdana,"DejaVu Sans",system-ui,sans-serif;overflow-x:clip;-webkit-font-smoothing:antialiased}
body{padding-bottom:74px}
@media(min-width:860px){body{padding-bottom:28px}}
.num{font-variant-numeric:tabular-nums;font-feature-settings:"tnum"}
.lbl{font-size:.7rem;letter-spacing:.09em;text-transform:uppercase;font-weight:700;color:var(--ink3)}
.wrap{max-width:1280px;margin:0 auto;padding:12px 14px}
@media(min-width:860px){.wrap{padding:18px 24px}}

/* TOP BAR */
.hdr{position:sticky;top:0;z-index:80;background:rgba(244,242,237,.94);backdrop-filter:blur(10px);border-bottom:1px solid var(--rule)}
.hdr-in{max-width:1280px;margin:0 auto;padding:10px 14px;display:flex;align-items:center;justify-content:space-between;gap:10px}
@media(min-width:860px){.hdr-in{padding:12px 24px}}
.brand{display:flex;align-items:center;gap:10px;text-decoration:none;color:var(--ink)}
.brand-mark{width:34px;height:34px;border-radius:10px;background:var(--view);display:grid;place-items:center;flex-shrink:0}
.brand-name{font-size:1.02rem;font-weight:700;letter-spacing:-.02em;line-height:1.1}
.brand-sub{font-size:.7rem;color:var(--ink2);display:block;margin-top:1px}
.hdr-nav{display:none;align-items:center;gap:6px}
@media(min-width:860px){.hdr-nav{display:flex}}
.hbtn{display:inline-flex;align-items:center;gap:7px;background:transparent;border:1px solid transparent;color:var(--ink2);padding:8px 12px;border-radius:10px;font-size:.8rem;font-weight:700;cursor:pointer;transition:.15s}
.hbtn:hover{background:var(--paper2);color:var(--ink)}
.hbtn.active{background:var(--view);color:#fff;border-color:var(--view)}
.hbtn svg{width:16px;height:16px;flex-shrink:0}
.hdr-right{display:flex;align-items:center;gap:8px}
.status-chip{display:inline-flex;align-items:center;gap:6px;padding:5px 10px;border-radius:999px;font-size:.72rem;font-weight:700;border:1px solid var(--rule);background:#fff;color:var(--ink)}
.status-chip.ok{border-color:#9fd8ce;background:var(--teal-bg);color:var(--teal)}
.status-chip.warn{border-color:#f0c2a2;background:var(--warn-bg);color:var(--amber-ink)}
.status-chip.err{border-color:#f5b5b5;background:var(--err-bg);color:var(--err)}
.dot-live{width:8px;height:8px;border-radius:50%;background:var(--teal);animation:pulse 1.6s infinite}
@keyframes pulse{0%,100%{opacity:1;transform:scale(1)}50%{opacity:.4;transform:scale(.85)}}
.burger{width:40px;height:40px;border-radius:10px;border:1px solid var(--rule);background:#fff;color:var(--ink);display:grid;place-items:center;cursor:pointer;flex-shrink:0}
.burger:hover{border-color:var(--amber);color:var(--amber)}

/* SLIDE DRAWER MENU (3-LINE HAMBURGER) */
.drawer-bg{position:fixed;inset:0;z-index:95;background:rgba(16,17,19,.45);opacity:0;pointer-events:none;transition:.2s}
.drawer-bg.open{opacity:1;pointer-events:auto}
.drawer{position:fixed;top:0;right:0;bottom:0;z-index:100;width:min(310px,86vw);background:var(--paper);border-left:1px solid var(--rule);transform:translateX(100%);transition:.24s cubic-bezier(.22,1,.36,1);display:flex;flex-direction:column;justify-content:space-between;padding:18px}
.drawer.open{transform:translateX(0)}
.drawer-top{display:flex;align-items:center;justify-content:space-between;padding-bottom:14px;border-bottom:1px solid var(--rule)}
.drawer-links{display:flex;flex-direction:column;gap:6px;margin-top:14px}
.dlink{display:flex;align-items:center;justify-content:space-between;padding:12px 14px;border-radius:12px;border:1px solid var(--rule);background:#fff;color:var(--ink);font-size:.9rem;font-weight:700;cursor:pointer;text-align:left}
.dlink-l{display:flex;align-items:center;gap:10px}
.dlink-idx{font-size:.72rem;color:var(--ink3);font-weight:700}
.dlink.active{background:var(--view);color:#fff;border-color:var(--view)}
.dlink.active .dlink-idx{color:var(--amber-soft)}
.drawer-foot{border-top:1px solid var(--rule);padding-top:12px;font-size:.74rem;color:var(--ink2);line-height:1.5}

/* MOBILE BOTTOM NAV */
.mob-nav{position:fixed;bottom:0;left:0;right:0;z-index:75;display:grid;grid-template-columns:repeat(5,1fr);background:rgba(244,242,237,.97);border-top:1px solid var(--rule);backdrop-filter:blur(8px);padding:6px 4px calc(6px + env(safe-area-inset-bottom))}
@media(min-width:860px){.mob-nav{display:none}}
.mbtn{background:transparent;border:none;color:var(--ink2);padding:5px 2px;border-radius:10px;display:flex;flex-direction:column;align-items:center;gap:3px;font-size:.66rem;font-weight:700;cursor:pointer}
.mbtn svg{width:19px;height:19px}
.mbtn.active{color:var(--amber-ink);background:var(--warn-bg)}

/* SECTIONS & CARDS */
.sec{display:none;animation:fade .18s ease}.sec.active{display:block}
@keyframes fade{from{opacity:0;transform:translateY(4px)}to{opacity:1;transform:none}}
.sec-head{display:flex;flex-wrap:wrap;align-items:flex-end;justify-content:space-between;gap:10px;margin-bottom:14px;padding-bottom:10px;border-bottom:1px solid var(--rule)}
.sec-title{font-size:1.35rem;font-weight:700;letter-spacing:-.025em;margin:2px 0 0}
.grid2{display:grid;grid-template-columns:1.2fr 1fr;gap:14px}
@media(max-width:920px){.grid2{grid-template-columns:1fr}}
.grid3{display:grid;grid-template-columns:repeat(3,1fr);gap:12px}
@media(max-width:820px){.grid3{grid-template-columns:1fr}}
.card{background:#fff;border:1px solid var(--rule);border-radius:16px;padding:16px;margin-bottom:14px;box-shadow:0 2px 10px rgba(16,17,19,.04)}
.card-dark{background:var(--view);color:#f4f2ed;border:1px solid var(--view3);border-radius:16px;padding:16px;margin-bottom:14px}
.card-hdr{display:flex;flex-wrap:wrap;justify-content:space-between;align-items:center;gap:8px;margin-bottom:12px}
.card-t{display:inline-flex;align-items:center;gap:8px;font-size:.9rem;font-weight:700}
.card-t svg{width:17px;height:17px;color:var(--amber)}

/* HERO METER */
.hero-spl{display:grid;grid-template-columns:1.15fr 1fr;gap:14px;align-items:center}
@media(max-width:620px){.hero-spl{grid-template-columns:1fr}}
.big-val{font-size:clamp(2.8rem,8vw,3.9rem);font-weight:700;line-height:1;letter-spacing:-.035em;color:var(--ink)}
.big-unit{font-size:1rem;font-weight:700;color:var(--amber);margin-left:6px}
.bar-track{height:12px;border-radius:999px;background:var(--paper2);border:1px solid var(--rule);overflow:hidden;margin:12px 0 5px}
.bar-fill{height:100%;width:0%;background:linear-gradient(90deg,var(--teal) 0%,#d99b1e 60%,var(--amber) 85%,var(--err) 100%);transition:width .18s}
.bar-scale{display:flex;justify-content:space-between;font-size:.7rem;color:var(--ink3)}
.mgrid{display:grid;grid-template-columns:repeat(3,1fr);gap:8px}
@media(max-width:440px){.mgrid{grid-template-columns:repeat(2,1fr)}}
.mbox{background:var(--paper);border:1px solid var(--rule);border-radius:12px;padding:9px 10px}
.mbox .k{font-size:.68rem;color:var(--ink3);font-weight:700;text-transform:uppercase;letter-spacing:.05em}
.mbox .v{font-size:1rem;font-weight:700;color:var(--ink);margin-top:3px}
.stat-row{display:grid;grid-template-columns:repeat(4,1fr);gap:8px;margin-top:10px}
@media(max-width:520px){.stat-row{grid-template-columns:repeat(2,1fr)}}
.stat-pill{background:var(--paper);border:1px solid var(--rule);border-radius:12px;padding:10px;text-align:center}
.stat-pill .k{font-size:.68rem;color:var(--ink3);font-weight:700;text-transform:uppercase}
.stat-pill .v{font-size:1.1rem;font-weight:700;color:var(--teal);margin-top:3px}

/* DOMINANT FREQ CARDS */
.dom-row{display:grid;grid-template-columns:1.3fr 1fr 1fr;gap:8px;margin-top:12px}
@media(max-width:560px){.dom-row{grid-template-columns:1fr}}
.dom-card{background:var(--view);color:#f4f2ed;border-radius:12px;padding:10px 12px;display:flex;align-items:center;justify-content:space-between;gap:8px}
.dom-card .k{font-size:.68rem;color:#a5aab2;text-transform:uppercase;letter-spacing:.06em;font-weight:700}
.dom-card .v{font-size:1.05rem;font-weight:700;color:#fff;margin-top:2px}
.dom-card .db{font-size:.8rem;font-weight:700;color:var(--amber-soft);background:var(--view2);padding:4px 8px;border-radius:8px}

/* BUTTONS & CONTROLS */
.btn{display:inline-flex;align-items:center;justify-content:center;gap:6px;min-height:36px;padding:7px 12px;border-radius:10px;border:1px solid var(--rule);background:#fff;color:var(--ink);font-size:.78rem;font-weight:700;cursor:pointer;text-decoration:none;transition:.15s}
.btn:hover{border-color:var(--amber);color:var(--amber-ink)}
.btn.primary{background:var(--amber);border-color:var(--amber);color:#fff}
.btn.primary:hover{background:var(--amber-ink);border-color:var(--amber-ink);color:#fff}
.btn.teal{background:var(--teal);border-color:var(--teal);color:#fff}
.btn.active{background:var(--view);border-color:var(--view);color:#fff}
.btn svg{width:15px;height:15px;flex-shrink:0}
.btn-grp{display:flex;flex-wrap:wrap;gap:6px;align-items:center}
.inp{min-height:36px;padding:6px 10px;border-radius:10px;border:1px solid var(--rule);background:var(--paper);color:var(--ink);font-size:.82rem;font-weight:700;width:96px}

/* CHARTS */
canvas.vp{width:100%;height:205px;background:var(--view);border-radius:12px;display:block;border:1px solid var(--view3)}
canvas.vp-sm{width:100%;height:138px;background:var(--view);border-radius:12px;display:block;border:1px solid var(--view3)}
.split2{display:grid;grid-template-columns:1fr;gap:12px}
@media(min-width:920px){.split2{grid-template-columns:1fr 1.35fr}}
.legend{display:flex;flex-wrap:wrap;gap:12px;font-size:.74rem;color:var(--ink2);margin-top:8px}
.leg-dot{display:inline-block;width:9px;height:9px;border-radius:50%;margin-right:5px}

/* CAMERA VIEWPORT */
.cam-box{position:relative;width:100%;aspect-ratio:4/3;background:var(--view);border-radius:14px;overflow:hidden;border:1px solid var(--view3);display:grid;place-items:center}
.cam-box img{width:100%;height:100%;object-fit:contain;display:block}
.cam-box canvas{position:absolute;inset:0;width:100%;height:100%;pointer-events:none}
.cam-placeholder{text-align:center;padding:24px;color:#b8bcc4;max-width:360px}
.cam-hud{position:absolute;top:10px;left:10px;right:10px;display:flex;justify-content:space-between;gap:8px;pointer-events:none}
.hud-tag{background:rgba(20,22,26,.84);color:#f4f2ed;border:1px solid rgba(240,160,106,.4);padding:5px 9px;border-radius:8px;font-size:.72rem;font-weight:700}

/* DATA TABLES & ABOUT EDITORIAL */
.tbl-wrap{overflow-x:auto;border:1px solid var(--rule);border-radius:12px;background:#fff}
table{width:100%;border-collapse:collapse;font-size:.78rem}
th,td{padding:9px 11px;text-align:left;border-bottom:1px solid var(--paper2);white-space:nowrap}
th{background:var(--paper2);color:var(--ink2);font-size:.7rem;text-transform:uppercase;letter-spacing:.06em;font-weight:700}
tr:last-child td{border-bottom:none}
.type-badge{display:inline-block;padding:3px 7px;border-radius:6px;background:var(--view);color:var(--amber-soft);font-size:.7rem;font-weight:700}
.step-card{background:var(--paper);border:1px solid var(--rule);border-radius:14px;padding:14px}
.step-idx{font-size:.76rem;font-weight:700;color:var(--amber);letter-spacing:.08em}
.step-h{font-size:.96rem;font-weight:700;margin:4px 0 6px}
.step-p{font-size:.8rem;color:var(--ink2);margin:0;line-height:1.55}
.creator-item{display:flex;flex-wrap:wrap;align-items:center;justify-content:space-between;gap:12px;padding:14px 0;border-top:1px solid var(--rule)}
.creator-item:first-child{border-top:none;padding-top:4px}
.creator-name{font-size:1.05rem;font-weight:700;margin-left:10px}
.toast{display:none;margin-top:8px;padding:8px 12px;border-radius:10px;background:var(--teal-bg);color:var(--teal);border:1px solid #9fd8ce;font-size:.78rem;font-weight:700}
pre.json-box{background:var(--view);color:#d7dde8;padding:12px;border-radius:12px;overflow:auto;font-size:.72rem;max-height:240px;margin:0}
</style>
</head><body>

<!-- TOP STICKY HEADER -->
<header class="hdr">
  <div class="hdr-in">
    <a class="brand" href="#slm" onclick="goSec('slm');return false">
      <div class="brand-mark">
        <svg viewBox="0 0 24 24" width="20" height="20" aria-hidden="true">
          <rect x="2" y="11" width="2.8" height="10" rx="1.2" fill="#f0a06a"/>
          <rect x="6.6" y="6" width="2.8" height="15" rx="1.2" fill="#dd5a1e"/>
          <rect x="11.2" y="2.5" width="2.8" height="18.5" rx="1.2" fill="#f4f2ed"/>
          <rect x="15.8" y="7.5" width="2.8" height="13.5" rx="1.2" fill="#32b8a6"/>
          <rect x="20.2" y="13" width="2.8" height="8" rx="1.2" fill="#f0a06a"/>
        </svg>
      </div>
      <div>
        <div class="brand-name">SUARA</div>
        <span class="brand-sub">ESP32 S3 Instrumen Akustik</span>
      </div>
    </a>

    <!-- DESKTOP INLINE NAV -->
    <nav class="hdr-nav" aria-label="Navigasi Utama">
      <button class="hbtn active" data-sec="slm" type="button">
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M12 14l4-4"/><path d="M3.34 19a10 10 0 1 1 17.32 0"/></svg>
        SLM
      </button>
      <button class="hbtn" data-sec="fft" type="button">
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M3 3v18h18"/><path d="M7 16v-4M11 16V8M15 16v-6M19 16v-9"/></svg>
        FFT OCT
      </button>
      <button class="hbtn" data-sec="comvis" type="button">
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M23 19a2 2 0 0 1-2 2H3a2 2 0 0 1-2-2V8a2 2 0 0 1 2-2h4l2-3h6l2 3h4a2 2 0 0 1 2 2z"/><circle cx="12" cy="13" r="4"/></svg>
        COMVIS
      </button>
      <button class="hbtn" data-sec="data" type="button">
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><ellipse cx="12" cy="5" rx="9" ry="3"/><path d="M21 12c0 1.66-4 3-9 3s-9-1.34-9-3"/><path d="M3 5v14c0 1.66 4 3 9 3s9-1.34 9-3V5"/></svg>
        DATA
      </button>
      <button class="hbtn" data-sec="about" type="button">
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="12" cy="12" r="10"/><path d="M12 16v-4M12 8h.01"/></svg>
        ABOUT
      </button>
    </nav>

    <div class="hdr-right">
      <span class="status-chip ok num" id="live-pill"><i class="dot-live"></i><span id="live-txt">LIVE</span></span>
      <span class="status-chip num" id="clk-now">00:00:00</span>
      <button class="burger" id="btn-menu" type="button" aria-label="Buka Menu">
        <svg viewBox="0 0 24 24" width="20" height="20" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round">
          <line x1="4" y1="6" x2="20" y2="6"/><line x1="4" y1="12" x2="20" y2="12"/><line x1="4" y1="18" x2="20" y2="18"/>
        </svg>
      </button>
    </div>
  </div>
</header>

<!-- SLIDE-OVER HAMBURGER MENU DRAWER -->
<div class="drawer-bg" id="drawer-bg"></div>
<aside class="drawer" id="drawer" aria-label="Menu Navigasi">
  <div>
    <div class="drawer-top">
      <div>
        <div class="lbl">Navigasi Instrumen</div>
        <div style="font-weight:700;font-size:1rem;margin-top:2px">Menu SUARA</div>
      </div>
      <button class="burger" id="btn-close-menu" type="button" aria-label="Tutup Menu">
        <svg viewBox="0 0 24 24" width="18" height="18" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round"><line x1="18" y1="6" x2="6" y2="18"/><line x1="6" y1="6" x2="18" y2="18"/></svg>
      </button>
    </div>
    <div class="drawer-links">
      <button class="dlink active" data-sec="slm" type="button"><span class="dlink-l"><svg width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M12 14l4-4"/><path d="M3.34 19a10 10 0 1 1 17.32 0"/></svg>SLM</span><span class="dlink-idx">01</span></button>
      <button class="dlink" data-sec="fft" type="button"><span class="dlink-l"><svg width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M3 3v18h18"/><path d="M7 16v-4M11 16V8M15 16v-6M19 16v-9"/></svg>FFT OCT</span><span class="dlink-idx">02</span></button>
      <button class="dlink" data-sec="comvis" type="button"><span class="dlink-l"><svg width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M23 19a2 2 0 0 1-2 2H3a2 2 0 0 1-2-2V8a2 2 0 0 1 2-2h4l2-3h6l2 3h4a2 2 0 0 1 2 2z"/><circle cx="12" cy="13" r="4"/></svg>COMVIS</span><span class="dlink-idx">03</span></button>
      <button class="dlink" data-sec="data" type="button"><span class="dlink-l"><svg width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><ellipse cx="12" cy="5" rx="9" ry="3"/><path d="M21 12c0 1.66-4 3-9 3s-9-1.34-9-3"/><path d="M3 5v14c0 1.66 4 3 9 3s9-1.34 9-3V5"/></svg>DATA</span><span class="dlink-idx">04</span></button>
      <button class="dlink" data-sec="about" type="button"><span class="dlink-l"><svg width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="12" cy="12" r="10"/><path d="M12 16v-4M12 8h.01"/></svg>ABOUT</span><span class="dlink-idx">05</span></button>
    </div>
  </div>
  <div class="drawer-foot num">
    <div style="font-weight:700;color:var(--ink)">Target Desain IEC 61672 Kelas 1</div>
    <div id="drawer-hw">Memuat status perangkat keras...</div>
  </div>
</aside>

<main class="wrap">

  <!-- ==================== 01. SLM ==================== -->
  <section id="sec-slm" class="sec active">
    <div class="sec-head">
      <div>
        <div class="lbl">01 Sound Level Meter</div>
        <h1 class="sec-title">Pemantauan Kebisingan Real Time</h1>
      </div>
      <div class="btn-grp">
        <span class="status-chip num" id="clk-sess">Sesi 00:00:00</span>
        <span class="status-chip warn" id="cal-badge">Kalibrasi Pabrik</span>
        <span class="status-chip ok" id="ovl-badge">Rentang Aman</span>
        <button class="btn" id="btn-rst-sess" type="button">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><polyline points="1 4 1 10 7 10"/><path d="M3.51 15a9 9 0 1 0 2.13-9.36L1 10"/></svg>
          Reset Sesi
        </button>
      </div>
    </div>

    <div class="grid2">
      <!-- LEFT: PRIMARY METER & PERCENTILES -->
      <div class="card">
        <div class="card-hdr">
          <span class="card-t">
            <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M12 14l4-4"/><path d="M3.34 19a10 10 0 1 1 17.32 0"/></svg>
            Meter Akustik 20 Hz hingga 20 kHz
          </span>
          <span class="lbl num">Sesi LAeq <b id="laeq-sess" style="color:var(--teal);font-size:.82rem">0.0</b> dBA</span>
        </div>

        <div class="hero-spl">
          <div>
            <div class="lbl">LAeq 1 Detik Bobot A</div>
            <div style="margin-top:4px"><span id="laeq" class="big-val num">0.0</span><span class="big-unit">dBA</span></div>
            <div class="bar-track"><div id="spl-fill" class="bar-fill"></div></div>
            <div class="bar-scale num"><span>20</span><span>45</span><span>70</span><span>95</span><span>120 dBA</span></div>
          </div>
          <div class="mgrid num">
            <div class="mbox"><div class="k">LCeq</div><div class="v" id="lceq">0.0</div></div>
            <div class="mbox"><div class="k">LZeq</div><div class="v" id="lzeq">0.0</div></div>
            <div class="mbox"><div class="k">LAE SEL</div><div class="v" id="lae">0.0</div></div>
            <div class="mbox"><div class="k">LAF 125ms</div><div class="v" id="laf">0.0</div></div>
            <div class="mbox"><div class="k">LAS 1000ms</div><div class="v" id="las">0.0</div></div>
            <div class="mbox"><div class="k">LCpeak</div><div class="v" id="lcpk">0.0</div></div>
            <div class="mbox"><div class="k">LAF Max</div><div class="v" id="lafmax">0.0</div></div>
            <div class="mbox"><div class="k">LAS Max</div><div class="v" id="lasmax">0.0</div></div>
            <div class="mbox"><div class="k">LApeak</div><div class="v" id="lapk">0.0</div></div>
          </div>
        </div>

        <div class="dom-row num">
          <div class="dom-card">
            <div><div class="k">Frekuensi Dominan</div><div class="v" id="dom1-hz">0 Hz</div></div>
            <span class="db" id="dom1-db">0.0 dB</span>
          </div>
          <div class="dom-card">
            <div><div class="k">Puncak Kedua</div><div class="v" id="dom2-hz" style="font-size:.94rem">0 Hz</div></div>
            <span class="db" id="dom2-db">0.0 dB</span>
          </div>
          <div class="dom-card">
            <div><div class="k">Puncak Ketiga</div><div class="v" id="dom3-hz" style="font-size:.94rem">0 Hz</div></div>
            <span class="db" id="dom3-db">0.0 dB</span>
          </div>
        </div>

        <div class="stat-row num">
          <div class="stat-pill"><div class="k">L10 Lalu Lintas</div><div class="v" id="p-l10">0.0</div></div>
          <div class="stat-pill"><div class="k">L50 Median</div><div class="v" id="p-l50">0.0</div></div>
          <div class="stat-pill"><div class="k">L90 Latar</div><div class="v" id="p-l90">0.0</div></div>
          <div class="stat-pill"><div class="k">L95 Dasar</div><div class="v" id="p-l95">0.0</div></div>
        </div>
      </div>

      <!-- RIGHT: TIME HISTORY & LIVE WAVEFORM -->
      <div class="card">
        <div class="card-hdr">
          <span class="card-t">
            <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><polyline points="22 12 18 12 15 21 9 3 6 12 2 12"/></svg>
            Riwayat Waktu 60 Detik
          </span>
          <div class="btn-grp">
            <button class="btn" id="btn-freeze-t" type="button">Bekukan</button>
            <button class="btn teal" onclick="downloadSessionCsv()" type="button">
              <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M21 15v4a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-4"/><polyline points="7 10 12 15 17 10"/><line x1="12" y1="15" x2="12" y2="3"/></svg>
              CSV Sesi
            </button>
          </div>
        </div>
        <canvas id="cv-time" class="vp" width="600" height="205"></canvas>
        <div class="legend num">
          <span><i class="leg-dot" style="background:#32b8a6"></i>LAeq 1s</span>
          <span><i class="leg-dot" style="background:#f0a06a"></i>LAF Cepat</span>
          <span><i class="leg-dot" style="background:#dd5a1e"></i>LAS Lambat</span>
        </div>

        <div style="margin-top:14px">
          <div class="card-hdr" style="margin-bottom:8px">
            <span class="card-t">
              <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M2 12h3l2-6 4 12 3-9 2 6 2-3h4"/></svg>
              Gelombang Suara 48 kHz
            </span>
            <span class="lbl num">64 Titik Osiloskop</span>
          </div>
          <canvas id="cv-wav-mini" class="vp-sm" width="600" height="138"></canvas>
        </div>
      </div>
    </div>
  </section>

  <!-- ==================== 02. FFT OCT ==================== -->
  <section id="sec-fft" class="sec">
    <div class="sec-head">
      <div>
        <div class="lbl">02 Analisis Frekuensi IEC 61260</div>
        <h2 class="sec-title">Spektrum FFT dan Sepertiga Oktaf</h2>
      </div>
      <div class="btn-grp">
        <button class="btn active" data-viz="split" type="button">Gabungan</button>
        <button class="btn" data-viz="fft" type="button">FFT 4096</button>
        <button class="btn" data-viz="oct" type="button">31 Pita Oktaf</button>
        <button class="btn" data-viz="wav" type="button">Gelombang</button>
        <button class="btn" id="btn-pkhold" type="button">Tahan Puncak</button>
        <button class="btn" id="btn-freeze-s" type="button">Bekukan</button>
        <button class="btn primary" id="btn-png" type="button">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><rect x="3" y="3" width="18" height="18" rx="2"/><circle cx="8.5" cy="8.5" r="1.5"/><polyline points="21 15 16 10 5 21"/></svg>
          Simpan PNG
        </button>
      </div>
    </div>

    <div class="card">
      <div id="pane-split" class="split2">
        <div>
          <div class="card-hdr" style="margin-bottom:8px">
            <span class="card-t">Spektrum FFT Logaritmik 20 Hz hingga 20 kHz</span>
            <span class="lbl num" id="fft-lat">Hitung 0.0 ms</span>
          </div>
          <canvas id="cv-fft" class="vp" width="640" height="230"></canvas>
        </div>
        <div>
          <div class="card-hdr" style="margin-bottom:8px">
            <span class="card-t">31 Pita Sepertiga Oktaf Multi Rate</span>
            <span class="lbl num">IIR 6 kHz dan FFT</span>
          </div>
          <canvas id="cv-oct" class="vp" width="640" height="230"></canvas>
        </div>
      </div>
      <div id="pane-wav" style="display:none">
        <div class="card-hdr" style="margin-bottom:8px">
          <span class="card-t">Osiloskop Gelombang Terkalibrasi 48 kHz</span>
          <span class="lbl">Nol DC Akurat</span>
        </div>
        <canvas id="cv-wav-big" class="vp" width="840" height="260"></canvas>
      </div>
    </div>
  </section>

  <!-- ==================== 03. COMVIS ==================== -->
  <section id="sec-comvis" class="sec">
    <div class="sec-head">
      <div>
        <div class="lbl">03 Visi Komputer dan Fusi Audio Visual</div>
        <h2 class="sec-title">Kamera OV5640 dan Deteksi Kendaraan</h2>
      </div>
      <div class="btn-grp">
        <button class="btn" id="btn-sleep" type="button">Mode Tidur Kamera</button>
        <button class="btn" id="btn-vflip" type="button">Balik Vertikal</button>
        <button class="btn" id="btn-hmir" type="button">Cermin Horizontal</button>
        <a class="btn primary" href="/api/camera/frame" target="_blank">Ambil Foto</a>
      </div>
    </div>

    <div class="grid2">
      <div class="card">
        <div class="card-hdr">
          <span class="card-t">
            <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M23 19a2 2 0 0 1-2 2H3a2 2 0 0 1-2-2V8a2 2 0 0 1 2-2h4l2-3h6l2 3h4a2 2 0 0 1 2 2z"/><circle cx="12" cy="13" r="4"/></svg>
            Pratinjau Langsung OV5640
          </span>
          <span class="status-chip num" id="cv-fps-badge">Mode Audio Dingin</span>
        </div>
        <div class="cam-box">
          <img id="cam" alt="Pratinjau OV5640" style="display:none">
          <canvas id="ov" width="320" height="240"></canvas>
          <div class="cam-placeholder" id="cam-off-msg">
            <svg viewBox="0 0 24 24" width="42" height="42" fill="none" stroke="#f0a06a" stroke-width="1.6" style="margin-bottom:8px"><path d="M16 16v1a2 2 0 0 1-2 2H3a2 2 0 0 1-2-2V7a2 2 0 0 1 2-2h2m5.66 0H14a2 2 0 0 1 2 2v3.34l1 1L23 7v10"/><line x1="1" y1="1" x2="23" y2="23"/></svg>
            <div style="font-weight:700;color:#fff;margin-bottom:6px">Kamera OV5640 Sedang Dinonaktifkan</div>
            <div style="font-size:.78rem;line-height:1.5">Saat ini perangkat berjalan dalam mode akustik dingin agar suhu ESP32 S3 tetap rendah. Untuk menyalakan kembali kamera dan visi komputer, ubah SUARA_ENABLE_CAMERA_CV menjadi 1 pada kode firmware.</div>
          </div>
          <div class="cam-hud num" id="cam-hud" style="display:none">
            <span class="hud-tag">OV5640 Warna 320x240</span>
            <span class="hud-tag" id="hud-fps">AI 0 FPS</span>
          </div>
        </div>
      </div>

      <div class="card">
        <div class="card-hdr">
          <span class="card-t">
            <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><rect x="1" y="3" width="15" height="13"/><polygon points="16 8 20 8 23 11 23 16 16 16 16 8"/><circle cx="5.5" cy="18.5" r="2.5"/><circle cx="18.5" cy="18.5" r="2.5"/></svg>
            Taksonomi 4 Kelas Kendaraan V7
          </span>
        </div>
        <div class="stat-row num" style="margin-top:0">
          <div class="stat-pill"><div class="k">Sepeda Motor</div><div class="v" id="c-moto">0</div></div>
          <div class="stat-pill"><div class="k">Mobil</div><div class="v" id="c-car">0</div></div>
          <div class="stat-pill"><div class="k">Truk Sedang</div><div class="v" id="c-truck">0</div></div>
          <div class="stat-pill"><div class="k">Kendaraan Berat</div><div class="v" id="c-heavy">0</div></div>
        </div>
        <div style="margin-top:14px">
          <div class="lbl" style="margin-bottom:8px">Estimasi Rekonstruksi LAeq Saat Sumber Dibisukan</div>
          <div class="mgrid num" style="grid-template-columns:1fr 1fr">
            <div class="mbox"><div class="k">Tanpa Motor</div><div class="v" id="m-moto">0.0 dBA</div></div>
            <div class="mbox"><div class="k">Tanpa Mobil</div><div class="v" id="m-car">0.0 dBA</div></div>
            <div class="mbox"><div class="k">Tanpa Truk</div><div class="v" id="m-truck">0.0 dBA</div></div>
            <div class="mbox"><div class="k">Tanpa Kendaraan Berat</div><div class="v" id="m-heavy">0.0 dBA</div></div>
          </div>
        </div>
      </div>
    </div>
  </section>

  <!-- ==================== 04. DATA ==================== -->
  <section id="sec-data" class="sec">
    <div class="sec-head">
      <div>
        <div class="lbl">04 Penyimpanan Lokal 31 Hari dan Kalibrasi</div>
        <h2 class="sec-title">Data Pengukuran, Ekspor CSV, dan Kalibrasi</h2>
      </div>
      <div class="btn-grp">
        <a class="btn primary" href="/api/history.csv">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M21 15v4a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-4"/><polyline points="7 10 12 15 17 10"/><line x1="12" y1="15" x2="12" y2="3"/></svg>
          Unduh CSV 31 Hari
        </a>
        <button class="btn teal" onclick="downloadSessionCsv()" type="button">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M14 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V8z"/><polyline points="14 2 14 8 20 8"/><line x1="16" y1="13" x2="8" y2="13"/><line x1="16" y1="17" x2="8" y2="17"/></svg>
          Unduh CSV Sesi 1 Detik
        </button>
        <button class="btn" id="btn-refresh-csv" type="button">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><polyline points="23 4 23 10 17 10"/><path d="M20.49 15a9 9 0 1 1-2.12-9.36L23 10"/></svg>
          Muat Ulang Tabel
        </button>
        <button class="btn" id="btn-copy-csv" type="button">Salin CSV</button>
      </div>
    </div>

    <div class="grid2">
      <!-- STORAGE SUMMARY -->
      <div class="card">
        <div class="card-hdr">
          <span class="card-t">
            <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><ellipse cx="12" cy="5" rx="9" ry="3"/><path d="M21 12c0 1.66-4 3-9 3s-9-1.34-9-3"/><path d="M3 5v14c0 1.66 4 3 9 3s9-1.34 9-3V5"/></svg>
            Memori Flash LittleFS dan Kesehatan Sistem
          </span>
        </div>
        <div class="mgrid num">
          <div class="mbox"><div class="k">Total Rekaman</div><div class="v" id="d-recs">0</div></div>
          <div class="mbox"><div class="k">Kapasitas Retensi</div><div class="v" id="d-cap">0 hari</div></div>
          <div class="mbox"><div class="k">Terpakai Flash</div><div class="v" id="d-used">0 KB</div></div>
          <div class="mbox"><div class="k">SRAM Bebas</div><div class="v" id="d-sram">0 KB</div></div>
          <div class="mbox"><div class="k">PSRAM Bebas</div><div class="v" id="d-psram">0 MB</div></div>
          <div class="mbox"><div class="k">Status OLED</div><div class="v" id="d-oled">Cek</div></div>
        </div>
      </div>

      <!-- CALIBRATION PANEL -->
      <div class="card">
        <div class="card-hdr">
          <span class="card-t">
            <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="12" cy="12" r="3"/><path d="M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 1 1-2.83 2.83l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 1 1-4 0v-.09A1.65 1.65 0 0 0 9 19.4a1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 1 1-2.83-2.83l.06-.06a1.65 1.65 0 0 0 .33-1.82 1.65 1.65 0 0 0-1.51-1H3a2 2 0 1 1 0-4h.09A1.65 1.65 0 0 0 4.6 9a1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 1 1 2.83-2.83l.06.06a1.65 1.65 0 0 0 1.82.33H9a1.65 1.65 0 0 0 1-1.51V3a2 2 0 1 1 4 0v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 1 1 2.83 2.83l-.06.06a1.65 1.65 0 0 0-.33 1.82V9c.26.604.852.997 1.51 1H21a2 2 0 1 1 0 4h-.09a1.65 1.65 0 0 0-1.51 1z"/></svg>
            Kalibrator Akustik NVS Persisten
          </span>
          <span class="status-chip num" id="cal-off-txt">Offset 0.00 dB</span>
        </div>
        <div class="btn-grp" style="margin-bottom:8px">
          <button class="btn primary" onclick="doCal('ref_db=94.0')" type="button">Kalibrasi 94.0 dB</button>
          <button class="btn" onclick="doCal('ref_db=114.0')" type="button">Kalibrasi 114.0 dB</button>
          <input id="inp-off" class="inp num" type="number" step="0.1" value="0.0">
          <button class="btn" onclick="doCal('offset_db='+encodeURIComponent(document.getElementById('inp-off').value))" type="button">Terapkan dB</button>
          <button class="btn" onclick="doCal('reset=1')" type="button">Reset 0 dB</button>
        </div>
        <div style="font-size:.76rem;color:var(--ink2);line-height:1.5">Nilai offset disimpan permanen pada partisi NVS Flash ESP32 S3 sehingga tetap tersimpan meski perangkat dimatikan atau diunggah ulang.</div>
        <div class="toast" id="cal-toast">Kalibrasi tersimpan di NVS</div>
      </div>
    </div>

    <!-- LIVE CSV PREVIEW TABLE -->
    <div class="card">
      <div class="card-hdr">
        <span class="card-t">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><rect x="3" y="3" width="18" height="18" rx="2"/><line x1="3" y1="9" x2="21" y2="9"/><line x1="3" y1="15" x2="21" y2="15"/><line x1="9" y1="3" x2="9" y2="21"/></svg>
          Pratinjau Tabel CSV Rekaman 1 Menitan (Format RFC 4180 UTF 8)
        </span>
        <span class="lbl num" id="csv-meta">Memuat CSV...</span>
      </div>
      <div class="tbl-wrap">
        <table class="num">
          <thead><tr><th>Seq</th><th>Waktu Detik</th><th>LAeq dBA</th><th>LCeq dBC</th><th>LZeq dBZ</th><th>LAF Max</th><th>LC Peak</th><th>Motor</th><th>Mobil</th><th>Truk</th><th>Berat</th></tr></thead>
          <tbody id="csv-body"><tr><td colspan="11">Memuat rekaman dari LittleFS...</td></tr></tbody>
        </table>
      </div>
    </div>

    <!-- RAW JSON TELEMETRY -->
    <div class="card">
      <div class="card-hdr">
        <span class="card-t">Telemetri JSON Mentah (UTF 8)</span>
        <span class="lbl">Endpoint api status</span>
      </div>
      <pre class="json-box num" id="raw">Memuat...</pre>
    </div>
  </section>

  <!-- ==================== 05. ABOUT ==================== -->
  <section id="sec-about" class="sec">
    <div class="sec-head">
      <div>
        <div class="lbl">05 Arsitektur, Standar, dan Tim Pembuat</div>
        <h2 class="sec-title">Tentang Instrumen Pemantau Kebisingan SUARA</h2>
      </div>
    </div>

    <!-- HOW IT WORKS PIPELINE -->
    <div class="card">
      <div class="card-hdr">
        <span class="card-t">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><polygon points="12 2 2 7 12 12 22 7 12 2"/><polyline points="2 17 12 22 22 17"/><polyline points="2 12 12 17 22 12"/></svg>
          Cara Kerja Sistem Secara Menyeluruh
        </span>
      </div>
      <div class="grid3">
        <div class="step-card">
          <div class="step-idx">01 AKUISISI AUDIO</div>
          <div class="step-h">Mikrofon Digital INMP441</div>
          <p class="step-p">Menangkap tekanan suara 48.000 sampel per detik beresolusi 24 bit melalui I2S0 GDMA 16 deskriptor sebesar 85.3 milidetik pada Core 0 agar tidak ada satu pun sampel yang hilang.</p>
        </div>
        <div class="step-card">
          <div class="step-idx">02 PEMROSESAN DSP KELAS 1</div>
          <div class="step-h">Bobot IEC 61672 dan Multi Rate</div>
          <p class="step-p">Sinyal melewati HPF Butterworth orde 4 di 14 Hz, filter bobot A dan C pada FPU FP32, detektor Fast 125 ms dan Slow 1000 ms, serta filterbank IIR 6 kHz untuk 20 hingga 63 Hz.</p>
        </div>
        <div class="step-card">
          <div class="step-idx">03 SPEKTRUM DAN PENYIMPANAN</div>
          <div class="step-h">FFT Core 1, OLED, dan LittleFS</div>
          <p class="step-p">Core 1 menjalankan FFT 4096 titik dengan tabel LUT, perataan Welch EMA, interpolasi parabolik, rekaman 96 byte per menit ke Flash, tampilan OLED 1.3 inci, dan server web lokal mandiri.</p>
        </div>
      </div>
    </div>

    <!-- DATA TYPE & MEMORY ALLOCATION EXPLANATION -->
    <div class="card">
      <div class="card-hdr">
        <span class="card-t">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><rect x="4" y="4" width="16" height="16" rx="2"/><rect x="9" y="9" width="6" height="6"/><line x1="9" y1="1" x2="9" y2="4"/><line x1="15" y1="1" x2="15" y2="4"/><line x1="9" y1="20" x2="9" y2="23"/><line x1="15" y1="20" x2="15" y2="23"/><line x1="20" y1="9" x2="23" y2="9"/><line x1="20" y1="14" x2="23" y2="14"/><line x1="1" y1="9" x2="4" y2="9"/><line x1="1" y1="14" x2="4" y2="14"/></svg>
          Alokasi Tipe Data dan Memori ESP32 S3 (Kenapa Sistem Bekerja Stabil)
        </span>
      </div>
      <p style="font-size:.82rem;color:var(--ink2);margin:0 0 12px;line-height:1.55">
        ESP32 S3 memiliki arsitektur Xtensa LX7 dual core dengan unit FPU perangkat keras khusus <b>FP32 (float 32 bit)</b>, Internal SRAM 512 KiB, Octal PSRAM 8 MiB, dan SPI Flash 16 MiB. Pemilihan tipe data dan lokasi memori berikut dirancang tepat agar akurasi kelas 1 tercapai sekaligus bebas watchdog reset.
      </p>
      <div class="tbl-wrap">
        <table>
          <thead><tr><th>Subsistem</th><th>Tipe Data</th><th>Lokasi Memori</th><th>Alasan Teknis</th></tr></thead>
          <tbody>
            <tr>
              <td><b>Input I2S INMP441</b></td>
              <td><span class="type-badge">int32_t (24 bit signed)</span></td>
              <td>Internal DRAM GDMA</td>
              <td>Slot stereo 32 bit digeser 8 bit ke kanan. Ukuran 2048 byte per deskriptor selalu di bawah batas keras GDMA 4092 byte.</td>
            </tr>
            <tr>
              <td><b>Filter Bobot 48 kHz</b></td>
              <td><span class="type-badge">FP32 float 32 bit</span></td>
              <td>Register FPU Core 0</td>
              <td>Dieksekusi langsung oleh FPU perangkat keras dalam 1 siklus FMA, 15 kali lebih cepat dari FP64 emulasi software dengan galat 0.00 hingga 0.11 dB.</td>
            </tr>
            <tr>
              <td><b>Filterbank 20 hingga 63 Hz dan Energi Sesi</b></td>
              <td><span class="type-badge">FP64 double 64 bit</span></td>
              <td>Internal SRAM</td>
              <td>Berjalan ringan pada 6 kHz hasil desimasi 8 kali. Presisi mantissa 53 bit mencegah ketidakstabilan kutub IIR di 0.996 dan akumulasi energi berjam jam.</td>
            </tr>
            <tr>
              <td><b>FFT 4096 Titik dan Twiddle</b></td>
              <td><span class="type-badge">FP32 float 32 bit</span></td>
              <td>Internal SRAM 48 KiB</td>
              <td>Buffer kerja fft_re, fft_im, dan tabel sin cos ditaruh di SRAM cepat sehingga FFT 4096 selesai dalam sekitar 9.2 ms di Core 1.</td>
            </tr>
            <tr>
              <td><b>Tabel Hann, Welch PSD, Snapshot</b></td>
              <td><span class="type-badge">FP32 float 32 bit</span></td>
              <td>Octal PSRAM 8 MiB</td>
              <td>Menghemat Internal SRAM secara signifikan agar tumpukan Wi Fi dan WebServer selalu memiliki ruang lega di atas 120 KiB.</td>
            </tr>
            <tr>
              <td><b>Gelombang dan OLED</b></td>
              <td><span class="type-badge">int8_t dan uint8_t</span></td>
              <td>Internal SRAM 1 KiB</td>
              <td>64 titik gelombang dinormalisasi ke rentang minus 120 hingga 120 serta framebuffer OLED 128x64 hanya memakai 1024 byte.</td>
            </tr>
            <tr>
              <td><b>Rekaman 31 Hari LittleFS</b></td>
              <td><span class="type-badge">Struct 96 Byte + CRC32</span></td>
              <td>SPI Flash 9.9 MiB</td>
              <td>Rekaman biner ringkas berukuran tetap dengan nomor urut uint64_t dan integritas CRC32 mampu menyimpan hingga 74.9 hari tanpa internet.</td>
            </tr>
            <tr>
              <td><b>Web UI, API JSON, dan CSV</b></td>
              <td><span class="type-badge">UTF 8 Teks Murni</span></td>
              <td>Flash PROGMEM dan HTTP</td>
              <td>Seluruh antarmuka, telemetri JSON, dan file unduhan CSV RFC 4180 menggunakan standar UTF 8 tanpa dependensi internet eksternal.</td>
            </tr>
            <tr>
              <td><b>Kalibrasi dan Wi Fi</b></td>
              <td><span class="type-badge">FP32 dan UTF 8 di NVS</span></td>
              <td>Partisi NVS Flash</td>
              <td>Offset kalibrasi dB dan kredensial Wi Fi tersimpan permanen melewati siklus mati daya dan pembaruan firmware.</td>
            </tr>
          </tbody>
        </table>
      </div>
    </div>

    <!-- STANDARDS REFERENCE -->
    <div class="card">
      <div class="card-hdr">
        <span class="card-t">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M12 22s8-4 8-10V5l-8-3-8 3v7c0 6 8 10 8 10z"/></svg>
          Standar Acuan Pengukuran Kebisingan
        </span>
      </div>
      <div class="tbl-wrap">
        <table>
          <thead><tr><th>Dokumen Standar</th><th>Parameter</th><th>Batas Acuan</th><th>Keterangan</th></tr></thead>
          <tbody>
            <tr><td><b>IEC 61672 Bagian 1</b></td><td>Instrumen Sound Level Meter</td><td>Target Desain Kelas 1</td><td>Bobot frekuensi A, C, Z serta bobot waktu Fast 125 ms dan Slow 1000 ms</td></tr>
            <tr><td><b>IEC 61260 Bagian 1</b></td><td>Filter Pita Sepertiga Oktaf</td><td>31 Pita 20 Hz hingga 20 kHz</td><td>Filterbank multi rate IIR dan integrasi daya pita terukur</td></tr>
            <tr><td><b>WHO 2018</b></td><td>Kebisingan Lalu Lintas Jalan</td><td>53 dB Lden dan 45 dB Lnight</td><td>Rekomendasi perlindungan tidur dan kesehatan kardiovaskular</td></tr>
            <tr><td><b>Kepmen LH 48 Tahun 1996</b></td><td>Perumahan dan Permukiman</td><td>55 dBA</td><td>Baku tingkat kebisingan lingkungan di Indonesia</td></tr>
          </tbody>
        </table>
      </div>
    </div>

    <!-- CREATORS SECTION (INSPIRED BY INTERACTIVE NOISE MONITORING WEB) -->
    <div class="card">
      <div class="card-hdr">
        <span class="card-t">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M17 21v-2a4 4 0 0 0-4-4H5a4 4 0 0 0-4 4v2"/><circle cx="9" cy="7" r="4"/><path d="M23 21v-2a4 4 0 0 0-3-3.87"/><path d="M16 3.13a4 4 0 0 1 0 7.75"/></svg>
          Creators
        </span>
        <span class="lbl">Tim Pengembang SUARA</span>
      </div>
      <p style="font-size:.82rem;color:var(--ink2);margin:0 0 10px;line-height:1.55">
        Instrumen pemantauan kebisingan mandiri berbasis ESP32 S3 ini dirancang dan dikembangkan bersama oleh tim berikut.
      </p>
      <div>
        <div class="creator-item">
          <div><span class="lbl" style="color:var(--amber)">01</span><span class="creator-name">William Anthony</span></div>
          <div class="btn-grp">
            <a class="btn" href="https://www.linkedin.com/in/wlmoi/" target="_blank" rel="noopener">
              <svg viewBox="0 0 24 24" fill="currentColor"><path d="M4.98 3.5a2.5 2.5 0 1 1 0 5 2.5 2.5 0 0 1 0-5zM3.2 9.3h3.6V21H3.2zM9.6 9.3h3.45v1.6h.05c.48-.92 1.66-1.9 3.42-1.9 3.66 0 4.33 2.4 4.33 5.53V21h-3.6v-5.3c0-1.27-.02-2.9-1.76-2.9-1.77 0-2.04 1.38-2.04 2.8V21H9.6z"/></svg>
              LinkedIn
            </a>
            <a class="btn primary" href="https://wlmoi.vercel.app" target="_blank" rel="noopener">
              <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="12" cy="12" r="9"/><path d="M3 12h18M12 3c2.6 2.6 2.6 15.4 0 18M12 3c-2.6 2.6-2.6 15.4 0 18"/></svg>
              Portofolio
            </a>
          </div>
        </div>
        <div class="creator-item">
          <div><span class="lbl" style="color:var(--amber)">02</span><span class="creator-name">Johanna Sekar Mumpuni</span></div>
          <div class="btn-grp">
            <a class="btn" href="https://www.linkedin.com/in/johanna-sekar-mumpuni-521a7a279/" target="_blank" rel="noopener">
              <svg viewBox="0 0 24 24" fill="currentColor"><path d="M4.98 3.5a2.5 2.5 0 1 1 0 5 2.5 2.5 0 0 1 0-5zM3.2 9.3h3.6V21H3.2zM9.6 9.3h3.45v1.6h.05c.48-.92 1.66-1.9 3.42-1.9 3.66 0 4.33 2.4 4.33 5.53V21h-3.6v-5.3c0-1.27-.02-2.9-1.76-2.9-1.77 0-2.04 1.38-2.04 2.8V21H9.6z"/></svg>
              LinkedIn
            </a>
          </div>
        </div>
        <div class="creator-item">
          <div><span class="lbl" style="color:var(--amber)">03</span><span class="creator-name">Muhammad Ridwan Adrian</span></div>
          <div class="btn-grp">
            <a class="btn" href="https://www.linkedin.com/in/muhammad-ridwan-adrian-3b88493a8/" target="_blank" rel="noopener">
              <svg viewBox="0 0 24 24" fill="currentColor"><path d="M4.98 3.5a2.5 2.5 0 1 1 0 5 2.5 2.5 0 0 1 0-5zM3.2 9.3h3.6V21H3.2zM9.6 9.3h3.45v1.6h.05c.48-.92 1.66-1.9 3.42-1.9 3.66 0 4.33 2.4 4.33 5.53V21h-3.6v-5.3c0-1.27-.02-2.9-1.76-2.9-1.77 0-2.04 1.38-2.04 2.8V21H9.6z"/></svg>
              LinkedIn
            </a>
          </div>
        </div>
      </div>
    </div>
  </section>

</main>

<!-- MOBILE BOTTOM TAB BAR -->
<nav class="mob-nav" aria-label="Navigasi Seluler">
  <button class="mbtn active" data-sec="slm" type="button">
    <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M12 14l4-4"/><path d="M3.34 19a10 10 0 1 1 17.32 0"/></svg>
    SLM
  </button>
  <button class="mbtn" data-sec="fft" type="button">
    <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M3 3v18h18"/><path d="M7 16v-4M11 16V8M15 16v-6M19 16v-9"/></svg>
    FFT OCT
  </button>
  <button class="mbtn" data-sec="comvis" type="button">
    <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M23 19a2 2 0 0 1-2 2H3a2 2 0 0 1-2-2V8a2 2 0 0 1 2-2h4l2-3h6l2 3h4a2 2 0 0 1 2 2z"/><circle cx="12" cy="13" r="4"/></svg>
    COMVIS
  </button>
  <button class="mbtn" data-sec="data" type="button">
    <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><ellipse cx="12" cy="5" rx="9" ry="3"/><path d="M21 12c0 1.66-4 3-9 3s-9-1.34-9-3"/><path d="M3 5v14c0 1.66 4 3 9 3s9-1.34 9-3V5"/></svg>
    DATA
  </button>
  <button class="mbtn" data-sec="about" type="button">
    <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="12" cy="12" r="10"/><path d="M12 16v-4M12 8h.01"/></svg>
    ABOUT
  </button>
</nav>

<script>
const bandLbl=['20','25','31.5','40','50','63','80','100','125','160','200','250','315','400','500','630','800','1k','1.25k','1.6k','2k','2.5k','3.15k','4k','5k','6.3k','8k','10k','12.5k','16k','20k'];
const fftTicks=[{f:20,l:'20'},{f:50,l:'50'},{f:100,l:'100'},{f:200,l:'200'},{f:500,l:'500'},{f:1000,l:'1k'},{f:2000,l:'2k'},{f:5000,l:'5k'},{f:10000,l:'10k'},{f:20000,l:'20k'}];
const clsCol=['#f0a06a','#32b8a6','#dd5a1e','#ef4444'];
const clsNam=['MOTOR','MOBIL','TRUK','BERAT'];

// Hamburger Drawer & Unified Section Routing
const drawer=document.getElementById('drawer'), drawerBg=document.getElementById('drawer-bg');
function openMenu(show){ drawer.classList.toggle('open',show); drawerBg.classList.toggle('open',show); }
document.getElementById('btn-menu').onclick=()=>openMenu(true);
document.getElementById('btn-close-menu').onclick=()=>openMenu(false);
drawerBg.onclick=()=>openMenu(false);

function goSec(name){
  document.querySelectorAll('.sec').forEach(s=>s.classList.toggle('active',s.id==='sec-'+name));
  document.querySelectorAll('[data-sec]').forEach(b=>b.classList.toggle('active',b.dataset.sec===name));
  openMenu(false);
  if(name==='data') loadCsvTable();
}
document.querySelectorAll('[data-sec]').forEach(b=>b.onclick=()=>goSec(b.dataset.sec));

// Visualizer Tabs
let vizMode='split';
document.querySelectorAll('[data-viz]').forEach(b=>{
  b.onclick=()=>{
    vizMode=b.dataset.viz;
    document.querySelectorAll('[data-viz]').forEach(x=>x.classList.toggle('active',x===b));
    const ps=document.getElementById('pane-split'), pw=document.getElementById('pane-wav');
    const cF=document.getElementById('cv-fft').parentElement, cO=document.getElementById('cv-oct').parentElement;
    if(vizMode==='wav'){ ps.style.display='none'; pw.style.display='block'; }
    else {
      pw.style.display='none'; ps.style.display='grid';
      cF.style.display=(vizMode==='oct')?'none':'block';
      cO.style.display=(vizMode==='fft')?'none':'block';
      ps.style.gridTemplateColumns=(vizMode==='split' && innerWidth>=920)?'1fr 1.35fr':'1fr';
    }
  };
});

let usePkHold=false, freezeTime=false, freezeSpec=false;
const octPk=new Array(31).fill(20), fftPk=new Array(96).fill(20);
document.getElementById('btn-pkhold').onclick=()=>{
  usePkHold=!usePkHold; if(!usePkHold){octPk.fill(20); fftPk.fill(20);}
  document.getElementById('btn-pkhold').classList.toggle('active',usePkHold);
};
document.getElementById('btn-freeze-t').onclick=()=>{
  freezeTime=!freezeTime; document.getElementById('btn-freeze-t').classList.toggle('active',freezeTime);
};
document.getElementById('btn-freeze-s').onclick=()=>{
  freezeSpec=!freezeSpec; document.getElementById('btn-freeze-s').classList.toggle('active',freezeSpec);
};
document.getElementById('btn-png').onclick=()=>{
  const id=(vizMode==='wav')?'cv-wav-big':(vizMode==='oct'?'cv-oct':'cv-fft');
  const a=document.createElement('a'); a.download='suara_'+id+'.png'; a.href=document.getElementById(id).toDataURL(); a.click();
};

// Calibration Handler with Instant Feedback Toast
async function doCal(q){
  try{
    const r=await(await fetch('/api/cal?'+q,{cache:'no-store'})).json();
    const t=document.getElementById('cal-toast');
    t.textContent='Tersimpan di NVS Offset '+(r.offset_db>=0?'+':'')+Number(r.offset_db).toFixed(2)+' dB';
    t.style.display='block';
    setTimeout(()=>t.style.display='none',3500);
    pollLive();
  }catch(e){}
}

// Camera Controls
let vflip=1, hmir=0, camSleep=0, streamStarted=false, fallbackTimer=null;
document.getElementById('btn-sleep').onclick=()=>{
  camSleep^=1; fetch('/api/camera/ctrl?sleep='+camSleep);
  document.getElementById('btn-sleep').classList.toggle('active',!!camSleep);
};
document.getElementById('btn-vflip').onclick=()=>{
  vflip^=1; fetch('/api/camera/ctrl?vflip='+vflip);
  document.getElementById('btn-vflip').classList.toggle('active',!!vflip);
};
document.getElementById('btn-hmir').onclick=()=>{
  hmir^=1; fetch('/api/camera/ctrl?hmirror='+hmir);
  document.getElementById('btn-hmir').classList.toggle('active',!!hmir);
};

function syncCameraState(camOk, aiFps, vidFps){
  const img=document.getElementById('cam'), off=document.getElementById('cam-off-msg'), hud=document.getElementById('cam-hud');
  if(!camOk){
    img.style.display='none'; hud.style.display='none'; off.style.display='block';
    document.getElementById('cv-fps-badge').textContent='Mode Audio Dingin';
    return;
  }
  off.style.display='none'; img.style.display='block'; hud.style.display='flex';
  document.getElementById('cv-fps-badge').textContent='AI '+aiFps.toFixed(1)+' FPS';
  document.getElementById('hud-fps').textContent='AI '+aiFps.toFixed(1)+' FPS Video '+vidFps.toFixed(1)+' FPS';
  if(!streamStarted){
    streamStarted=true;
    img.src='http://'+location.hostname+':81/stream';
    img.onerror=()=>{
      if(fallbackTimer) return;
      fallbackTimer=setInterval(()=>{ img.src='/api/camera/frame?t='+Date.now(); },150);
    };
  }
}

// Live Session Log & CSV Export (UTF-8)
let sessStart=Date.now();
const hist=[];
const sessRows=[];
let lastCsvText='';

document.getElementById('btn-rst-sess').onclick=()=>{
  hist.length=0; sessRows.length=0; octPk.fill(20); fftPk.fill(20); sessStart=Date.now();
  fetch('/api/session/reset');
};

function downloadSessionCsv(){
  let csv='waktu_lokal,laeq_db,lceq_db,lzeq_db,laf_db,las_db,lc_peak_db,dom_hz\n';
  sessRows.forEach(r=>{ csv+=r.join(',')+'\n'; });
  const blob=new Blob([csv],{type:'text/csv;charset=utf-8'});
  const a=document.createElement('a');
  a.href=URL.createObjectURL(blob);
  a.download='suara_sesi_1detik.csv';
  a.click();
}

async function loadCsvTable(){
  try{
    const txt=await(await fetch('/api/history.csv?inline=1',{cache:'no-store'})).text();
    lastCsvText=txt;
    const lines=txt.trim().split('\n');
    const tb=document.getElementById('csv-body');
    if(lines.length<=1){
      tb.innerHTML='<tr><td colspan="11">Belum ada rekaman 1 menitan di LittleFS. Tunggu 1 menit pertama untuk pencatatan otomatis.</td></tr>';
      document.getElementById('csv-meta').textContent='0 baris tersimpan';
      return;
    }
    const rows=lines.slice(1).reverse().slice(0,25);
    document.getElementById('csv-meta').textContent=(lines.length-1)+' baris di Flash';
    tb.innerHTML=rows.map(line=>{
      const c=line.split(',');
      return `<tr><td>${c[0]}</td><td>${c[1]}</td><td><b>${c[2]}</b></td><td>${c[3]}</td><td>${c[4]}</td><td>${c[5]}</td><td>${c[6]}</td><td>${c[9]}</td><td>${c[10]}</td><td>${c[11]}</td><td>${c[12]}</td></tr>`;
    }).join('');
  }catch(e){}
}
document.getElementById('btn-refresh-csv').onclick=loadCsvTable;
document.getElementById('btn-copy-csv').onclick=async()=>{
  if(!lastCsvText) await loadCsvTable();
  try{ await navigator.clipboard.writeText(lastCsvText); }catch(e){}
};

function fmt2(n){return String(n).padStart(2,'0');}
function fmtHz(h){return h>=1000?(h/1000).toFixed(2)+' kHz':h.toFixed(1)+' Hz';}
setInterval(()=>{
  const now=new Date();
  document.getElementById('clk-now').textContent=`${fmt2(now.getHours())}:${fmt2(now.getMinutes())}:${fmt2(now.getSeconds())}`;
  const sec=Math.floor((Date.now()-sessStart)/1000);
  document.getElementById('clk-sess').textContent=`Sesi ${fmt2(Math.floor(sec/3600))}:${fmt2(Math.floor((sec%3600)/60))}:${fmt2(sec%60)}`;
},500);

// Canvas Renderers (Dark Instrument Viewport Theme)
function drawTime(){
  const cv=document.getElementById('cv-time'), ctx=cv.getContext('2d'), W=cv.width, H=cv.height;
  ctx.fillStyle='#14161a'; ctx.fillRect(0,0,W,H);
  ctx.strokeStyle='#262a33'; ctx.lineWidth=1; ctx.font='10px Tahoma,sans-serif'; ctx.fillStyle='#8b919d';
  for(let db=20; db<=120; db+=20){
    const y=H-22-((db-20)/100)*(H-34);
    ctx.beginPath(); ctx.moveTo(34,y); ctx.lineTo(W-8,y); ctx.stroke();
    ctx.fillText(db+'',4,y+3);
  }
  if(hist.length<2) return;
  const pW=W-42, pH=H-34;
  const plot=(key,col,lw)=>{
    ctx.strokeStyle=col; ctx.lineWidth=lw; ctx.beginPath();
    hist.forEach((p,i)=>{
      const x=34+(i/Math.max(hist.length-1,1))*pW;
      const y=H-22-(Math.max(0,Math.min(100,p[key]-20))/100)*pH;
      if(i===0) ctx.moveTo(x,y); else ctx.lineTo(x,y);
    });
    ctx.stroke();
  };
  plot('las','#dd5a1e',1.5); plot('laf','#f0a06a',1.6); plot('laeq','#32b8a6',2.4);
  ctx.fillStyle='#b8bcc4';
  [0,Math.floor(hist.length/2),hist.length-1].forEach(idx=>{
    const x=34+(idx/Math.max(hist.length-1,1))*pW;
    ctx.fillText(hist[idx].t, Math.min(W-54,Math.max(34,x-22)), H-6);
  });
}

function drawWave(cvId, wave){
  const cv=document.getElementById(cvId), ctx=cv.getContext('2d'), W=cv.width, H=cv.height;
  ctx.fillStyle='#14161a'; ctx.fillRect(0,0,W,H);
  ctx.strokeStyle='#262a33'; ctx.lineWidth=1;
  ctx.beginPath(); ctx.moveTo(0,H/2); ctx.lineTo(W,H/2); ctx.stroke();
  ctx.strokeStyle='#32b8a6'; ctx.lineWidth=2.2; ctx.beginPath();
  const n=wave.length||64;
  for(let i=0;i<n;i++){
    const x=(i/(n-1))*W, y=(H/2)-(wave[i]/127)*(H*0.42);
    if(i===0) ctx.moveTo(x,y); else ctx.lineTo(x,y);
  }
  ctx.stroke();
}

function drawOctave(oct){
  const cv=document.getElementById('cv-oct'), ctx=cv.getContext('2d'), W=cv.width, H=cv.height;
  ctx.fillStyle='#14161a'; ctx.fillRect(0,0,W,H);
  const n=oct.length||31, padL=30, bw=(W-padL-8)/n;
  ctx.strokeStyle='#262a33'; ctx.font='9px Tahoma,sans-serif'; ctx.fillStyle='#8b919d';
  for(let db=20; db<=120; db+=20){
    const y=H-22-((db-20)/100)*(H-32);
    ctx.beginPath(); ctx.moveTo(padL,y); ctx.lineTo(W-6,y); ctx.stroke();
    ctx.fillText(db+'',2,y+3);
  }
  for(let i=0;i<n;i++){
    const v=Math.max(20,Math.min(120,oct[i]||20));
    if(usePkHold && v>octPk[i]) octPk[i]=v;
    const bh=((v-20)/100)*(H-32), x=padL+i*bw+1.5;
    ctx.fillStyle=v>85?'#ef4444':(v>70?'#dd5a1e':'#32b8a6');
    ctx.fillRect(x, H-22-bh, Math.max(3,bw-3), bh);
    if(usePkHold){
      const py=H-22-((Math.max(20,Math.min(120,octPk[i]))-20)/100)*(H-32);
      ctx.fillStyle='#f0a06a'; ctx.fillRect(x, py-1, Math.max(3,bw-3), 2);
    }
    if(i%3===0 || i===n-1){ ctx.fillStyle='#b8bcc4'; ctx.fillText(bandLbl[i]||'', x-2, H-6); }
  }
}

function drawFft(fft, top3){
  const cv=document.getElementById('cv-fft'), ctx=cv.getContext('2d'), W=cv.width, H=cv.height;
  ctx.fillStyle='#14161a'; ctx.fillRect(0,0,W,H);
  const padL=30, pW=W-padL-8, pH=H-32;
  ctx.strokeStyle='#262a33'; ctx.lineWidth=1; ctx.font='9px Tahoma,sans-serif'; ctx.fillStyle='#8b919d';
  for(let db=20; db<=120; db+=20){
    const y=H-22-((db-20)/100)*pH;
    ctx.beginPath(); ctx.moveTo(padL,y); ctx.lineTo(W-8,y); ctx.stroke();
    ctx.fillText(db+'',2,y+3);
  }
  const logR=Math.log(20000/20);
  fftTicks.forEach(tk=>{
    const x=padL+(Math.log(tk.f/20)/logR)*pW;
    ctx.beginPath(); ctx.moveTo(x,10); ctx.lineTo(x,H-22); ctx.stroke();
    ctx.fillText(tk.l, Math.min(W-24,x-6), H-6);
  });
  if(!fft || !fft.length) return;
  const n=fft.length;
  if(usePkHold){
    ctx.strokeStyle='rgba(240,160,106,.8)'; ctx.lineWidth=1.2; ctx.beginPath();
    for(let i=0;i<n;i++){
      const v=Math.max(20,Math.min(120,fft[i]||20));
      if(v>fftPk[i]) fftPk[i]=v;
      const x=padL+(i/(n-1))*pW, y=H-22-((fftPk[i]-20)/100)*pH;
      if(i===0) ctx.moveTo(x,y); else ctx.lineTo(x,y);
    }
    ctx.stroke();
  }
  const grad=ctx.createLinearGradient(0,10,0,H-22);
  grad.addColorStop(0,'rgba(221,90,30,.48)'); grad.addColorStop(1,'rgba(221,90,30,.02)');
  ctx.beginPath();
  for(let i=0;i<n;i++){
    const v=Math.max(20,Math.min(120,fft[i]||20));
    const x=padL+(i/(n-1))*pW, y=H-22-((v-20)/100)*pH;
    if(i===0){ ctx.moveTo(x,H-22); ctx.lineTo(x,y); } else ctx.lineTo(x,y);
  }
  ctx.lineTo(padL+pW, H-22); ctx.closePath(); ctx.fillStyle=grad; ctx.fill();
  ctx.strokeStyle='#f0a06a'; ctx.lineWidth=2; ctx.beginPath();
  for(let i=0;i<n;i++){
    const v=Math.max(20,Math.min(120,fft[i]||20));
    const x=padL+(i/(n-1))*pW, y=H-22-((v-20)/100)*pH;
    if(i===0) ctx.moveTo(x,y); else ctx.lineTo(x,y);
  }
  ctx.stroke();
  if(top3 && top3.length){
    top3.forEach((pk,idx)=>{
      const [hz,db]=pk;
      if(hz<20 || db<22) return;
      const x=padL+(Math.log(Math.min(20000,Math.max(20,hz))/20)/logR)*pW;
      const y=H-22-((Math.max(20,Math.min(120,db))-20)/100)*pH;
      ctx.fillStyle=idx===0?'#32b8a6':'#f0a06a';
      ctx.beginPath(); ctx.arc(x,y,3.8,0,6.283); ctx.fill();
      ctx.fillText(fmtHz(hz), Math.min(W-60,Math.max(padL+2,x-14)), Math.max(18,y-7));
    });
  }
}

function drawDetections(dets){
  const ov=document.getElementById('ov'), ctx=ov.getContext('2d');
  ctx.clearRect(0,0,ov.width,ov.height);
  if(!dets || !dets.length) return;
  const cw=ov.width/12, ch=ov.height/12;
  ctx.font='bold 10px Tahoma,sans-serif';
  dets.forEach(d=>{
    const [cls,gx,gy,conf]=d;
    const x=gx*cw, y=gy*ch;
    ctx.strokeStyle=clsCol[cls]||'#32b8a6'; ctx.lineWidth=2;
    ctx.strokeRect(x+1,y+1,cw-2,ch-2);
    ctx.fillStyle=clsCol[cls]||'#32b8a6';
    ctx.fillText((clsNam[cls]||'OBJ')+' '+(conf*100).toFixed(0)+'%', x+2, Math.max(10,y-2));
  });
}

let lastSecLogged=0;
async function pollLive(){
  try{
    const d=await(await fetch('/api/live',{cache:'no-store'})).json();
    document.getElementById('laeq').textContent=d.laeq.toFixed(1);
    document.getElementById('laeq-sess').textContent=d.laeq_sess.toFixed(1);
    document.getElementById('lae').textContent=d.lae_sel.toFixed(1);
    document.getElementById('lceq').textContent=d.lceq.toFixed(1);
    document.getElementById('lzeq').textContent=d.lzeq.toFixed(1);
    document.getElementById('laf').textContent=d.laf.toFixed(1);
    document.getElementById('las').textContent=d.las.toFixed(1);
    document.getElementById('lafmax').textContent=d.laf_max.toFixed(1);
    document.getElementById('lasmax').textContent=d.las_max.toFixed(1);
    document.getElementById('lcpk').textContent=d.lc_peak.toFixed(1);
    document.getElementById('lapk').textContent=d.la_peak.toFixed(1);
    document.getElementById('p-l10').textContent=d.l10.toFixed(1);
    document.getElementById('p-l50').textContent=d.l50.toFixed(1);
    document.getElementById('p-l90').textContent=d.l90.toFixed(1);
    document.getElementById('p-l95').textContent=d.l95.toFixed(1);
    document.getElementById('fft-lat').textContent='Hitung '+(Number(d.fft_us||0)/1000).toFixed(2)+' ms';
    document.getElementById('cal-off-txt').textContent='Offset '+(d.cal_off>=0?'+':'')+d.cal_off.toFixed(2)+' dB';

    if(d.top3 && d.top3.length>=3){
      document.getElementById('dom1-hz').textContent=fmtHz(d.top3[0][0]);
      document.getElementById('dom1-db').textContent=d.top3[0][1].toFixed(1)+' dB';
      document.getElementById('dom2-hz').textContent=fmtHz(d.top3[1][0]);
      document.getElementById('dom2-db').textContent=d.top3[1][1].toFixed(1)+' dB';
      document.getElementById('dom3-hz').textContent=fmtHz(d.top3[2][0]);
      document.getElementById('dom3-db').textContent=d.top3[2][1].toFixed(1)+' dB';
    }

    const calB=document.getElementById('cal-badge');
    calB.textContent=d.user_cal?'Terkalibrasi':'Kalibrasi Pabrik';
    calB.className='status-chip '+(d.user_cal?'ok':'warn');

    const ovlB=document.getElementById('ovl-badge');
    if(d.ovl){ ovlB.textContent='Overload'; ovlB.className='status-chip err'; }
    else if(d.und){ ovlB.textContent='Bawah Rentang'; ovlB.className='status-chip'; }
    else { ovlB.textContent='Rentang Aman'; ovlB.className='status-chip ok'; }

    const pct=Math.max(0,Math.min(100,((d.laeq-20)/100)*100));
    document.getElementById('spl-fill').style.width=pct.toFixed(1)+'%';

    const now=new Date();
    const ts=`${fmt2(now.getHours())}:${fmt2(now.getMinutes())}:${fmt2(now.getSeconds())}`;
    if(!freezeTime){
      hist.push({t:ts, laeq:d.laeq, laf:d.laf, las:d.las});
      if(hist.length>120) hist.shift();
      drawTime();
    }
    const secNow=Math.floor(Date.now()/1000);
    if(secNow!==lastSecLogged){
      lastSecLogged=secNow;
      sessRows.push([now.toISOString(),d.laeq.toFixed(2),d.lceq.toFixed(2),d.lzeq.toFixed(2),d.laf.toFixed(2),d.las.toFixed(2),d.lc_peak.toFixed(2),d.dom_hz.toFixed(1)]);
      if(sessRows.length>3600) sessRows.shift();
    }
    if(!freezeSpec){
      drawWave('cv-wav-mini', d.wave);
      drawWave('cv-wav-big', d.wave);
      drawOctave(d.oct);
      drawFft(d.fft, d.top3);
    }
    drawDetections(d.det);
  }catch(e){}
}
setInterval(pollLive, 350); pollLive();

let knownBuildId=null;
async function pollStatus(){
  try{
    const d=await(await fetch('/api/status',{cache:'no-store'})).json();
    if(d.build_id){
      if(knownBuildId && knownBuildId!==d.build_id){ location.reload(); return; }
      knownBuildId=d.build_id;
    }
    document.getElementById('live-pill').className='status-chip ok num';
    document.getElementById('live-txt').textContent='LIVE';
    document.getElementById('d-recs').textContent=d.storage.records;
    document.getElementById('d-cap').textContent=d.storage.capacity_days.toFixed(1)+' hari';
    document.getElementById('d-used').textContent=(d.storage.used_bytes/1024).toFixed(1)+' KB';
    document.getElementById('d-sram').textContent=(d.memory.sram_free/1024).toFixed(0)+' KB';
    document.getElementById('d-psram').textContent=(d.memory.psram_free/1048576).toFixed(2)+' MB';
    document.getElementById('d-oled').textContent=d.hardware.oled_ok?'Aktif 0x3C':'Tidak Terdeteksi';
    document.getElementById('drawer-hw').textContent=`Mikrofon ${d.hardware.mic_ok?'Aktif':'Galat'} OLED ${d.hardware.oled_ok?'Aktif':'Mati'} SRAM ${(d.memory.sram_free/1024).toFixed(0)} KB`;
    document.getElementById('c-moto').textContent=d.ai.counts.motorcycle;
    document.getElementById('c-car').textContent=d.ai.counts.car;
    document.getElementById('c-truck').textContent=d.ai.counts.truck;
    document.getElementById('c-heavy').textContent=d.ai.counts.heavy_vehicle;
    document.getElementById('m-moto').textContent=d.ai.reconstructed_laeq.mute_motorcycle.toFixed(1)+' dBA';
    document.getElementById('m-car').textContent=d.ai.reconstructed_laeq.mute_car.toFixed(1)+' dBA';
    document.getElementById('m-truck').textContent=d.ai.reconstructed_laeq.mute_truck.toFixed(1)+' dBA';
    document.getElementById('m-heavy').textContent=d.ai.reconstructed_laeq.mute_heavy_vehicle.toFixed(1)+' dBA';
    syncCameraState(d.hardware.cam_ok, d.ai.fps||0, d.ai.stream_fps||0);
    document.getElementById('raw').textContent=JSON.stringify(d,null,2);
  }catch(e){
    document.getElementById('live-pill').className='status-chip warn num';
    document.getElementById('live-txt').textContent='MENYAMBUNG';
  }
}
document.addEventListener('visibilitychange',()=>{ if(!document.hidden){ pollLive(); pollStatus(); } });
setInterval(pollStatus, 2000); pollStatus();
loadCsvTable();
</script></body></html>
)rawliteral";
