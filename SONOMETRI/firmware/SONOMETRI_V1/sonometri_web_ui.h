#pragma once

#include <Arduino.h>

// ============================================================================
// SONOMETRI V1 — Standalone Offline-First Local Web Dashboard (ZERO CDN)
// ============================================================================
// Served directly from ESP32-S3 SoftAP/STA to phone or laptop without internet.
// Displays 10 s regular measurements, 125 ms live status, storage health
// (SEHAT/TERTUNDA/GAGAL/OVERFLOW), CSV export links, mic/cal profile controls,
// and optional OV5640 camera snapshot.
// ============================================================================

namespace sonometri_web {

static const char kDashboardHtml[] PROGMEM = R"HTML(<!doctype html>
<html lang="id">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>SONOMETRI — Node Monitoring Kebisingan Lokal</title>
<style>
  :root{--bg:#0f172a;--card:#1e293b;--fg:#f8fafc;--mut:#94a3b8;--ok:#22c55e;--warn:#f59e0b;--err:#ef4444;--acc:#38bdf8}
  *{box-sizing:border-box;font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif}
  body{margin:0;padding:14px;background:var(--bg);color:var(--fg)}
  h1{margin:0 0 6px;font-size:20px} .sub{color:var(--mut);font-size:12px;margin-bottom:14px}
  .grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(160px,1fr));gap:10px;margin-bottom:12px}
  .card{background:var(--card);border-radius:10px;padding:12px;border:1px solid #334155}
  .lbl{font-size:11px;color:var(--mut);text-transform:uppercase;letter-spacing:.04em}
  .val{font-size:28px;font-weight:700;margin-top:4px}
  .unit{font-size:13px;color:var(--mut);font-weight:500}
  .badge{display:inline-block;padding:3px 9px;border-radius:999px;font-size:12px;font-weight:700}
  .b-SEHAT{background:#14532d;color:#86efac} .b-TERTUNDA{background:#78350f;color:#fde68a}
  .b-GAGAL,.b-OVERFLOW{background:#7f1d1d;color:#fecaca}
  .row{display:flex;flex-wrap:wrap;gap:8px;align-items:center;margin-top:8px}
  button,a.btn,select,input{background:#0f172a;color:var(--fg);border:1px solid #475569;border-radius:8px;padding:8px 11px;font-size:13px;text-decoration:none}
  button,a.btn{cursor:pointer;background:#0284c7;border-color:#0369a1;font-weight:600}
  button.sec,a.btn.sec{background:#334155;border-color:#475569}
  pre{background:#020617;padding:10px;border-radius:8px;overflow:auto;font-size:11px;color:#cbd5e1;margin:8px 0 0}
  img{max-width:100%;border-radius:8px;margin-top:8px;border:1px solid #334155}
</style>
</head>
<body>
<h1>SONOMETRI V1 — Lokal Mandiri</h1>
<div class="sub">10 s regular (80 x 125 ms @ 48 kHz) | Tanpa server wajib | Format biner SNM1 v1 (62 hari)</div>

<div class="grid">
  <div class="card"><div class="lbl">LAeq,10s</div><div class="val"><span id="la10">--</span> <span class="unit">dBA</span></div></div>
  <div class="card"><div class="lbl">LZeq,10s</div><div class="val"><span id="lz10">--</span> <span class="unit">dBZ</span></div></div>
  <div class="card"><div class="lbl">Dominan 10s</div><div class="val"><span id="dom">--</span> <span class="unit" id="domu">Hz</span></div></div>
  <div class="card"><div class="lbl">LAeq,125ms (Live)</div><div class="val"><span id="la125">--</span> <span class="unit">dBA</span></div></div>
  <div class="card"><div class="lbl">Baterai (Estimasi 0mW)</div><div class="val"><span id="batPct">--</span> <span class="unit" id="batHr">%</span></div></div>
</div>

<div class="card" style="margin-bottom:12px">
  <div class="lbl">Estimasi Daya Powerbank (Mode-Aware Software, 0 mW Tambahan)</div>
  <div class="row">
    <span id="batInfo" style="font-size:13px;color:var(--mut)">Memuat...</span>
    <input id="batWh" type="number" step="0.5" value="29.0" style="width:90px" title="Kapasitas Wh berguna">
    <button class="sec" onclick="resetBat()">Reset Baterai 100%</button>
  </div>
</div>

<div class="card" style="margin-bottom:12px">
  <div class="lbl">Kesehatan Storage &amp; Sinkronisasi</div>
  <div class="row">
    <span id="hbadge" class="badge b-SEHAT">SEHAT</span>
    <span id="stoSummary" style="font-size:13px;color:var(--mut)">Memuat...</span>
  </div>
  <div class="row">
    <a class="btn" href="/api/export/10s.csv" download="sonometri_10s.csv">Unduh CSV 10s (62d Ring)</a>
    <a class="btn sec" href="/api/trace/125ms.csv" download="sonometri_trace_125ms.csv">Unduh Trace 125ms (RAM)</a>
    <button class="sec" onclick="doFlush()">Flush Aman Buffer Parsial</button>
  </div>
</div>

<div class="card" style="margin-bottom:12px">
  <div class="lbl">Profil Mikrofon &amp; Kalibrasi (Disimpan di NVS)</div>
  <div class="row">
    <select id="micProf">
      <option value="0">MIC-0M (Internal INMP441)</option>
      <option value="1">MIC-1M (Head Eksternal 1 m)</option>
      <option value="2">MIC-10M (Head Eksternal 10 m - BELUM DIUJI)</option>
    </select>
    <input id="calOff" type="number" step="0.1" value="0.0" style="width:95px" title="Offset dB">
    <button onclick="saveCfg()">Simpan Profil</button>
  </div>
</div>

<div class="card">
  <div class="lbl">Kamera OV5640 &amp; Diagnostik Node</div>
  <div class="row">
    <button class="sec" onclick="snapCam()">Ambil Snapshot OV5640</button>
  </div>
  <img id="camImg" style="display:none" alt="OV5640 snapshot">
  <pre id="rawJson">Menghubungkan ke /api/status...</pre>
</div>

<script>
async function poll(){
  try{
    const r = await fetch('/api/status');
    const d = await r.json();
    document.getElementById('la10').textContent  = d.last_laeq_10s_dba.toFixed(2);
    document.getElementById('lz10').textContent  = d.last_lzeq_10s_dbz.toFixed(2);
    document.getElementById('la125').textContent = d.laeq_125ms_dba.toFixed(1);
    if (typeof d.battery_pct_est === 'number') {
      document.getElementById('batPct').textContent = d.battery_pct_est.toFixed(1);
      document.getElementById('batHr').textContent = `% (~${d.battery_hours_left.toFixed(1)} j)`;
      document.getElementById('batInfo').textContent =
        `Sumber: ${d.battery_source} | Daya: ${d.battery_power_w.toFixed(2)} W | Terpakai: ${d.battery_used_wh.toFixed(2)} / ${d.battery_usable_wh.toFixed(1)} Wh`;
    }
    const domUnknown = (d.last_dom_hz_10s === null || d.last_dom_hz_10s === 'UNKNOWN');
    document.getElementById('dom').textContent  = domUnknown ? 'UNKNOWN' : d.last_dom_hz_10s;
    document.getElementById('domu').textContent = domUnknown ? '' : 'Hz';
    const b = document.getElementById('hbadge');
    b.textContent = d.storage_health;
    b.className = 'badge b-' + d.storage_health;
    document.getElementById('stoSummary').textContent =
      `LFS: ${d.lfs_mounted?'OK':'FAIL'} (${d.total_chunks_saved} chunk, ${d.buffered_in_ram}/60 RAM) | ` +
      `SD: ${d.sd_enabled_build?(d.sd_mounted?'OK':'TIDAK SIAP'):'OFF'} (pending ${d.sd_pending_chunks}) | ` +
      `RecID: ${d.next_record_id - 1}`;
    document.getElementById('rawJson').textContent = JSON.stringify(d, null, 2);
  }catch(e){
    document.getElementById('rawJson').textContent = 'Error polling /api/status: ' + e;
  }
}
async function doFlush(){
  const r = await fetch('/api/flush',{method:'POST'});
  alert(await r.text());
  poll();
}
async function saveCfg(){
  const m = document.getElementById('micProf').value;
  const c = document.getElementById('calOff').value;
  const r = await fetch(`/api/config?mic=${encodeURIComponent(m)}&cal_offset=${encodeURIComponent(c)}`,{method:'POST'});
  alert(await r.text());
  poll();
}
function snapCam(){
  const img = document.getElementById('camImg');
  img.style.display = 'block';
  img.src = '/api/camera.jpg?t=' + Date.now();
}
async function resetBat(){
  const wh = document.getElementById('batWh').value;
  const r = await fetch(`/api/battery/reset?wh=${encodeURIComponent(wh)}`,{method:'POST'});
  alert(await r.text());
  poll();
}
setInterval(poll, 1500);
poll();
</script>
</body>
</html>)HTML";

} // namespace sonometri_web
