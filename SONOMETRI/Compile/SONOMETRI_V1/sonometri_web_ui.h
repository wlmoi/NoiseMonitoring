#pragma once

#include <Arduino.h>

// ============================================================================
// SONOMETRI V1 — Standalone Offline-First Local Web Dashboard (ZERO CDN)
// ============================================================================
// Flow:
//   1. Intro Splash Screen (SONOMETRI V1 — TA22 Noise Monitoring)
//   2. Login Gate (Username: TA22, Password: password)
//      verified directly by ESP32-S3 backend (/api/login -> session token)
//   3. Live Acoustic Dashboard:
//      - 10 s regular measurements (LAeq, LZeq, Dominan Hz) + 125 ms live
//      - Baseline calibration offset Δ_cal (dB) live control + formula
//      - 0 mW mode-aware battery estimator
//      - Storage health (SEHAT/TERTUNDA/GAGAL/OVERFLOW) & CSV export
// ============================================================================

namespace sonometri_web {

static const char kDashboardHtml[] PROGMEM = R"HTML(<!doctype html>
<html lang="id">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<title>SONOMETRI V1 — Pemantauan Kebisingan Lingkungan</title>
<style>
  :root{
    --bg:#0b1120;--card:#111c33;--card2:#162440;--fg:#f8fafc;--mut:#94a3b8;
    --line:#243452;--ok:#22c55e;--warn:#f59e0b;--err:#ef4444;--acc:#38bdf8;--acc2:#0284c7
  }
  *{box-sizing:border-box;font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif}
  body{margin:0;background:var(--bg);color:var(--fg);min-height:100vh}
  .hidden{display:none!important}

  /* INTRO SPLASH */
  #introView{
    position:fixed;inset:0;z-index:200;display:flex;flex-direction:column;align-items:center;justify-content:center;
    padding:24px;text-align:center;
    background:radial-gradient(circle at 50% 30%,#172a4f 0%,#0b1120 72%);
    transition:opacity .45s ease
  }
  .logo-bars{display:flex;align-items:flex-end;gap:6px;height:56px;margin-bottom:18px}
  .logo-bars span{width:9px;border-radius:6px;background:linear-gradient(180deg,#38bdf8,#0284c7);animation:eq 1.15s ease-in-out infinite}
  .logo-bars span:nth-child(1){height:22px;animation-delay:0s}
  .logo-bars span:nth-child(2){height:42px;animation-delay:.12s}
  .logo-bars span:nth-child(3){height:56px;animation-delay:.24s}
  .logo-bars span:nth-child(4){height:36px;animation-delay:.36s}
  .logo-bars span:nth-child(5){height:26px;animation-delay:.48s}
  @keyframes eq{0%,100%{transform:scaleY(.55);opacity:.75}50%{transform:scaleY(1);opacity:1}}
  .intro-tag{font-size:11px;letter-spacing:.18em;text-transform:uppercase;color:var(--acc);font-weight:700;margin-bottom:8px}
  .intro-title{font-size:clamp(28px,6vw,40px);font-weight:800;letter-spacing:-.02em;margin:0}
  .intro-sub{color:var(--mut);font-size:14px;max-width:440px;line-height:1.55;margin:10px 0 22px}
  .prog-track{width:min(280px,78vw);height:6px;border-radius:999px;background:#1e293b;overflow:hidden;margin-bottom:20px}
  .prog-fill{height:100%;width:0%;background:linear-gradient(90deg,#38bdf8,#22c55e);animation:loadbar 1.7s ease forwards}
  @keyframes loadbar{from{width:0%}to{width:100%}}

  /* LOGIN PAGE */
  #loginView{
    min-height:100vh;display:flex;align-items:center;justify-content:center;padding:20px;
    background:radial-gradient(circle at 50% 20%,#162440 0%,#0b1120 70%)
  }
  .login-card{
    width:100%;max-width:400px;background:var(--card);border:1px solid var(--line);
    border-radius:16px;padding:26px 22px;box-shadow:0 20px 50px rgba(0,0,0,.45)
  }
  .login-head{text-align:center;margin-bottom:20px}
  .login-head h2{margin:6px 0 4px;font-size:22px}
  .login-head p{margin:0;font-size:12.5px;color:var(--mut)}
  .field{margin-bottom:14px}
  .field label{display:block;font-size:12px;color:var(--mut);font-weight:600;margin-bottom:6px;letter-spacing:.03em}
  .field input{
    width:100%;padding:11px 12px;border-radius:10px;border:1px solid #334155;
    background:#0b1120;color:var(--fg);font-size:14px;outline:none
  }
  .field input:focus{border-color:var(--acc)}
  .pw-wrap{position:relative}
  .pw-toggle{
    position:absolute;right:8px;top:50%;transform:translateY(-50%);
    background:transparent;border:none;color:var(--mut);font-size:12px;cursor:pointer;padding:6px 8px
  }
  .login-err{
    background:rgba(239,68,68,.14);border:1px solid rgba(239,68,68,.45);color:#fecaca;
    padding:9px 11px;border-radius:9px;font-size:12.5px;margin-bottom:14px
  }
  .btn-full{width:100%;padding:11px;font-size:14px;font-weight:700;border-radius:10px}
  .login-foot{margin-top:14px;text-align:center;font-size:11.5px;color:var(--mut)}

  /* DASHBOARD */
  #appView{max-width:1080px;margin:0 auto;padding:14px}
  .topbar{
    display:flex;flex-wrap:wrap;align-items:center;justify-content:space-between;gap:10px;
    padding-bottom:12px;margin-bottom:14px;border-bottom:1px solid var(--line)
  }
  h1{margin:0;font-size:20px}
  .sub{color:var(--mut);font-size:12px;margin-top:3px}
  .grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(160px,1fr));gap:10px;margin-bottom:12px}
  .card{background:var(--card);border-radius:12px;padding:14px;border:1px solid var(--line);margin-bottom:12px}
  .grid .card{margin-bottom:0}
  table.ftbl{width:100%;border-collapse:collapse;font-size:12px;margin-top:8px}
  table.ftbl th,table.ftbl td{padding:6px 8px;border-bottom:1px solid var(--line);text-align:left;font-variant-numeric:tabular-nums}
  table.ftbl th{color:var(--mut);font-size:11px;text-transform:uppercase}
  .src-FLASH{color:#86efac;font-weight:700} .src-RAM{color:#fde68a;font-weight:700}
  .lbl{font-size:11px;color:var(--mut);text-transform:uppercase;letter-spacing:.05em;font-weight:700}
  .val{font-size:28px;font-weight:700;margin-top:4px;font-variant-numeric:tabular-nums}
  .unit{font-size:13px;color:var(--mut);font-weight:500}
  .bar-track{height:10px;border-radius:999px;background:#0b1120;border:1px solid var(--line);overflow:hidden;margin-top:10px}
  .bar-fill{height:100%;width:0%;background:linear-gradient(90deg,#22c55e 0%,#eab308 60%,#f97316 82%,#ef4444 100%);transition:width .25s}
  .badge{display:inline-block;padding:3px 10px;border-radius:999px;font-size:12px;font-weight:700}
  .b-SEHAT{background:#14532d;color:#86efac} .b-TERTUNDA{background:#78350f;color:#fde68a}
  .b-GAGAL,.b-OVERFLOW{background:#7f1d1d;color:#fecaca}
  .row{display:flex;flex-wrap:wrap;gap:8px;align-items:center;margin-top:9px}
  button,a.btn,select,input{
    background:#0b1120;color:var(--fg);border:1px solid #334155;border-radius:9px;
    padding:8px 12px;font-size:13px;text-decoration:none
  }
  button,a.btn{cursor:pointer;background:var(--acc2);border-color:#0369a1;font-weight:600}
  button.sec,a.btn.sec{background:#1e293b;border-color:#334155}
  button.danger{background:#7f1d1d;border-color:#991b1b}
  .hint{font-size:12px;color:var(--mut);margin-top:6px;line-height:1.45}
  pre{background:#060a14;padding:10px;border-radius:9px;overflow:auto;font-size:11px;color:#cbd5e1;margin:8px 0 0;max-height:240px}
</style>
</head>
<body>

<!-- 1. INTRO SCREEN -->
<section id="introView">
  <div class="logo-bars" aria-hidden="true"><span></span><span></span><span></span><span></span><span></span></div>
  <div class="intro-tag">TA22 • Institut Teknologi Bandung</div>
  <h1 class="intro-title">SONOMETRI V1</h1>
  <p class="intro-sub">Sistem Pemantauan Kebisingan Lingkungan Mandiri berbasis ESP32-S3 dan Mikrofon MEMS INMP441 (48 kHz, Pembobotan IEC 61672-1).</p>
  <div class="prog-track"><div class="prog-fill"></div></div>
  <button onclick="finishIntro()">Masuk ke Halaman Login</button>
</section>

<!-- 2. LOGIN GATE -->
<section id="loginView" class="hidden">
  <div class="login-card">
    <div class="login-head">
      <div class="intro-tag" style="margin-bottom:4px">Autentikasi Akses Node</div>
      <h2>Masuk ke SONOMETRI</h2>
      <p>Masukkan username dan password untuk mengakses dasbor lokal</p>
    </div>
    <div id="loginErr" class="login-err hidden"></div>
    <form id="loginForm" onsubmit="doLogin(event)">
      <div class="field">
        <label for="uInp">Username</label>
        <input id="uInp" type="text" autocomplete="username" placeholder="Masukkan username" required>
      </div>
      <div class="field">
        <label for="pInp">Password</label>
        <div class="pw-wrap">
          <input id="pInp" type="password" autocomplete="current-password" placeholder="Masukkan password" required>
          <button type="button" class="pw-toggle" onclick="togglePw()">Lihat</button>
        </div>
      </div>
      <button type="submit" class="btn-full" id="loginBtn">Masuk Dasbor</button>
    </form>
    <div class="login-foot">SONOMETRI V1 • Akses Lokal Offline 192.168.4.1</div>
  </div>
</section>

<!-- 3. MAIN DASHBOARD -->
<main id="appView" class="hidden">
  <div class="topbar">
    <div>
      <h1>SONOMETRI V1 — Dasbor Lokal Mandiri</h1>
      <div class="sub">Sampling 48 kHz • Interval 10 s (80 × 125 ms) • Kamera OFF • microSD OFF • Login Aktif</div>
    </div>
    <div class="row" style="margin-top:0">
      <span id="micBadge" class="badge b-SEHAT">INMP441 AKTIF</span>
      <button class="danger" onclick="doLogout()">Keluar</button>
    </div>
  </div>

  <div class="grid">
    <div class="card"><div class="lbl">LAeq,10s</div><div class="val"><span id="la10">--</span> <span class="unit">dBA</span></div></div>
    <div class="card"><div class="lbl">LZeq,10s</div><div class="val"><span id="lz10">--</span> <span class="unit">dBZ</span></div></div>
    <div class="card"><div class="lbl">Dominan 10s</div><div class="val"><span id="dom">--</span> <span class="unit" id="domu">Hz</span></div></div>
    <div class="card"><div class="lbl">LAeq,125ms (Live)</div><div class="val"><span id="la125">--</span> <span class="unit">dBA</span></div></div>
    <div class="card"><div class="lbl">Baterai (0 mW)</div><div class="val"><span id="batPct">--</span> <span class="unit" id="batHr">%</span></div></div>
  </div>

  <div class="card">
    <div class="lbl">Level Suara Real-Time (20 – 110 dB) &amp; Spektrum 22 Pita 1/3 Oktaf Live (63 Hz – 8 kHz)</div>
    <div class="bar-track"><div id="splBar" class="bar-fill"></div></div>
    <canvas id="octCvs" width="660" height="140" style="width:100%;height:140px;margin-top:10px;background:#060a14;border:1px solid var(--line);border-radius:9px;display:block"></canvas>
    <div class="hint" id="liveMeta">Menunggu data dari sensor INMP441...</div>
  </div>

  <div class="card">
    <div class="lbl">Konstanta Kalibrasi Offset (Δcal dalam dB) &amp; Profil Mikrofon</div>
    <div class="row">
      <select id="micProf">
        <option value="0">MIC-0M (Internal INMP441)</option>
        <option value="1">MIC-1M (Head Eksternal 1 m)</option>
        <option value="2">MIC-10M (Head Eksternal 10 m - BELUM DIUJI)</option>
      </select>
      <input id="calOff" type="number" step="0.1" value="0.0" style="width:105px" title="Offset kalibrasi dB">
      <button onclick="saveCfg()">Terapkan &amp; Simpan NVS</button>
      <button class="sec" onclick="applyMinus20()">Uji −20,0 dB</button>
      <button class="sec" onclick="resetCalZero()">Reset 0,0 dB</button>
    </div>
    <div class="hint">
      Rumus: <b>L_hasil = L_mentah + Δcal</b> (ekuivalen mengalikan tekanan dengan 10^(Δcal/20)).
      Jika pembacaan lebih tinggi +20 dB dari SLM acuan, isi <b>-20.0</b>. Nilai tersimpan permanen di NVS.
    </div>
  </div>

  <div class="card">
    <div class="lbl">Estimasi Daya Powerbank (Mode-Aware Software, 0 mW Tambahan)</div>
    <div class="row">
      <span id="batInfo" style="font-size:13px;color:var(--mut)">Memuat...</span>
      <input id="batWh" type="number" step="0.5" value="29.0" style="width:90px" title="Kapasitas Wh berguna">
      <button class="sec" onclick="resetBat()">Reset Baterai 100%</button>
    </div>
  </div>

  <div class="card">
    <div class="lbl">Koneksi Wi-Fi Internet &amp; Sinkronisasi Cloud (https://sonometri.vercel.app)</div>
    <div class="row">
      <span id="cloudBadge" class="badge b-TERTUNDA">MENUNGGU WI-FI</span>
      <span id="cloudSummary" style="font-size:13px;color:var(--mut)">Memuat status koneksi cloud...</span>
    </div>
    <div class="row">
      <input id="wifiSsid" type="text" placeholder="SSID Wi-Fi Internet" style="min-width:170px">
      <input id="wifiPass" type="password" placeholder="Password Wi-Fi" style="min-width:150px">
      <button onclick="saveWifi()">Hubungkan &amp; Simpan Wi-Fi</button>
    </div>
  </div>

  <div class="card">
    <div class="lbl">Penyimpanan Flash Internal (LittleFS 62 Hari) &amp; Pembacaan Data dari Flash</div>
    <div class="row">
      <span id="hbadge" class="badge b-SEHAT">SEHAT</span>
      <span id="stoSummary" style="font-size:13px;color:var(--mut)">Memuat...</span>
    </div>
    <div class="row">
      <button onclick="loadFlashTable()">Baca Data dari Flash</button>
      <button class="sec" onclick="doFlush()">Simpan Buffer ke Flash (Flush)</button>
      <button class="sec" onclick="syncFlashCloud()">Kirim Data Flash ke Web Cloud</button>
      <a class="btn" id="csv10Link" href="#" download="sonometri_10s.csv">Unduh CSV 10s (Flash)</a>
      <a class="btn sec" id="csv125Link" href="#" download="sonometri_trace_125ms.csv">Unduh Trace 125ms (RAM)</a>
      <button id="btnInitLfs" class="danger hidden" onclick="initLfs()">Inisialisasi Flash LittleFS</button>
    </div>
    <div style="overflow-x:auto">
      <table class="ftbl">
        <thead><tr><th>ID</th><th>Sumber</th><th>Waktu (s)</th><th>Sampel</th><th>LAeq (dBA)</th><th>LZeq (dBZ)</th><th>Dom (Hz)</th><th>Status</th></tr></thead>
        <tbody id="flashRows"><tr><td colspan="8" style="color:var(--mut)">Klik "Baca Data dari Flash" untuk memuat rekaman 10 detik tersimpan...</td></tr></tbody>
      </table>
    </div>
  </div>

  <div class="card">
    <div class="lbl">Diagnostik JSON Node (Live)</div>
    <pre id="rawJson">Menghubungkan ke /api/status...</pre>
  </div>
</main>

<script>
let authToken = sessionStorage.getItem('snm_token') || '';
let pollTimer = null;
let introDone = false;
let cfgSynced = false;

function showView(id){
  document.getElementById('introView').classList.toggle('hidden', id !== 'introView');
  document.getElementById('loginView').classList.toggle('hidden', id !== 'loginView');
  document.getElementById('appView').classList.toggle('hidden', id !== 'appView');
}

function togglePw(){
  const inp = document.getElementById('pInp');
  inp.type = (inp.type === 'password') ? 'text' : 'password';
}

async function finishIntro(){
  if (introDone) return;
  introDone = true;
  if (authToken) {
    try {
      const r = await fetch('/api/auth/check', {headers:{'X-Auth-Token': authToken}});
      if (r.ok) { enterDashboard(); return; }
    } catch(e){}
    authToken = '';
    sessionStorage.removeItem('snm_token');
  }
  showView('loginView');
  setTimeout(()=>document.getElementById('uInp').focus(), 60);
}

setTimeout(finishIntro, 1800);

async function doLogin(ev){
  ev.preventDefault();
  const errEl = document.getElementById('loginErr');
  errEl.classList.add('hidden');
  const u = document.getElementById('uInp').value.trim();
  const p = document.getElementById('pInp').value;
  try {
    const body = `username=${encodeURIComponent(u)}&password=${encodeURIComponent(p)}`;
    const r = await fetch('/api/login', {
      method: 'POST',
      headers: {'Content-Type':'application/x-www-form-urlencoded'},
      body
    });
    const d = await r.json();
    if (r.ok && d.ok && d.token) {
      authToken = d.token;
      sessionStorage.setItem('snm_token', authToken);
      document.getElementById('pInp').value = '';
      enterDashboard();
    } else {
      errEl.textContent = d.error || 'Username atau password salah.';
      errEl.classList.remove('hidden');
    }
  } catch(e) {
    errEl.textContent = 'Gagal menghubungi ESP32-S3: ' + e;
    errEl.classList.remove('hidden');
  }
}

function enterDashboard(){
  showView('appView');
  const q = encodeURIComponent(authToken);
  document.getElementById('csv10Link').href  = '/api/export/10s.csv?token=' + q;
  document.getElementById('csv125Link').href = '/api/trace/125ms.csv?token=' + q;
  cfgSynced = false;
  if (pollTimer) clearInterval(pollTimer);
  poll();
  loadFlashTable();
  pollTimer = setInterval(poll, 1000);
}

async function doLogout(){
  try { await fetch('/api/logout', {method:'POST', headers:{'X-Auth-Token': authToken}}); } catch(e){}
  authToken = '';
  sessionStorage.removeItem('snm_token');
  if (pollTimer) { clearInterval(pollTimer); pollTimer = null; }
  showView('loginView');
}

async function apiFetch(url, opts={}){
  opts.headers = Object.assign({'X-Auth-Token': authToken}, opts.headers || {});
  const r = await fetch(url, opts);
  if (r.status === 401) {
    authToken = '';
    sessionStorage.removeItem('snm_token');
    if (pollTimer) { clearInterval(pollTimer); pollTimer = null; }
    showView('loginView');
    throw new Error('Sesi berakhir, silakan login ulang');
  }
  return r;
}

async function poll(){
  try{
    const r = await apiFetch('/api/status');
    const d = await r.json();
    document.getElementById('la10').textContent  = d.last_laeq_10s_dba.toFixed(2);
    document.getElementById('lz10').textContent  = d.last_lzeq_10s_dbz.toFixed(2);
    document.getElementById('la125').textContent = d.laeq_125ms_dba.toFixed(1);
    const pct = Math.max(0, Math.min(100, ((d.laeq_125ms_dba - 20) / 90) * 100));
    document.getElementById('splBar').style.width = pct.toFixed(1) + '%';
    document.getElementById('liveMeta').textContent =
      `LAF: ${d.laf_dba.toFixed(1)} dBA | LZeq,125ms: ${d.lzeq_125ms_dbz.toFixed(1)} dBZ | Offset Aktif: ${d.cal_offset_db.toFixed(2)} dB | Saluran I2S: ${d.i2s_channel || 'L'}`;
    if (!cfgSynced) {
      document.getElementById('calOff').value = d.cal_offset_db.toFixed(1);
      cfgSynced = true;
    }
    if (typeof d.battery_pct_est === 'number') {
      document.getElementById('batPct').textContent = d.battery_pct_est.toFixed(1);
      document.getElementById('batHr').textContent = `% (~${d.battery_hours_left.toFixed(1)} j)`;
      document.getElementById('batInfo').textContent =
        `Sumber: ${d.battery_source} | Daya: ${d.battery_power_w.toFixed(2)} W | Terpakai: ${d.battery_used_wh.toFixed(2)} / ${d.battery_usable_wh.toFixed(1)} Wh`;
    }
    const liveHz = (typeof d.live_peak_hz === 'number' && d.live_peak_hz >= 20) ? Math.round(d.live_peak_hz) : null;
    const dom10Unknown = (d.last_dom_hz_10s === null || d.last_dom_hz_10s === 'UNKNOWN');
    const dispHz = liveHz !== null ? liveHz : (dom10Unknown ? null : d.last_dom_hz_10s);
    document.getElementById('dom').textContent  = dispHz === null ? 'UNKNOWN' : dispHz;
    document.getElementById('domu').textContent = dispHz === null ? '' : 'Hz';
    if (Array.isArray(d.oct22_db) && d.oct22_db.length === 22) drawOct22(d.oct22_db);
    const cb = document.getElementById('cloudBadge');
    if (d.sta_connected && d.cloud_tx_ok > 0) {
      cb.textContent = 'TERSAMBUNG CLOUD';
      cb.className = 'badge b-SEHAT';
    } else if (d.sta_connected) {
      cb.textContent = 'WI-FI OK / MENGIRIM';
      cb.className = 'badge b-TERTUNDA';
    } else {
      cb.textContent = 'MODE OFFLINE AP';
      cb.className = 'badge b-TERTUNDA';
    }
    document.getElementById('cloudSummary').textContent =
      `Wi-Fi: ${d.sta_connected ? (d.sta_ssid + ' (' + d.sta_ip + ', ' + d.sta_rssi + ' dBm)') : 'Belum terhubung'} | ` +
      `Cloud OK: ${d.cloud_tx_ok || 0} (Err: ${d.cloud_tx_err || 0}, HTTP: ${d.cloud_last_code || 0}) | Synced ID: ${d.cloud_synced_rec_id || 0}`;
    const btnLfs = document.getElementById('btnInitLfs');
    if (btnLfs) btnLfs.classList.toggle('hidden', !!d.lfs_mounted);
    const b = document.getElementById('hbadge');
    b.textContent = d.storage_health;
    b.className = 'badge b-' + d.storage_health;
    const usedKb = ((d.lfs_used_bytes || 0) / 1024).toFixed(1);
    const totKb  = ((d.lfs_total_bytes || 0) / 1024).toFixed(0);
    document.getElementById('stoSummary').textContent =
      `LFS: ${d.lfs_mounted?'OK':'BELUM SIAP'} (${usedKb}/${totKb} KB, ${d.total_chunks_saved} chunk, ${d.buffered_in_ram}/60 RAM) | ` +
      `SD: ${d.sd_enabled_build?(d.sd_mounted?'OK':'TIDAK SIAP'):'OFF'} | ` +
      `RecID: ${d.next_record_id - 1}`;
    document.getElementById('rawJson').textContent = JSON.stringify(d, null, 2);
  }catch(e){
    document.getElementById('rawJson').textContent = 'Error polling /api/status: ' + e;
  }
}

function drawOct22(vals){
  const c = document.getElementById('octCvs');
  if (!c) return;
  const ctx = c.getContext('2d');
  const W = c.width, H = c.height;
  ctx.clearRect(0, 0, W, H);
  const padL = 12, padR = 12, padT = 10, padB = 20;
  const bw = (W - padL - padR) / 22;
  const lbls = ['63','','100','','160','','250','','400','','630','','1k','','1.6k','','2.5k','','4k','','6.3k','8k'];
  for (let i = 0; i < 22; i++) {
    const v = Math.max(25, Math.min(115, vals[i]));
    const frac = (v - 25) / 90;
    const bh = Math.max(2, frac * (H - padT - padB));
    const x = padL + i * bw + 3;
    const y = H - padB - bh;
    ctx.fillStyle = frac > 0.72 ? '#f97316' : '#38bdf8';
    ctx.fillRect(x, y, Math.max(4, bw - 6), bh);
    if (lbls[i]) {
      ctx.fillStyle = '#94a3b8';
      ctx.font = '10px system-ui,sans-serif';
      ctx.textAlign = 'center';
      ctx.fillText(lbls[i], x + (bw - 6)/2, H - 5);
    }
  }
}
async function doFlush(){
  const r = await apiFetch('/api/flush',{method:'POST'});
  alert(await r.text());
  setTimeout(()=>{ poll(); loadFlashTable(); }, 600);
}
async function loadFlashTable(){
  try {
    const r = await apiFetch('/api/flash/recent');
    const d = await r.json();
    const tb = document.getElementById('flashRows');
    if (!d.records || d.records.length === 0) {
      tb.innerHTML = '<tr><td colspan="8" style="color:var(--mut)">Belum ada rekaman 10 detik. Tunggu 10 detik atau klik Simpan Buffer ke Flash.</td></tr>';
      return;
    }
    tb.innerHTML = d.records.slice().reverse().map(x =>
      `<tr><td>${x.record_id}</td><td class="src-${x.source}">${x.source}</td><td>${x.t_s}</td><td>${x.samples}</td>` +
      `<td>${x.laeq.toFixed(2)}</td><td>${x.lzeq.toFixed(2)}</td><td>${x.dom_hz}</td><td>${x.status}</td></tr>`
    ).join('');
  } catch(e) {}
}
async function syncFlashCloud(){
  const r = await apiFetch('/api/flash/sync_cloud',{method:'POST'});
  alert(await r.text());
  setTimeout(poll, 1200);
}
async function initLfs(){
  if (!confirm('Inisialisasi partisi Flash LittleFS? Lanjutkan hanya jika flash belum terformat.')) return;
  const r = await apiFetch('/api/lfs/format',{method:'POST'});
  alert(await r.text());
  poll();
}
async function saveWifi(){
  const s = document.getElementById('wifiSsid').value.trim();
  const p = document.getElementById('wifiPass').value;
  if (!s) { alert('Isi SSID Wi-Fi terlebih dahulu'); return; }
  const r = await apiFetch('/api/wifi', {
    method: 'POST',
    headers: {'Content-Type':'application/x-www-form-urlencoded'},
    body: `ssid=${encodeURIComponent(s)}&pass=${encodeURIComponent(p)}`
  });
  alert(await r.text());
  setTimeout(poll, 2500);
}
async function saveCfg(){
  const m = document.getElementById('micProf').value;
  const c = document.getElementById('calOff').value;
  const r = await apiFetch(`/api/config?mic=${encodeURIComponent(m)}&cal_offset=${encodeURIComponent(c)}`,{method:'POST'});
  alert(await r.text());
  cfgSynced = false;
  poll();
}
function applyMinus20(){
  document.getElementById('calOff').value = '-20.0';
  saveCfg();
}
function resetCalZero(){
  document.getElementById('calOff').value = '0.0';
  saveCfg();
}
async function resetBat(){
  const wh = document.getElementById('batWh').value;
  const r = await apiFetch(`/api/battery/reset?wh=${encodeURIComponent(wh)}`,{method:'POST'});
  alert(await r.text());
  poll();
}
</script>
</body>
</html>)HTML";

} // namespace sonometri_web
