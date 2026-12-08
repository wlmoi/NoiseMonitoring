import { createServer } from 'node:http';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join, resolve } from 'node:path';
import { initLocalSqlite, insertReadings, queryReadings, computeSummary, toCsv, verifyIngestToken, getStorageBackendName, getStorageStats, extractLatestEnriched, extractGeoFromHeaders } from './lib/store.js';

const __dir = dirname(fileURLToPath(import.meta.url));
const PORT = Number(process.env.PORT || 3000);
const ESP32_URL = (process.env.ESP32_URL ?? 'http://192.168.137.17').trim().replace(/\/$/, '');
const ESP32_LAN_API = process.env.ESP32_LAN_API || 'live';
if (!['live', 'metrics'].includes(ESP32_LAN_API)) throw new Error('ESP32_LAN_API must be live or metrics');
const VERCEL_PUSH_URL = (process.env.VERCEL_PUSH_URL ?? 'https://sonometri.vercel.app/api/ingest').trim();
const VERCEL_API_KEY = (process.env.INGEST_API_KEY || '').trim();
const DB_PATH = process.env.SUARA_DB ? resolve(process.env.SUARA_DB) : join(__dir, 'suara_7d.sqlite');

await initLocalSqlite(DB_PATH);

// Poll Arduino V7 /api/live or ESP-IDF /api/metrics, with optional Vercel forwarding.
let espSeq = 0;
let lastSampleKey = null;
let lastLanOkMs = 0;
let lastVercelPushMs = 0;
let latestEspStatus = null;
async function pollEsp32Once() {
  try {
    const [liveRes, stRes] = await Promise.all([
      fetch(`${ESP32_URL}/api/${ESP32_LAN_API}`, { signal: AbortSignal.timeout(1800) }),
      fetch(`${ESP32_URL}/api/status`, { signal: AbortSignal.timeout(1800) }).catch(() => null)
    ]);
    if (!liveRes.ok) return;
    const live = await liveRes.json();
    const st = (stRes && stRes.ok) ? await stRes.json().catch(() => null) : null;
    if (st) latestEspStatus = st;
    let sampleKey = null;
    if (ESP32_LAN_API === 'metrics') {
      if (live.measurement_valid !== true || live.partial !== false ||
          !Number.isSafeInteger(live.seq) || !Number.isSafeInteger(live.timestamp_us)) return;
      sampleKey = `${live.seq}:${live.timestamp_us}`;
      if (sampleKey === lastSampleKey) return;
    }
    if (Number.isFinite(live.laeq) && live.laeq > -100) {
      espSeq++;
      lastLanOkMs = Date.now();
      const reading = {
        device_id: 'sonometri-esp32s3-01',
        seq: espSeq,
        laeq_db: live.laeq,
        lceq_db: live.lceq,
        lzeq_db: live.lzeq,
        laf_max_db: live.laf_max ?? live.lafmax ?? st?.acoustics?.laf_max_db,
        lc_peak_db: live.lcpk ?? live.lcpeak ?? st?.acoustics?.lc_peak_db,
        l10_db: live.l10,
        l50_db: live.l50,
        l90_db: live.l90,
        dom_hz: live.dom_hz,
        oct31: live.oct ?? live.octave_31?.z,
        fft96: live.fft,
        wave64: live.wave,
        sram_free: st?.memory?.sram_free ?? null,
        psram_free: st?.memory?.psram_free ?? null,
        oled_ok: Boolean(st?.hardware?.oled_ok),
        source_mode: '1_esp32s3'
      };
      await insertReadings(reading);
      lastSampleKey = sampleKey;
      if (VERCEL_PUSH_URL && (Date.now() - lastVercelPushMs >= 15000)) {
        lastVercelPushMs = Date.now();
        const hdrs = { 'Content-Type': 'application/json' };
        if (VERCEL_API_KEY) hdrs['Authorization'] = `Bearer ${VERCEL_API_KEY}`;
        fetch(VERCEL_PUSH_URL, {
          method: 'POST',
          headers: hdrs,
          body: JSON.stringify({ ...reading, source_mode: '1_esp32s3' }),
          signal: AbortSignal.timeout(5000)
        }).catch(() => {});
      }
    }
  } catch {
    // ESP32 offline or on different network (e.g. Eduroam cloud push mode)
  }
}

if (ESP32_URL) {
  setInterval(() => { void pollEsp32Once(); }, 3000).unref();
  void pollEsp32Once();
}

function readBody(req) {
  return new Promise((resolve, reject) => {
    let data = '';
    req.on('data', chunk => {
      data += chunk;
      if (data.length > 512000) { req.destroy(); reject(new Error('Body too large')); }
    });
    req.on('end', () => resolve(data));
    req.on('error', reject);
  });
}

const server = createServer(async (req, res) => {
  res.setHeader('Access-Control-Allow-Origin', '*');
  res.setHeader('Access-Control-Allow-Methods', 'GET, POST, OPTIONS');
  res.setHeader('Access-Control-Allow-Headers', 'Content-Type, Authorization');
  res.setHeader('Cache-Control', 'no-store');

  if (req.method === 'OPTIONS') { res.writeHead(204).end(); return; }

  const url = new URL(req.url || '/', `http://localhost:${PORT}`);
  const path = url.pathname;

  try {
    if (path === '/api/ingest' && req.method === 'POST') {
      if (!verifyIngestToken(req.headers.authorization)) {
        res.writeHead(401, { 'Content-Type': 'application/json' }).end(JSON.stringify({ ok: false, error: 'Unauthorized' }));
        return;
      }
      const raw = await readBody(req);
      const body = JSON.parse(raw || '{}');
      const items = Array.isArray(body?.records) ? body.records : body;
      const inserted = await insertReadings(items);
      res.writeHead(200, { 'Content-Type': 'application/json' }).end(JSON.stringify({ ok: true, inserted }));
      return;
    }

    if (path === '/api/history' && req.method === 'GET') {
      const range = url.searchParams.get('range') || '24h';
      const limit = Number(url.searchParams.get('limit') || '1200');
      const [rows, storage_stats] = await Promise.all([
        queryReadings(range, limit),
        getStorageStats().catch(() => null)
      ]);
      const { latest, location } = extractLatestEnriched(rows);
      const online = latest ? (Date.now() - latest.ts_ms) < 180000 : false;
      res.writeHead(200, { 'Content-Type': 'application/json; charset=utf-8' }).end(JSON.stringify({
        ok: true,
        range,
        backend: getStorageBackendName(),
        esp32_poll_url: ESP32_URL,
        lan_bridge_active: (Date.now() - lastLanOkMs) < 15000,
        online,
        latest,
        location,
        storage_stats,
        esp_status: latestEspStatus,
        summary: computeSummary(rows),
        points: rows
      }));
      return;
    }

    if ((path === '/api/export.csv' || path === '/api/export') && req.method === 'GET') {
      const range = url.searchParams.get('range') || 'all';
      const rows = await queryReadings(range, 250000);
      const headers = { 'Content-Type': 'text/csv; charset=utf-8' };
      if (!url.searchParams.has('inline')) {
        headers['Content-Disposition'] = `attachment; filename="sonometri_${range}.csv"`;
      }
      res.writeHead(200, headers).end(toCsv(rows));
      return;
    }

    if (path === '/api/metrics' && req.method === 'GET') {
      const rows = await queryReadings('1h', 10);
      const r = rows.length > 0 ? rows[rows.length - 1] : null;
      const lines = [
        '# HELP suara_laeq_db Equivalent continuous A-weighted sound level (dBA)',
        '# TYPE suara_laeq_db gauge',
        '# HELP suara_lceq_db Equivalent continuous C-weighted sound level (dBC)',
        '# TYPE suara_lceq_db gauge',
        '# HELP suara_lzeq_db Equivalent continuous Z-weighted sound level (dBZ)',
        '# TYPE suara_lzeq_db gauge',
        '# HELP suara_dom_hz Dominant spectral frequency (Hz)',
        '# TYPE suara_dom_hz gauge'
      ];
      if (r) {
        const lbl = `{device="${r.device_id}"}`;
        if (r.laeq_db != null) lines.push(`suara_laeq_db${lbl} ${r.laeq_db}`);
        if (r.lceq_db != null) lines.push(`suara_lceq_db${lbl} ${r.lceq_db}`);
        if (r.lzeq_db != null) lines.push(`suara_lzeq_db${lbl} ${r.lzeq_db}`);
        if (r.dom_hz != null)  lines.push(`suara_dom_hz${lbl} ${r.dom_hz}`);
      }
      res.writeHead(200, { 'Content-Type': 'text/plain; version=0.0.4; charset=utf-8' }).end(lines.join('\n') + '\n');
      return;
    }

    if (path === '/' || path === '/index.html') {
      const html = readFileSync(join(__dir, 'public', 'index.html'));
      res.writeHead(200, { 'Content-Type': 'text/html; charset=utf-8' }).end(html);
      return;
    }

    if (path.startsWith('/assets/')) {
      const fname = path.slice('/assets/'.length).replace(/[^a-zA-Z0-9._-]/g, '');
      const fpath = join(__dir, 'public', 'assets', fname);
      const mime = fname.endsWith('.png') ? 'image/png' : (fname.endsWith('.jpg') ? 'image/jpeg' : 'application/octet-stream');
      const buf = readFileSync(fpath);
      res.writeHead(200, { 'Content-Type': mime, 'Cache-Control': 'public, max-age=86400' }).end(buf);
      return;
    }

    res.writeHead(404, { 'Content-Type': 'text/plain' }).end('Not Found');
  } catch (err) {
    res.writeHead(500, { 'Content-Type': 'application/json' }).end(JSON.stringify({ ok: false, error: String(err?.message || err) }));
  }
});

server.listen(PORT, '0.0.0.0', () => {
  const port = server.address().port;
  console.log(`[SUARA CLOUD] Live Web Dashboard -> http://localhost:${port}/`);
  console.log(`[SUARA CLOUD] Storage            -> ${getStorageBackendName()} (${DB_PATH})`);
  console.log(`[SUARA CLOUD] Grafana Metrics    -> http://localhost:${port}/api/metrics`);
  console.log(`[SUARA CLOUD] ESP32 Ingest API   -> POST http://localhost:${port}/api/ingest`);
});
