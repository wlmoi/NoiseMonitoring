import { timingSafeEqual, createHash } from 'node:crypto';

const MAX_MEM_ROWS = 50000;

// In-memory ring fallback (used on Vercel only until POSTGRES_URL / DATABASE_URL is attached)
const memRows = [];
let pgPool = null;
let pgReady = false;
let sqliteDb = null;

function getDbUrl() {
  return process.env.DATABASE_URL || process.env.POSTGRES_URL || process.env.POSTGRES_PRISMA_URL || '';
}

function sha256(str) {
  return createHash('sha256').update(String(str || '')).digest();
}

export function verifyIngestToken(authHeader) {
  const expected = process.env.INGEST_API_KEY || '';
  if (!expected) return true; // Open in local dev when INGEST_API_KEY is unset
  const raw = String(authHeader || '');
  const token = raw.startsWith('Bearer ') ? raw.slice(7).trim() : raw.trim();
  if (!token) return false;
  return timingSafeEqual(sha256(token), sha256(expected));
}

function numOrNull(v) {
  const n = Number(v);
  return Number.isFinite(n) ? Number(n.toFixed(2)) : null;
}

export function normalizeReading(body) {
  if (!body || typeof body !== 'object') return null;
  const laeq = numOrNull(body.laeq_db ?? body.laeq);
  if (laeq === null || laeq < -125 || laeq > 150) return null;
  const nowMs = Date.now();
  let tsMs = nowMs;
  if (body.recorded_at) {
    const parsed = Date.parse(body.recorded_at);
    if (Number.isFinite(parsed)) tsMs = parsed;
  } else if (Number.isFinite(Number(body.ts_ms)) && Number(body.ts_ms) > 1700000000000) {
    tsMs = Number(body.ts_ms);
  }
  return {
    device_id: String(body.device_id || 'suara-esp32s3-01').slice(0, 48),
    seq: Number.isFinite(Number(body.seq)) ? Math.max(0, Math.floor(Number(body.seq))) : 0,
    ts_ms: tsMs,
    recorded_at: new Date(tsMs).toISOString(),
    laeq_db: laeq,
    lceq_db: numOrNull(body.lceq_db ?? body.lceq),
    lzeq_db: numOrNull(body.lzeq_db ?? body.lzeq),
    laf_max_db: numOrNull(body.laf_max_db ?? body.laf_max),
    lc_peak_db: numOrNull(body.lc_peak_db ?? body.lcpk),
    l10_db: numOrNull(body.l10_db ?? body.l10),
    l50_db: numOrNull(body.l50_db ?? body.l50),
    l90_db: numOrNull(body.l90_db ?? body.l90),
    dom_hz: numOrNull(body.dom_hz),
    oct31: Array.isArray(body.oct31 || body.oct) ? (body.oct31 || body.oct).slice(0, 31).map(v => numOrNull(v) ?? 0) : null,
    fft96: Array.isArray(body.fft96 || body.fft) ? (body.fft96 || body.fft).slice(0, 96).map(v => numOrNull(v) ?? 0) : null,
    wave64: Array.isArray(body.wave64 || body.wave) ? (body.wave64 || body.wave).slice(0, 64).map(v => Math.round(Number(v) || 0)) : null,
    sram_free: Number.isFinite(Number(body.sram_free)) ? Math.floor(Number(body.sram_free)) : null,
    psram_free: Number.isFinite(Number(body.psram_free)) ? Math.floor(Number(body.psram_free)) : null,
    rssi: Number.isFinite(Number(body.rssi)) ? Math.floor(Number(body.rssi)) : null,
    oled_ok: Boolean(body.oled_ok),
    source_mode: String(body.source_mode || 'cloud_push').slice(0, 24)
  };
}

async function getPg() {
  const dbUrl = getDbUrl();
  if (!dbUrl) return null;
  if (!pgPool) {
    const pgMod = await import('pg');
    const Pool = pgMod.default?.Pool || pgMod.Pool;
    pgPool = new Pool({
      connectionString: dbUrl,
      ssl: process.env.DATABASE_SSL === 'false' ? false : { rejectUnauthorized: false },
      max: 3
    });
  }
  if (!pgReady) {
    await pgPool.query(`
      CREATE TABLE IF NOT EXISTS suara_readings (
        id BIGSERIAL PRIMARY KEY,
        device_id TEXT NOT NULL DEFAULT 'suara-esp32s3-01',
        seq BIGINT NOT NULL DEFAULT 0,
        recorded_at TIMESTAMPTZ NOT NULL DEFAULT NOW(),
        laeq_db REAL NOT NULL,
        lceq_db REAL, lzeq_db REAL, laf_max_db REAL, lc_peak_db REAL,
        l10_db REAL, l50_db REAL, l90_db REAL, dom_hz REAL,
        oct31 JSONB, fft96 JSONB, wave64 JSONB,
        sram_free INTEGER, psram_free INTEGER, rssi INTEGER,
        oled_ok BOOLEAN DEFAULT FALSE, source_mode TEXT DEFAULT 'cloud_push'
      );
      ALTER TABLE suara_readings ADD COLUMN IF NOT EXISTS fft96 JSONB;
      CREATE INDEX IF NOT EXISTS idx_suara_device_time ON suara_readings (device_id, recorded_at DESC);
    `);
    pgReady = true;
  }
  return pgPool;
}

export async function initLocalSqlite(dbPath) {
  const { DatabaseSync } = await import('node:sqlite');
  sqliteDb = new DatabaseSync(dbPath);
  sqliteDb.exec(`
    PRAGMA journal_mode = WAL;
    CREATE TABLE IF NOT EXISTS suara_readings (
      id INTEGER PRIMARY KEY AUTOINCREMENT,
      device_id TEXT NOT NULL,
      seq INTEGER NOT NULL DEFAULT 0,
      ts_ms INTEGER NOT NULL,
      recorded_at TEXT NOT NULL,
      laeq_db REAL NOT NULL,
      lceq_db REAL, lzeq_db REAL, laf_max_db REAL, lc_peak_db REAL,
      l10_db REAL, l50_db REAL, l90_db REAL, dom_hz REAL,
      oct31 TEXT, fft96 TEXT, wave64 TEXT,
      sram_free INTEGER, psram_free INTEGER, rssi INTEGER,
      oled_ok INTEGER DEFAULT 0, source_mode TEXT DEFAULT 'lan_poll'
    );
    CREATE INDEX IF NOT EXISTS idx_local_ts ON suara_readings (device_id, ts_ms DESC);
  `);
  try { sqliteDb.exec('ALTER TABLE suara_readings ADD COLUMN fft96 TEXT;'); } catch {}
  // Backend retention is PERMANENT (local ESP32 discards >31d, backend keeps forever)
  return sqliteDb;
}

export function getStorageBackendName() {
  if (getDbUrl()) return 'Vercel Serverless PostgreSQL Permanen';
  if (sqliteDb) return 'Node.js SQLite Permanen Lokal';
  return 'Vercel Serverless Memori Sementara';
}

export async function insertReadings(items) {
  const list = (Array.isArray(items) ? items : [items]).map(normalizeReading).filter(Boolean);
  if (list.length === 0) return 0;

  const pg = await getPg();
  if (pg) {
    for (const r of list) {
      await pg.query(
        `INSERT INTO suara_readings
          (device_id, seq, recorded_at, laeq_db, lceq_db, lzeq_db, laf_max_db, lc_peak_db,
           l10_db, l50_db, l90_db, dom_hz, oct31, fft96, wave64, sram_free, psram_free, rssi, oled_ok, source_mode)
         VALUES ($1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12,$13,$14,$15,$16,$17,$18,$19,$20)`,
        [
          r.device_id, r.seq, r.recorded_at, r.laeq_db, r.lceq_db, r.lzeq_db, r.laf_max_db, r.lc_peak_db,
          r.l10_db, r.l50_db, r.l90_db, r.dom_hz,
          r.oct31 ? JSON.stringify(r.oct31) : null,
          r.fft96 ? JSON.stringify(r.fft96) : null,
          r.wave64 ? JSON.stringify(r.wave64) : null,
          r.sram_free, r.psram_free, r.rssi, r.oled_ok, r.source_mode
        ]
      );
    }
    // NO auto-delete: backend retains data permanently (local ESP32 drops >31d)
    return list.length;
  }

  if (sqliteDb) {
    const stmt = sqliteDb.prepare(
      `INSERT INTO suara_readings
        (device_id, seq, ts_ms, recorded_at, laeq_db, lceq_db, lzeq_db, laf_max_db, lc_peak_db,
         l10_db, l50_db, l90_db, dom_hz, oct31, fft96, wave64, sram_free, psram_free, rssi, oled_ok, source_mode)
       VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)`
    );
    for (const r of list) {
      stmt.run(
        r.device_id, r.seq, r.ts_ms, r.recorded_at, r.laeq_db, r.lceq_db, r.lzeq_db, r.laf_max_db, r.lc_peak_db,
        r.l10_db, r.l50_db, r.l90_db, r.dom_hz,
        r.oct31 ? JSON.stringify(r.oct31) : null,
        r.fft96 ? JSON.stringify(r.fft96) : null,
        r.wave64 ? JSON.stringify(r.wave64) : null,
        r.sram_free, r.psram_free, r.rssi, r.oled_ok ? 1 : 0, r.source_mode
      );
    }
    return list.length;
  }

  for (const r of list) {
    memRows.push(r);
  }
  while (memRows.length > MAX_MEM_ROWS) {
    memRows.shift();
  }
  return list.length;
}

export async function queryReadings(rangeKey = '24h', limit = 5000) {
  const ranges = {
    '1h': 3600e3,
    '6h': 6 * 3600e3,
    '24h': 24 * 3600e3,
    '7d': 7 * 24 * 3600e3,
    '31d': 31 * 24 * 3600e3,
    'all': null
  };
  const spanMs = (rangeKey in ranges) ? ranges[rangeKey] : ranges['24h'];
  const sinceMs = spanMs ? (Date.now() - spanMs) : 0;
  const maxRows = Math.min(Math.max(Number(limit) || 5000, 10), 250000);

  const pg = await getPg();
  if (pg) {
    const res = await pg.query(
      `SELECT device_id, seq, EXTRACT(EPOCH FROM recorded_at)*1000 AS ts_ms, recorded_at,
              laeq_db, lceq_db, lzeq_db, laf_max_db, lc_peak_db, l10_db, l50_db, l90_db, dom_hz,
              oct31, fft96, wave64, sram_free, psram_free, rssi, oled_ok, source_mode
         FROM suara_readings
        WHERE recorded_at >= TO_TIMESTAMP($1 / 1000.0)
        ORDER BY recorded_at DESC
        LIMIT $2`,
      [sinceMs, maxRows]
    );
    return res.rows.reverse().map(r => ({
      ...r,
      recorded_at: r.recorded_at instanceof Date ? r.recorded_at.toISOString() : r.recorded_at,
      ts_ms: Math.round(Number(r.ts_ms))
    }));
  }

  if (sqliteDb) {
    const rows = sqliteDb.prepare(
      `SELECT device_id, seq, ts_ms, recorded_at, laeq_db, lceq_db, lzeq_db, laf_max_db, lc_peak_db,
              l10_db, l50_db, l90_db, dom_hz, oct31, fft96, wave64, sram_free, psram_free, rssi, oled_ok, source_mode
         FROM suara_readings
        WHERE ts_ms >= ?
        ORDER BY ts_ms DESC
        LIMIT ?`
    ).all(sinceMs, maxRows);
    return rows.reverse().map(r => ({
      ...r,
      oct31: r.oct31 ? JSON.parse(r.oct31) : null,
      fft96: r.fft96 ? JSON.parse(r.fft96) : null,
      wave64: r.wave64 ? JSON.parse(r.wave64) : null,
      oled_ok: Boolean(r.oled_ok)
    }));
  }

  return memRows.filter(r => r.ts_ms >= sinceMs).slice(-maxRows);
}

export function computeSummary(rows) {
  if (!rows || rows.length === 0) {
    return { count: 0, laeq_avg: null, max_laeq: null, min_laeq: null, l10: null, l50: null, l90: null, pct_over_55: 0, pct_over_70: 0, hourly: Array(24).fill(null) };
  }
  const vals = rows.map(r => r.laeq_db).filter(v => Number.isFinite(v) && v > 0);
  if (vals.length === 0) {
    return { count: rows.length, laeq_avg: null, max_laeq: null, min_laeq: null, l10: null, l50: null, l90: null, pct_over_55: 0, pct_over_70: 0, hourly: Array(24).fill(null) };
  }
  let eSum = 0, over55 = 0, over70 = 0;
  for (const v of vals) {
    eSum += Math.pow(10, v / 10);
    if (v >= 55) over55++;
    if (v >= 70) over70++;
  }
  const laeq_avg = Number((10 * Math.log10(eSum / vals.length)).toFixed(2));
  const sorted = [...vals].sort((a, b) => a - b);
  const pct = p => Number(sorted[Math.min(sorted.length - 1, Math.max(0, Math.floor((1 - p / 100) * (sorted.length - 1))))].toFixed(1));

  // Diurnal 24-hour energy average
  const hSum = Array(24).fill(0);
  const hCnt = Array(24).fill(0);
  for (const r of rows) {
    if (!Number.isFinite(r.laeq_db) || r.laeq_db <= 0) continue;
    const hr = new Date(r.ts_ms).getHours();
    hSum[hr] += Math.pow(10, r.laeq_db / 10);
    hCnt[hr]++;
  }
  const hourly = hSum.map((s, h) => hCnt[h] > 0 ? Number((10 * Math.log10(s / hCnt[h])).toFixed(1)) : null);

  return {
    count: rows.length,
    laeq_avg,
    max_laeq: Number(sorted[sorted.length - 1].toFixed(1)),
    min_laeq: Number(sorted[0].toFixed(1)),
    l10: pct(10),
    l50: pct(50),
    l90: pct(90),
    pct_over_55: Number(((over55 / vals.length) * 100).toFixed(1)),
    pct_over_70: Number(((over70 / vals.length) * 100).toFixed(1)),
    hourly
  };
}

export function toCsv(rows) {
  const header = 'recorded_at,device_id,seq,laeq_db,lceq_db,lzeq_db,laf_max_db,lc_peak_db,l10_db,l50_db,l90_db,dom_hz,sram_free,psram_free,rssi,source_mode\n';
  const body = rows.map(r => [
    r.recorded_at instanceof Date ? r.recorded_at.toISOString() : (r.recorded_at ?? ''),
    r.device_id, r.seq,
    r.laeq_db ?? '', r.lceq_db ?? '', r.lzeq_db ?? '',
    r.laf_max_db ?? '', r.lc_peak_db ?? '',
    r.l10_db ?? '', r.l50_db ?? '', r.l90_db ?? '',
    r.dom_hz ?? '', r.sram_free ?? '', r.psram_free ?? '', r.rssi ?? '', r.source_mode ?? ''
  ].join(',')).join('\n');
  return header + body + (body ? '\n' : '');
}
