import { queryDevices, queryRecentScalar } from '../lib/store.js';

function renderInspectorHtml() {
  return String.raw`<!doctype html>
<html lang="id">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="theme-color" content="#0054a6">
<title>SONOMETRI Inspektor Paket dan Telemetri Live</title>
<style>
:root{
  --bg:#f3f6fb;--surf:#ffffff;--surf2:#f7faff;--surf3:#e8eff9;
  --ink:#0f172a;--ink2:#475569;--ink3:#64748b;--bdr:#d7e2f1;--bdr2:#bfd1ea;
  --navy:#1b2a6b;--blue:#0054a6;--blue-bg:#e6f1fc;--cyan:#169bd7;--cyan-bg:#e3f5fd;
  --amber:#d97706;--amber-bg:#fef3c7;--red:#dc2626;--red-bg:#fee2e2;
  --rad:14px;--rad-sm:10px;--sh:0 2px 14px rgba(0,84,166,.07);
  --mono:ui-monospace,SFMono-Regular,Menlo,Consolas,monospace;
  --sans:system-ui,-apple-system,"Segoe UI",Roboto,Helvetica,Arial,sans-serif;
}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--ink);font-family:var(--sans);-webkit-font-smoothing:antialiased}
a{color:inherit;text-decoration:none}
.hdr{position:sticky;top:0;z-index:30;background:rgba(255,255,255,.95);backdrop-filter:blur(12px);border-bottom:2px solid var(--blue-bg)}
.hdr-in{max-width:1180px;margin:0 auto;padding:10px 16px;display:flex;align-items:center;justify-content:space-between;gap:10px;flex-wrap:wrap}
.brand{display:flex;align-items:center;gap:10px}
.brand-ic{width:36px;height:36px;border-radius:10px;background:linear-gradient(135deg,var(--navy),var(--blue),var(--cyan));color:#fff;display:grid;place-items:center}
.brand-ic svg{width:19px;height:19px}
.brand-t{font-size:1rem;font-weight:900;letter-spacing:.06em;color:var(--navy)}
.brand-s{font-size:.7rem;color:var(--ink2)}
.hdr-r{display:flex;align-items:center;gap:8px;flex-wrap:wrap}
.btn{display:inline-flex;align-items:center;gap:6px;padding:7px 12px;border-radius:10px;font-size:.76rem;font-weight:700;border:1px solid var(--bdr2);background:#fff;color:var(--navy);transition:all .15s}
.btn:hover{border-color:var(--blue);background:var(--blue-bg);color:var(--blue)}
.btn.pri{background:linear-gradient(135deg,var(--navy),var(--blue));border-color:var(--blue);color:#fff}
.pill{display:inline-flex;align-items:center;gap:6px;font-size:.72rem;font-weight:800;padding:6px 11px;border-radius:999px;background:var(--blue-bg);color:var(--blue);border:1px solid #93c5fd}
.pill .dot{width:8px;height:8px;border-radius:50%;background:var(--cyan);box-shadow:0 0 0 3px rgba(22,155,215,.22)}
.pill.alert{background:var(--red-bg);color:var(--red);border-color:#fca5a5}
.pill.alert .dot{background:var(--red)}
.inst{display:inline-flex;align-items:center;gap:6px;padding:3px 7px;border-radius:10px;background:var(--surf2);border:1px solid var(--bdr)}
.inst img{height:26px;width:auto;display:block}
.wrap{max-width:1180px;margin:0 auto;padding:18px 16px 36px}
.flow{display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:10px;margin-bottom:14px}
.fstep{background:var(--surf);border:1px solid var(--bdr);border-left:4px solid var(--blue);border-radius:var(--rad-sm);padding:11px 13px;box-shadow:var(--sh)}
.fstep.c2{border-left-color:var(--cyan)}
.fstep.c3{border-left-color:var(--amber)}
.fstep.c4{border-left-color:var(--navy)}
.fstep-k{font-family:var(--mono);font-size:.66rem;font-weight:800;color:var(--ink3);text-transform:uppercase}
.fstep-v{font-size:.86rem;font-weight:800;color:var(--navy);margin-top:2px}
.fstep-s{font-size:.71rem;color:var(--ink2);margin-top:2px}
.g4{display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:10px;margin-bottom:14px}
.g2{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:14px;margin-bottom:14px}
.kpi{background:var(--surf);border:1px solid var(--bdr);border-radius:var(--rad-sm);padding:13px 14px;box-shadow:var(--sh)}
.kpi-k{font-size:.68rem;font-weight:800;letter-spacing:.05em;text-transform:uppercase;color:var(--ink3)}
.kpi-v{font-family:var(--mono);font-size:1.25rem;font-weight:900;color:var(--navy);margin:4px 0 2px}
.kpi-s{font-size:.72rem;color:var(--ink2)}
.card{background:var(--surf);border:1px solid var(--bdr);border-radius:var(--rad);padding:16px 18px;box-shadow:var(--sh);margin-bottom:14px}
.card-hdr{display:flex;align-items:center;justify-content:space-between;gap:10px;flex-wrap:wrap;margin-bottom:12px;padding-bottom:10px;border-bottom:1px solid var(--surf3)}
.card-t{display:inline-flex;align-items:center;gap:8px;font-size:.88rem;font-weight:800;color:var(--navy)}
.card-t svg{width:17px;height:17px;color:var(--blue)}
.lbl{font-family:var(--mono);font-size:.72rem;font-weight:700;color:var(--blue)}
pre.json-box{margin:0;padding:14px;border-radius:var(--rad-sm);background:#0f172a;color:#e2e8f0;font-family:var(--mono);font-size:.76rem;line-height:1.55;overflow-x:auto;max-height:390px}
.jk{color:#7dd3fc}.jn{color:#fde68a}.js{color:#86efac}.jb{color:#fca5a5}
.tbl-wrap{width:100%;overflow-x:auto;border:1px solid var(--bdr);border-radius:var(--rad-sm)}
table{width:100%;border-collapse:collapse;font-size:.79rem;background:#fff}
thead th{text-align:left;padding:9px 11px;background:var(--surf2);color:var(--navy);font-size:.68rem;font-weight:800;text-transform:uppercase;letter-spacing:.05em;border-bottom:1px solid var(--bdr);white-space:nowrap}
tbody td{padding:9px 11px;border-bottom:1px solid var(--surf3);vertical-align:middle}
tbody tr:last-child td{border-bottom:none}
tbody tr:hover td{background:var(--surf2)}
.mono{font-family:var(--mono);font-weight:700}
.badge{display:inline-block;padding:3px 8px;border-radius:7px;font-family:var(--mono);font-size:.72rem;font-weight:800}
.b-ok{background:var(--blue-bg);color:var(--blue)}
.b-warn{background:var(--amber-bg);color:var(--amber)}
.b-red{background:var(--red-bg);color:var(--red)}
@media(max-width:920px){.flow,.g4,.g2{grid-template-columns:1fr}}
</style>
</head>
<body>
<header class="hdr">
  <div class="hdr-in">
    <div class="brand">
      <div class="brand-ic"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2"><path d="M2 12h3l2.5-7 4 14 3.5-10 2.5 5H22"/></svg></div>
      <div>
        <div class="brand-t">SONOMETRI INSPEKTOR PAKET</div>
        <div class="brand-s">Pemantau Paket Dikirim ESP32 S3 dan Data Diterima Server Cloud (WIB)</div>
      </div>
    </div>
    <div class="hdr-r">
      <div class="pill" id="stPill"><span class="dot"></span><span id="stTxt">MEMUAT</span></div>
      <a class="btn pri" href="/">Kembali ke Dashboard</a>
      <a class="btn" href="/api/metrics?format=prometheus" target="_blank" rel="noopener">Format Mentah Grafana</a>
      <div class="inst">
        <a href="https://www.itb.ac.id/" target="_blank" rel="noopener"><img src="/assets/itb-logo.png" alt="ITB"></a>
        <a href="https://stei.itb.ac.id/" target="_blank" rel="noopener"><img src="/assets/stei-itb-logo.jpg" alt="STEI ITB"></a>
      </div>
    </div>
  </div>
</header>

<main class="wrap">
  <div class="flow">
    <div class="fstep">
      <div class="fstep-k">01 PENGIRIM</div>
      <div class="fstep-v" id="fDev">sonometri-esp32s3-01</div>
      <div class="fstep-s">Sumber 1_esp32s3 (48 kHz 24 Bit)</div>
    </div>
    <div class="fstep c2">
      <div class="fstep-k">02 PENGIRIMAN HTTPS</div>
      <div class="fstep-v" id="fRate">POST rekap tiap 60 detik</div>
      <div class="fstep-s">TLS Keep Alive ke API Ingest</div>
    </div>
    <div class="fstep c3">
      <div class="fstep-k">03 RESOLVER LOKASI</div>
      <div class="fstep-v" id="fLoc">Wi Fi WPS ITB Ganesha</div>
      <div class="fstep-s" id="fIp">Menunggu IP publik</div>
    </div>
    <div class="fstep c4">
      <div class="fstep-k">04 PENYIMPANAN CLOUD</div>
      <div class="fstep-v" id="fDb">Neon PostgreSQL Permanen</div>
      <div class="fstep-s" id="fCap">Memuat kapasitas DB</div>
    </div>
  </div>

  <div class="g4">
    <div class="kpi">
      <div class="kpi-k">Total Paket Diterima Cloud</div>
      <div class="kpi-v" id="kTotal">0</div>
      <div class="kpi-s" id="k24h">0 paket dalam 24 jam terakhir</div>
    </div>
    <div class="kpi">
      <div class="kpi-k">Jarak Paket Terbaru</div>
      <div class="kpi-v" id="kDelta">0.00 dtk</div>
      <div class="kpi-s" id="kLastTs">Menunggu paket baru</div>
    </div>
    <div class="kpi">
      <div class="kpi-k">Memori ESP32 S3 Bebas</div>
      <div class="kpi-v" id="kSram">0 KiB</div>
      <div class="kpi-s" id="kPsram">PSRAM 0.00 MiB</div>
    </div>
    <div class="kpi">
      <div class="kpi-k">Sinyal Wi Fi dan OLED</div>
      <div class="kpi-v" id="kRssi">0 dBm</div>
      <div class="kpi-s" id="kOled">OLED SH1106</div>
    </div>
  </div>

  <div class="g2">
    <div class="card" style="margin-bottom:0">
      <div class="card-hdr">
        <span class="card-t">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><polyline points="16 18 22 12 16 6"/><polyline points="8 6 2 12 8 18"/></svg>
          Paket JSON Terakhir yang Dikirim ESP32 S3
        </span>
        <span class="lbl" id="pktSizeLbl">HTTP POST 200 OK</span>
      </div>
      <pre class="json-box" id="jsonPre">Memuat paket terbaru...</pre>
    </div>

    <div class="card" style="margin-bottom:0">
      <div class="card-hdr">
        <span class="card-t">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><ellipse cx="12" cy="5" rx="9" ry="3"/><path d="M21 12c0 1.66-4 3-9 3s-9-1.34-9-3"/><path d="M3 5v14c0 1.66 4 3 9 3s9-1.34 9-3V5"/></svg>
          Data Terakhir yang Diterima dan Disimpan Cloud
        </span>
        <span class="lbl" id="rxModeLbl">1_esp32s3</span>
      </div>
      <div class="tbl-wrap">
        <table>
          <thead><tr><th>Parameter</th><th>Nilai Diterima</th><th>Arti Sederhana</th></tr></thead>
          <tbody id="decodedTbody"><tr><td colspan="3">Memuat...</td></tr></tbody>
        </table>
      </div>
    </div>
  </div>

  <div class="card">
    <div class="card-hdr">
      <span class="card-t">
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><polyline points="22 12 18 12 15 21 9 3 6 12 2 12"/></svg>
        Aliran 15 Paket Masuk Terakhir (Rekap 60 Detik)
      </span>
      <span class="lbl" id="streamCntLbl">Pembaruan otomatis setiap 15 detik (WIB)</span>
    </div>
    <div class="tbl-wrap">
      <table>
        <thead>
          <tr>
            <th>Waktu Masuk (WIB)</th><th>Jarak</th><th>LAeq</th><th>LCeq</th><th>LZeq</th><th>Dominan</th><th>Spektrum</th><th>RSSI</th><th>Sumber</th>
          </tr>
        </thead>
        <tbody id="streamTbody"><tr><td colspan="9">Memuat aliran paket...</td></tr></tbody>
      </table>
    </div>
  </div>

  <div class="card">
    <div class="card-hdr">
      <span class="card-t">
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M12 22s8-4 8-10V5l-8-3-8 3v7c0 6 8 10 8 10z"/></svg>
        Arsitektur Server Aktif dan Referensi Resmi Backend (Pilihan Terbaik)
      </span>
      <span class="lbl">Vercel Edge dan Neon PostgreSQL 16</span>
    </div>
    <div class="flow" style="margin-bottom:12px">
      <div class="fstep">
        <div class="fstep-k">SERVER API AKTIF</div>
        <div class="fstep-v">Vercel Serverless Node.js 22</div>
        <div class="fstep-s">Global Edge CDN s-maxage menyerap 99% trafik baca dashboard tanpa rawat VM manual</div>
      </div>
      <div class="fstep c2">
        <div class="fstep-k">DATABASE AKTIF</div>
        <div class="fstep-v">Neon Serverless PostgreSQL 16</div>
        <div class="fstep-s">SQL penuh (AT TIME ZONE WIB, JSONB spektrum), 512 MB gratis, bangun instan tanpa auto pause</div>
      </div>
      <div class="fstep c3">
        <div class="fstep-k">EFISIENSI EGRESS</div>
        <div class="fstep-v">Hemat 98.9% Transfer DB</div>
        <div class="fstep-s">Query skalar terpisah dari 1 baris spektrum terbaru, opsional Upstash Redis 200 GB per bulan</div>
      </div>
      <div class="fstep c4">
        <div class="fstep-k">JALUR SKALA BESAR</div>
        <div class="fstep-v">Oracle Always Free TimescaleDB</div>
        <div class="fstep-s">Drop in PostgreSQL 10 TB per bulan gratis (4 OCPU ARM, 24 GB RAM) siap pakai di repositori</div>
      </div>
    </div>
    <div class="tbl-wrap">
      <table>
        <thead>
          <tr><th>Komponen Backend</th><th>Peran di SONOMETRI</th><th>Alasan Pilihan Terbaik</th><th>Referensi Resmi</th></tr>
        </thead>
        <tbody>
          <tr>
            <td><b>Vercel Serverless dan Edge CDN</b></td>
            <td>Hosting Web dan 5 API Endpoint</td>
            <td>HTTPS TLS 1.3 otomatis, auto deploy GitHub, latensi rendah Singapore, cache CDN 99%</td>
            <td><a class="btn" href="https://vercel.com/docs/edge-network/caching" target="_blank" rel="noopener">Vercel Edge Docs</a></td>
          </tr>
          <tr>
            <td><b>Neon Serverless PostgreSQL 16</b></td>
            <td>Database Cloud Permanen Aktif</td>
            <td>PostgreSQL penuh untuk persentil L10 L50 L90, diurnal WIB, JSONB spektrum, tanpa pause 7 hari</td>
            <td><a class="btn" href="https://neon.tech/docs/introduction/plans" target="_blank" rel="noopener">Neon PostgreSQL Docs</a></td>
          </tr>
          <tr>
            <td><b>PostgreSQL 16 SQL Engine</b></td>
            <td>Agregasi Waktu dan Audit Query</td>
            <td>Fungsi native AT TIME ZONE Asia/Jakarta dan pg_stat_statements untuk audit transfer</td>
            <td><a class="btn" href="https://www.postgresql.org/docs/current/pgstatstatements.html" target="_blank" rel="noopener">PostgreSQL Docs</a></td>
          </tr>
          <tr>
            <td><b>Prometheus OpenMetrics</b></td>
            <td>Standar Endpoint /api/metrics</td>
            <td>Format eksposisi standar industri untuk integrasi Grafana dan pemantauan multi node</td>
            <td><a class="btn" href="https://prometheus.io/docs/instrumenting/exposition_formats/" target="_blank" rel="noopener">Prometheus Spec</a></td>
          </tr>
          <tr>
            <td><b>Oracle Cloud Always Free dan TimescaleDB</b></td>
            <td>Ekspansi High Egress 10 TB per Bulan</td>
            <td>2.000 kali kuota transfer Neon gratis, kompresi kolumnar 90%, 0 baris SQL diubah</td>
            <td><a class="btn" href="https://docs.oracle.com/en-us/iaas/Content/FreeTier/freetier_topic-Always_Free_Resources.htm" target="_blank" rel="noopener">Oracle Always Free</a></td>
          </tr>
          <tr>
            <td><b>Dokumentasi Riset william.md</b></td>
            <td>Blueprint Lengkap SONOMETRI</td>
            <td>Matriks perbandingan database 2026, audit egress, dan panduan cutover lengkap</td>
            <td><a class="btn pri" href="https://github.com/wlmoi/NoiseMonitoring/blob/main/william.md" target="_blank" rel="noopener">Baca william.md</a></td>
          </tr>
        </tbody>
      </table>
    </div>
  </div>
</main>

<script>
const TZ_IANA = 'Asia/Jakarta';
const TZ_LABEL = 'WIB';

function fmt(v, d = 1) {
  return (v !== null && v !== undefined && Number.isFinite(Number(v))) ? Number(v).toFixed(d) : '0.0';
}
function fmtT(ms) {
  if (!ms) return '';
  return new Date(ms).toLocaleTimeString('id-ID', {
    timeZone: TZ_IANA, hour: '2-digit', minute: '2-digit', second: '2-digit', hour12: false
  }) + ' ' + TZ_LABEL;
}
function fmtDateTime(ms) {
  if (!ms) return '';
  const dt = new Date(ms);
  const dStr = dt.toLocaleDateString('id-ID', { timeZone: TZ_IANA, day: '2-digit', month: 'short', year: 'numeric' });
  return dStr + ', ' + fmtT(ms);
}
function escHtml(s) {
  return String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
}
function colorJson(obj) {
  const s = escHtml(JSON.stringify(obj, null, 2));
  return s.replace(/(".*?")(\s*:)?|\b(true|false|null)\b|-?\d+(?:\.\d+)?/g, (m, str, col, bool) => {
    if (str) return col ? '<span class="jk">' + str + '</span>:' : '<span class="js">' + str + '</span>';
    if (bool) return '<span class="jb">' + m + '</span>';
    return '<span class="jn">' + m + '</span>';
  });
}

let busy = false;
async function poll() {
  if (busy || document.hidden) return;
  busy = true;
  try {
    const res = await fetch('/api/history?mode=metrics&limit=20&tz=WIB');
    if (!res.ok) {
      document.getElementById('decodedTbody').innerHTML = '<tr><td colspan="3">Gagal memuat HTTP ' + res.status + '</td></tr>';
      return;
    }
    const d = await res.json();
    const pts = Array.isArray(d.points) ? d.points : [];
    const r = d.latest || (pts.length > 0 ? pts[pts.length - 1] : null);
    const st = d.storage_stats;
    const loc = d.location;

    const pill = document.getElementById('stPill');
    const la = r ? Number(r.laeq_db) : 0;
    pill.className = d.online ? (la >= 70 ? 'pill alert' : 'pill') : 'pill alert';
    document.getElementById('stTxt').textContent = d.online ? 'ONLINE REKAP 60S' : 'STANDBY';

    if (st) {
      document.getElementById('kTotal').textContent = String(st.total_rows || 0);
      document.getElementById('k24h').textContent = String(st.rows_24h || 0) + ' paket dalam 24 jam terakhir';
      const mb = ((st.db_bytes || 0) / (1024 * 1024)).toFixed(2);
      document.getElementById('fCap').textContent = mb + ' MB terpakai dari 512 MB';
    }
    if (loc) {
      document.getElementById('fLoc').textContent = loc.city || 'ITB Ganesha';
      document.getElementById('fIp').textContent = 'IP ' + (loc.client_ip || 'ITB') + ' (' + (loc.source || 'WPS') + ')';
    }

    if (pts.length >= 2) {
      const dt = (pts[pts.length - 1].ts_ms - pts[pts.length - 2].ts_ms) / 1000;
      document.getElementById('kDelta').textContent = dt.toFixed(2) + ' dtk';
      document.getElementById('fRate').textContent = 'POST tiap ' + dt.toFixed(1) + ' detik';
    }

    if (r) {
      const devId = r.device_id || 'sonometri-esp32s3-01';
      const srcMode = r.source_mode || '1_esp32s3';
      document.getElementById('fDev').textContent = devId;
      document.getElementById('kLastTs').textContent = 'Terakhir ' + fmtDateTime(r.ts_ms);
      const sramK = r.sram_free ? (r.sram_free / 1024).toFixed(1) : '0.0';
      const psramM = r.psram_free ? (r.psram_free / (1024 * 1024)).toFixed(2) : '0.00';
      document.getElementById('kSram').textContent = sramK + ' KiB SRAM';
      document.getElementById('kPsram').textContent = 'PSRAM Bebas ' + psramM + ' MiB';
      document.getElementById('kRssi').textContent = (r.rssi ?? 0) + ' dBm';
      document.getElementById('kOled').textContent = 'Layar OLED 1.3 Inci ' + (r.oled_ok ? 'Aktif' : 'Standby');
      document.getElementById('rxModeLbl').textContent = srcMode;

      const previewPkt = {
        device_id: devId,
        recorded_at_wib: fmtDateTime(r.ts_ms),
        recorded_at_utc: r.recorded_at,
        source_mode: srcMode,
        laeq_db: r.laeq_db,
        lceq_db: r.lceq_db,
        lzeq_db: r.lzeq_db,
        lc_peak_db: r.lc_peak_db,
        l10_db: r.l10_db,
        l50_db: r.l50_db,
        l90_db: r.l90_db,
        dom_hz: r.dom_hz,
        sram_free_kib: Number(sramK),
        psram_free_mib: Number(psramM),
        rssi_dbm: r.rssi,
        oled_ok: r.oled_ok,
        oct31_bands: (r.has_spec || Array.isArray(r.oct31)) ? '31 pita 20 Hz hingga 20 kHz' : 'ringkas 1s',
        fft96_bins: (r.has_spec || Array.isArray(r.fft96)) ? '96 bin spektrum FFT' : 'ringkas 1s',
        wave64_points: (r.has_spec || Array.isArray(r.wave64)) ? '64 titik gelombang' : 'ringkas 1s',
        location: loc ? { ip: loc.client_ip, city: loc.city, lat: loc.lat, lon: loc.lon, source: loc.source } : null
      };
      document.getElementById('jsonPre').innerHTML = colorJson(previewPkt);

      const laCls = la >= 70 ? 'b-red' : (la >= 55 ? 'b-warn' : 'b-ok');
      const pctText = fmt(r.l10_db, 1) + ', ' + fmt(r.l50_db, 1) + ', ' + fmt(r.l90_db, 1) + ' dBA';
      document.getElementById('decodedTbody').innerHTML = [
        ['Waktu Lokal (WIB)', '<span class="mono">' + fmtDateTime(r.ts_ms) + '</span>', 'Waktu Indonesia Barat saat paket diterima dan disimpan'],
        ['Perangkat dan Sumber', '<span class="mono">' + escHtml(devId) + ' (' + escHtml(srcMode) + ')</span>', 'Identitas node SONOMETRI ESP32 S3 pengirim data'],
        ['LAeq (Bobot A)', '<span class="badge ' + laCls + '">' + fmt(r.laeq_db, 2) + ' dBA</span>', 'Tingkat kebisingan sesuai kepekaan telinga manusia (acuan Kepmen LH 55 dan 70 dBA)'],
        ['LCeq (Bobot C)', '<span class="mono">' + fmt(r.lceq_db, 2) + ' dBC</span>', 'Menangkap energi frekuensi rendah seperti mesin kendaraan berat dan bass'],
        ['LZeq (Datar Z)', '<span class="mono">' + fmt(r.lzeq_db, 2) + ' dBZ</span>', 'Tekanan suara murni tanpa pembobotan frekuensi (20 Hz hingga 20 kHz)'],
        ['Frekuensi Dominan', '<span class="mono">' + fmt(r.dom_hz, 1) + ' Hz</span>', 'Frekuensi dengan energi tertinggi hasil interpolasi parabolik FFT 4096 titik'],
        ['Persentil L10 L50 L90', '<span class="mono">' + pctText + '</span>', 'Puncak 10%, median 50%, dan latar belakang 90%'],
        ['Memori ESP32 S3', '<span class="mono">' + sramK + ' KiB SRAM, ' + psramM + ' MiB PSRAM</span>', 'Sisa memori kerja bebas saat koneksi HTTPS TLS sedang aktif'],
        ['Lokasi Terdeteksi', '<span class="mono">' + escHtml(loc ? (loc.city || 'Bandung') : 'Menunggu') + '</span>', loc ? ('Koordinat ' + Number(loc.lat).toFixed(5) + ', ' + Number(loc.lon).toFixed(5)) : 'Menunggu paket']
      ].map(row => '<tr><td><b>' + row[0] + '</b></td><td>' + row[1] + '</td><td>' + row[2] + '</td></tr>').join('');
    } else {
      document.getElementById('decodedTbody').innerHTML = '<tr><td colspan="3">Belum ada paket masuk pada rentang 1 jam terakhir.</td></tr>';
    }

    const recent = pts.slice(-15).reverse();
    if (recent.length === 0) {
      document.getElementById('streamTbody').innerHTML = '<tr><td colspan="9">Belum ada aliran paket terbaru.</td></tr>';
    } else {
      document.getElementById('streamTbody').innerHTML = recent.map((p, idx) => {
        const prev = recent[idx + 1];
        const dt = prev ? ((p.ts_ms - prev.ts_ms) / 1000).toFixed(2) + ' dtk' : 'awal';
        const cls = Number(p.laeq_db) >= 70 ? 'b-red' : (Number(p.laeq_db) >= 55 ? 'b-warn' : 'b-ok');
        const hasSpec = Boolean(p.has_spec || (Array.isArray(p.fft96) && p.fft96.length > 0));
        return '<tr>' +
          '<td class="mono">' + fmtT(p.ts_ms) + '</td>' +
          '<td class="mono">' + dt + '</td>' +
          '<td><span class="badge ' + cls + '">' + fmt(p.laeq_db, 1) + ' dBA</span></td>' +
          '<td class="mono">' + fmt(p.lceq_db, 1) + '</td>' +
          '<td class="mono">' + fmt(p.lzeq_db, 1) + '</td>' +
          '<td class="mono">' + Math.round(Number(p.dom_hz) || 0) + ' Hz</td>' +
          '<td>' + (hasSpec ? '<span class="badge b-ok">Full FFT 96</span>' : 'Skalar 1s') + '</td>' +
          '<td class="mono">' + (p.rssi ?? 0) + ' dBm</td>' +
          '<td class="mono">' + escHtml(p.source_mode || '1_esp32s3') + '</td>' +
          '</tr>';
      }).join('');
    }
  } catch (e) {
    document.getElementById('decodedTbody').innerHTML = '<tr><td colspan="3">Kesalahan pemuatan: ' + escHtml(e && e.message ? e.message : e) + '</td></tr>';
  } finally {
    busy = false;
  }
}
document.addEventListener('visibilitychange', () => { if (!document.hidden) poll(); });
poll();
setInterval(poll, 15000);
</script>
</body>
</html>`;
}

// Dual-mode /api/metrics endpoint:
// - Browser (Accept: text/html) -> Live Packet & Telemetry Inspector UI
// - Grafana / Prometheus (?format=prometheus or Accept: text/plain) -> Prometheus exposition format
export default async function handler(req, res) {
  if (req.method !== 'GET') return res.status(405).end();
  try {
    const url = new URL(req.url, 'http://localhost');
    const forceProm = url.searchParams.get('format') === 'prometheus' || url.searchParams.get('format') === 'raw';
    const accept = String(req.headers.accept || '');
    if (!forceProm && accept.includes('text/html')) {
      res.setHeader('Content-Type', 'text/html; charset=utf-8');
      res.setHeader('Cache-Control', 'public, s-maxage=60, stale-while-revalidate=300');
      return res.status(200).send(renderInspectorHtml());
    }

    const devs = await queryDevices().catch(() => []);
    const activeDevs = devs.filter(d => d && d.laeq_db != null);
    const fallbackRows = activeDevs.length === 0 ? await queryRecentScalar(1) : [];
    const targets = activeDevs.length > 0 ? activeDevs : fallbackRows;
    res.setHeader('Cache-Control', 'public, max-age=0, s-maxage=15, stale-while-revalidate=30');
    const lines = [
      '# HELP sonometri_laeq_db Equivalent continuous A-weighted sound level (dBA)',
      '# TYPE sonometri_laeq_db gauge',
      '# HELP sonometri_lceq_db Equivalent continuous C-weighted sound level (dBC)',
      '# TYPE sonometri_lceq_db gauge',
      '# HELP sonometri_lzeq_db Equivalent continuous Z-weighted sound level (dBZ)',
      '# TYPE sonometri_lzeq_db gauge',
      '# HELP sonometri_dom_hz Dominant spectral frequency (Hz)',
      '# TYPE sonometri_dom_hz gauge',
      '# HELP sonometri_sram_free_bytes Free node RAM / SRAM (bytes)',
      '# TYPE sonometri_sram_free_bytes gauge',
      '# HELP sonometri_psram_free_bytes Free node PSRAM / total RAM (bytes)',
      '# TYPE sonometri_psram_free_bytes gauge'
    ];
    for (const r of targets) {
      const dev = String(r.device_id || 'sonometri-esp32s3-01').replace(/"/g, '');
      const src = String(r.source_mode || '1_esp32s3').replace(/"/g, '');
      const lbl = `{device="${dev}",source="${src}"}`;
      if (r.laeq_db != null) lines.push(`sonometri_laeq_db${lbl} ${r.laeq_db}`);
      if (r.lceq_db != null) lines.push(`sonometri_lceq_db${lbl} ${r.lceq_db}`);
      if (r.lzeq_db != null) lines.push(`sonometri_lzeq_db${lbl} ${r.lzeq_db}`);
      if (r.dom_hz != null)  lines.push(`sonometri_dom_hz${lbl} ${r.dom_hz}`);
      if (r.sram_free != null) lines.push(`sonometri_sram_free_bytes${lbl} ${r.sram_free}`);
      if (r.psram_free != null) lines.push(`sonometri_psram_free_bytes${lbl} ${r.psram_free}`);
    }
    res.setHeader('Content-Type', 'text/plain; version=0.0.4; charset=utf-8');
    return res.status(200).send(lines.join('\n') + '\n');
  } catch (err) {
    return res.status(500).end(String(err?.message || err));
  }
}
