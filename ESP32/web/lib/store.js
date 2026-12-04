import { timingSafeEqual, createHash } from 'node:crypto';
import { statSync } from 'node:fs';

const MAX_MEM_ROWS = 50000;
const NEON_FREE_LIMIT_BYTES = 512 * 1024 * 1024; // 512 MiB Neon Free Tier
const wpsCache = new Map(); // key -> { ts, loc }

// Campus Wi-Fi Fingerprint Anchors (RSSI-weighted indoor/campus fallback when global crowdsourced DB lacks Wi-Fi 6 APs)
const CAMPUS_WIFI_ANCHORS = [
  { match: /lskk|labtek\s*8|labtek\s*viii|stei/i, lat: -6.89056, lon: 107.61083, acc: 35,  city: 'Labtek VIII STEI ITB Ganesha, Bandung', source: 'Wi-Fi WPS Fingerprint STEI ITB' },
  { match: /^itb\s*(hotspot|guest|iot)$/i,        lat: -6.89148, lon: 107.61066, acc: 120, city: 'Kampus ITB Ganesha, Bandung',            source: 'Wi-Fi WPS Fingerprint ITB Ganesha' }
];

export async function resolveDeviceLocation(wifiAps, headerGeo = {}) {
  const aps = Array.isArray(wifiAps)
    ? wifiAps.filter(a => a && typeof a.mac === 'string' && a.mac.length >= 11).slice(0, 10)
    : [];

  if (aps.length > 0) {
    const cacheKey = aps.map(a => `${a.mac}:${a.ssid || ''}`).sort().join('|');
    const cached = wpsCache.get(cacheKey);
    if (cached && (Date.now() - cached.ts) < 300000) {
      return { ...headerGeo, ...cached.loc };
    }

    const wifiAccessPoints = aps.map(a => ({
      macAddress: String(a.mac).toUpperCase(),
      signalStrength: Number.isFinite(Number(a.rssi)) ? Number(a.rssi) : -70,
      ...(Number.isFinite(Number(a.ch)) ? { channel: Number(a.ch) } : {})
    }));

    // Tier 1: Optional Google Geolocation API (if user sets GOOGLE_GEOLOCATION_API_KEY)
    const gKey = process.env.GOOGLE_GEOLOCATION_API_KEY || '';
    if (gKey && wifiAccessPoints.length >= 2) {
      try {
        const res = await fetch(`https://www.googleapis.com/geolocation/v1/geolocate?key=${encodeURIComponent(gKey)}`, {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ considerIp: false, wifiAccessPoints }),
          signal: AbortSignal.timeout(2500)
        });
        if (res.ok) {
          const j = await res.json();
          if (j?.location && Number.isFinite(j.location.lat) && Number.isFinite(j.location.lng)) {
            const loc = {
              geo_lat: Number(j.location.lat.toFixed(5)),
              geo_lon: Number(j.location.lng.toFixed(5)),
              geo_accuracy_m: Number((j.accuracy || 30).toFixed(0)),
              geo_source: 'Wi-Fi WPS Google Geolocation'
            };
            wpsCache.set(cacheKey, { ts: Date.now(), loc });
            return { ...headerGeo, ...loc };
          }
        }
      } catch {}
    }

    // Tier 2: Free Open-Source BeaconDB (Mozilla MLS successor, no API key required)
    if (wifiAccessPoints.length >= 2) {
      try {
        const res = await fetch('https://api.beacondb.net/v1/geolocate', {
          method: 'POST',
          headers: {
            'Content-Type': 'application/json',
            'User-Agent': 'SONOMETRI-ITB-STEI/1.0 (https://sonometri.vercel.app)'
          },
          body: JSON.stringify({ considerIp: false, wifiAccessPoints }),
          signal: AbortSignal.timeout(2500)
        });
        if (res.ok) {
          const j = await res.json();
          if (j?.location && Number.isFinite(j.location.lat) && Number.isFinite(j.location.lng)) {
            const loc = {
              geo_lat: Number(j.location.lat.toFixed(5)),
              geo_lon: Number(j.location.lng.toFixed(5)),
              geo_accuracy_m: Number((j.accuracy || 60).toFixed(0)),
              geo_source: 'Wi-Fi WPS BeaconDB'
            };
            wpsCache.set(cacheKey, { ts: Date.now(), loc });
            return { ...headerGeo, ...loc };
          }
        }
      } catch {}
    }

    // Tier 3: RSSI-Weighted Campus Wi-Fi Fingerprint Registry (handles new Wi-Fi 6 APs at ITB Ganesha)
    let wSum = 0, latSum = 0, lonSum = 0, bestAcc = 9999, bestCity = null, bestSrc = null;
    for (const ap of aps) {
      const ssid = String(ap.ssid || '');
      for (const anchor of CAMPUS_WIFI_ANCHORS) {
        if (anchor.match.test(ssid)) {
          const rssi = Number.isFinite(Number(ap.rssi)) ? Number(ap.rssi) : -75;
          const weight = Math.pow(10, (rssi + 100) / 20) * (anchor.acc <= 50 ? 4.0 : 1.0);
          wSum += weight;
          latSum += anchor.lat * weight;
          lonSum += anchor.lon * weight;
          if (anchor.acc < bestAcc) {
            bestAcc = anchor.acc;
            bestCity = anchor.city;
            bestSrc = anchor.source;
          }
          break;
        }
      }
    }
    if (wSum > 0 && bestSrc) {
      const loc = {
        geo_lat: Number((latSum / wSum).toFixed(5)),
        geo_lon: Number((lonSum / wSum).toFixed(5)),
        geo_city: bestCity,
        geo_region: 'JB',
        geo_country: 'ID',
        geo_accuracy_m: bestAcc,
        geo_source: bestSrc
      };
      wpsCache.set(cacheKey, { ts: Date.now(), loc });
      return { ...headerGeo, ...loc };
    }
  }

  // Tier 4: Fallback to Vercel Edge IP Geolocation
  return {
    ...headerGeo,
    geo_accuracy_m: 8000,
    geo_source: 'IP Geolocation Gateway ISP'
  };
}

const memRows = [];
let pgPool = null;
let pgReady = false;
let sqliteDb = null;
let sqlitePath = '';

function getDbUrl() {
  return process.env.DATABASE_URL || process.env.POSTGRES_URL || process.env.POSTGRES_PRISMA_URL || '';
}

function sha256(str) {
  return createHash('sha256').update(String(str || '')).digest();
}

export function verifyIngestToken(authHeader) {
  const expected = process.env.INGEST_API_KEY || '';
  if (!expected) return true;
  const raw = String(authHeader || '');
  const token = raw.startsWith('Bearer ') ? raw.slice(7).trim() : raw.trim();
  if (!token) return false;
  return timingSafeEqual(sha256(token), sha256(expected));
}

function numOrNull(v, dec = 2) {
  if (v === null || v === undefined || v === '') return null;
  const n = Number(v);
  return Number.isFinite(n) ? Number(n.toFixed(dec)) : null;
}

function strOrNull(v, maxLen = 64) {
  if (v === null || v === undefined) return null;
  const s = String(v).trim();
  return s ? s.slice(0, maxLen) : null;
}

export function extractGeoFromHeaders(headers = {}) {
  const getH = k => headers[k] || headers[k.toLowerCase()] || '';
  const xff = String(getH('x-forwarded-for') || getH('x-real-ip') || '');
  const client_ip = xff ? xff.split(',')[0].trim() : null;
  const lat = numOrNull(getH('x-vercel-ip-latitude'), 5);
  const lon = numOrNull(getH('x-vercel-ip-longitude'), 5);
  let city = strOrNull(getH('x-vercel-ip-city'), 64);
  if (city) {
    try { city = decodeURIComponent(city); } catch {}
  }
  const region = strOrNull(getH('x-vercel-ip-country-region'), 32);
  const country = strOrNull(getH('x-vercel-ip-country'), 16);
  return {
    client_ip: strOrNull(client_ip, 64),
    geo_lat: lat,
    geo_lon: lon,
    geo_city: city,
    geo_region: region,
    geo_country: country
  };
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
    source_mode: String(body.source_mode || 'cloud_push').slice(0, 24),
    client_ip: strOrNull(body.client_ip, 64),
    geo_lat: numOrNull(body.geo_lat, 5),
    geo_lon: numOrNull(body.geo_lon, 5),
    geo_city: strOrNull(body.geo_city, 80),
    geo_region: strOrNull(body.geo_region, 32),
    geo_country: strOrNull(body.geo_country, 16),
    geo_source: strOrNull(body.geo_source, 48),
    geo_accuracy_m: numOrNull(body.geo_accuracy_m, 1)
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
        oled_ok BOOLEAN DEFAULT FALSE, source_mode TEXT DEFAULT 'cloud_push',
        client_ip TEXT, geo_lat REAL, geo_lon REAL,
        geo_city TEXT, geo_region TEXT, geo_country TEXT,
        geo_source TEXT, geo_accuracy_m REAL
      );
      ALTER TABLE suara_readings ADD COLUMN IF NOT EXISTS fft96 JSONB;
      ALTER TABLE suara_readings ADD COLUMN IF NOT EXISTS client_ip TEXT;
      ALTER TABLE suara_readings ADD COLUMN IF NOT EXISTS geo_lat REAL;
      ALTER TABLE suara_readings ADD COLUMN IF NOT EXISTS geo_lon REAL;
      ALTER TABLE suara_readings ADD COLUMN IF NOT EXISTS geo_city TEXT;
      ALTER TABLE suara_readings ADD COLUMN IF NOT EXISTS geo_region TEXT;
      ALTER TABLE suara_readings ADD COLUMN IF NOT EXISTS geo_country TEXT;
      ALTER TABLE suara_readings ADD COLUMN IF NOT EXISTS geo_source TEXT;
      ALTER TABLE suara_readings ADD COLUMN IF NOT EXISTS geo_accuracy_m REAL;
      CREATE INDEX IF NOT EXISTS idx_suara_device_time ON suara_readings (device_id, recorded_at DESC);
    `);
    pgReady = true;
  }
  return pgPool;
}

export async function initLocalSqlite(dbPath) {
  const { DatabaseSync } = await import('node:sqlite');
  sqlitePath = dbPath;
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
      oled_ok INTEGER DEFAULT 0, source_mode TEXT DEFAULT 'lan_poll',
      client_ip TEXT, geo_lat REAL, geo_lon REAL,
      geo_city TEXT, geo_region TEXT, geo_country TEXT,
      geo_source TEXT, geo_accuracy_m REAL
    );
    CREATE INDEX IF NOT EXISTS idx_local_ts ON suara_readings (device_id, ts_ms DESC);
  `);
  for (const col of [
    'fft96 TEXT', 'client_ip TEXT', 'geo_lat REAL', 'geo_lon REAL',
    'geo_city TEXT', 'geo_region TEXT', 'geo_country TEXT',
    'geo_source TEXT', 'geo_accuracy_m REAL'
  ]) {
    try { sqliteDb.exec(`ALTER TABLE suara_readings ADD COLUMN ${col};`); } catch {}
  }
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
           l10_db, l50_db, l90_db, dom_hz, oct31, fft96, wave64, sram_free, psram_free, rssi, oled_ok, source_mode,
           client_ip, geo_lat, geo_lon, geo_city, geo_region, geo_country, geo_source, geo_accuracy_m)
         VALUES ($1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12,$13,$14,$15,$16,$17,$18,$19,$20,$21,$22,$23,$24,$25,$26,$27,$28)`,
        [
          r.device_id, r.seq, r.recorded_at, r.laeq_db, r.lceq_db, r.lzeq_db, r.laf_max_db, r.lc_peak_db,
          r.l10_db, r.l50_db, r.l90_db, r.dom_hz,
          r.oct31 ? JSON.stringify(r.oct31) : null,
          r.fft96 ? JSON.stringify(r.fft96) : null,
          r.wave64 ? JSON.stringify(r.wave64) : null,
          r.sram_free, r.psram_free, r.rssi, r.oled_ok, r.source_mode,
          r.client_ip, r.geo_lat, r.geo_lon, r.geo_city, r.geo_region, r.geo_country, r.geo_source, r.geo_accuracy_m
        ]
      );
    }
    return list.length;
  }

  if (sqliteDb) {
    const stmt = sqliteDb.prepare(
      `INSERT INTO suara_readings
        (device_id, seq, ts_ms, recorded_at, laeq_db, lceq_db, lzeq_db, laf_max_db, lc_peak_db,
         l10_db, l50_db, l90_db, dom_hz, oct31, fft96, wave64, sram_free, psram_free, rssi, oled_ok, source_mode,
         client_ip, geo_lat, geo_lon, geo_city, geo_region, geo_country, geo_source, geo_accuracy_m)
       VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)`
    );
    for (const r of list) {
      stmt.run(
        r.device_id, r.seq, r.ts_ms, r.recorded_at, r.laeq_db, r.lceq_db, r.lzeq_db, r.laf_max_db, r.lc_peak_db,
        r.l10_db, r.l50_db, r.l90_db, r.dom_hz,
        r.oct31 ? JSON.stringify(r.oct31) : null,
        r.fft96 ? JSON.stringify(r.fft96) : null,
        r.wave64 ? JSON.stringify(r.wave64) : null,
        r.sram_free, r.psram_free, r.rssi, r.oled_ok ? 1 : 0, r.source_mode,
        r.client_ip, r.geo_lat, r.geo_lon, r.geo_city, r.geo_region, r.geo_country, r.geo_source, r.geo_accuracy_m
      );
    }
    return list.length;
  }

  for (const r of list) memRows.push(r);
  while (memRows.length > MAX_MEM_ROWS) memRows.shift();
  return list.length;
}

export async function queryReadings(rangeKey = '24h', limit = 1200) {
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
  const maxRows = Math.min(Math.max(Number(limit) || 1200, 10), 250000);

  const pg = await getPg();
  if (pg) {
    const res = await pg.query(
      `SELECT device_id, seq, EXTRACT(EPOCH FROM recorded_at)*1000 AS ts_ms, recorded_at,
              laeq_db, lceq_db, lzeq_db, laf_max_db, lc_peak_db, l10_db, l50_db, l90_db, dom_hz,
              oct31, fft96, wave64, sram_free, psram_free, rssi, oled_ok, source_mode,
              client_ip, geo_lat, geo_lon, geo_city, geo_region, geo_country, geo_source, geo_accuracy_m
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
              l10_db, l50_db, l90_db, dom_hz, oct31, fft96, wave64, sram_free, psram_free, rssi, oled_ok, source_mode,
              client_ip, geo_lat, geo_lon, geo_city, geo_region, geo_country, geo_source, geo_accuracy_m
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

export async function getStorageStats() {
  const pg = await getPg();
  if (pg) {
    const res = await pg.query(`
      SELECT
        COUNT(*)::bigint AS total_rows,
        COUNT(*) FILTER (WHERE recorded_at >= NOW() - INTERVAL '24 hours')::bigint AS rows_24h,
        MIN(recorded_at) AS first_ts,
        MAX(recorded_at) AS last_ts,
        pg_total_relation_size('suara_readings')::bigint AS table_bytes,
        pg_database_size(current_database())::bigint AS db_bytes
      FROM suara_readings
    `);
    const r = res.rows[0] || {};
    const totalRows = Number(r.total_rows || 0);
    const rows24h = Number(r.rows_24h || 0);
    const tableBytes = Number(r.table_bytes || 0);
    const dbBytes = Number(r.db_bytes || 0);
    const avgBytes = totalRows > 0 ? Math.round(tableBytes / totalRows) : 450;
    const freeBytes = Math.max(0, NEON_FREE_LIMIT_BYTES - dbBytes);
    const bytesPerDayObserved = rows24h > 0 ? rows24h * avgBytes : 0;
    const estDaysObserved = bytesPerDayObserved > 0 ? Number((freeBytes / bytesPerDayObserved).toFixed(1)) : null;
    const estDaysAt1sCompact = Number((freeBytes / (86400 * 424)).toFixed(1));
    const estDaysAt30s = Number((freeBytes / (2880 * Math.max(avgBytes, 800))).toFixed(1));
    const estDaysAt60s = Number((freeBytes / (1440 * Math.max(avgBytes, 800))).toFixed(1));
    return {
      total_rows: totalRows,
      rows_24h: rows24h,
      table_bytes: tableBytes,
      db_bytes: dbBytes,
      limit_bytes: NEON_FREE_LIMIT_BYTES,
      used_pct: Number(((dbBytes / NEON_FREE_LIMIT_BYTES) * 100).toFixed(2)),
      avg_bytes_per_row: avgBytes,
      first_ts: r.first_ts instanceof Date ? r.first_ts.toISOString() : (r.first_ts || null),
      last_ts: r.last_ts instanceof Date ? r.last_ts.toISOString() : (r.last_ts || null),
      est_days_observed: estDaysObserved,
      est_days_1s: estDaysAt1sCompact,
      est_days_30s: estDaysAt30s,
      est_days_60s: estDaysAt60s
    };
  }

  if (sqliteDb) {
    const r = sqliteDb.prepare('SELECT COUNT(*) AS total_rows, MIN(recorded_at) AS first_ts, MAX(recorded_at) AS last_ts FROM suara_readings').get();
    const r24 = sqliteDb.prepare('SELECT COUNT(*) AS c FROM suara_readings WHERE ts_ms >= ?').get(Date.now() - 86400000);
    let fileBytes = 0;
    try { fileBytes = statSync(sqlitePath).size; } catch {}
    const totalRows = Number(r?.total_rows || 0);
    const avgBytes = totalRows > 0 ? Math.round(fileBytes / totalRows) : 450;
    return {
      total_rows: totalRows,
      rows_24h: Number(r24?.c || 0),
      table_bytes: fileBytes,
      db_bytes: fileBytes,
      limit_bytes: NEON_FREE_LIMIT_BYTES,
      used_pct: Number(((fileBytes / NEON_FREE_LIMIT_BYTES) * 100).toFixed(2)),
      avg_bytes_per_row: avgBytes,
      first_ts: r?.first_ts || null,
      last_ts: r?.last_ts || null,
      est_days_observed: null,
      est_days_1s: Number(((NEON_FREE_LIMIT_BYTES - fileBytes) / (86400 * 424)).toFixed(1)),
      est_days_30s: Number(((NEON_FREE_LIMIT_BYTES - fileBytes) / (2880 * Math.max(avgBytes, 800))).toFixed(1)),
      est_days_60s: Number(((NEON_FREE_LIMIT_BYTES - fileBytes) / (1440 * Math.max(avgBytes, 800))).toFixed(1))
    };
  }

  return null;
}

export function extractLatestEnriched(rows) {
  if (!rows || rows.length === 0) return { latest: null, location: null };
  const latest = { ...rows[rows.length - 1] };
  let wpsLocation = null;
  let ipLocation = null;

  for (let i = rows.length - 1; i >= 0; i--) {
    const r = rows[i];
    if (!latest.oct31 && Array.isArray(r.oct31) && r.oct31.length > 0) latest.oct31 = r.oct31;
    if (!latest.fft96 && Array.isArray(r.fft96) && r.fft96.length > 0) latest.fft96 = r.fft96;
    if (!latest.wave64 && Array.isArray(r.wave64) && r.wave64.length > 0) latest.wave64 = r.wave64;
    if (r.geo_lat != null && r.geo_lon != null) {
      const src = String(r.geo_source || '');
      const locObj = {
        client_ip: r.client_ip || latest.client_ip || null,
        lat: r.geo_lat,
        lon: r.geo_lon,
        city: r.geo_city || null,
        region: r.geo_region || null,
        country: r.geo_country || null,
        accuracy_m: r.geo_accuracy_m ?? (src.startsWith('Wi-Fi') ? 50 : 8000),
        updated_at: r.recorded_at || null,
        source: src || 'IP Geolocation Gateway ISP'
      };
      if (!wpsLocation && src.startsWith('Wi-Fi')) {
        wpsLocation = locObj;
      } else if (!ipLocation) {
        ipLocation = locObj;
      }
    }
    if (latest.oct31 && latest.fft96 && latest.wave64 && wpsLocation) break;
  }

  const location = wpsLocation || ipLocation || null;
  return { latest, location };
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
  const header = 'recorded_at,device_id,seq,laeq_db,lceq_db,lzeq_db,laf_max_db,lc_peak_db,l10_db,l50_db,l90_db,dom_hz,sram_free,psram_free,rssi,source_mode,client_ip,geo_lat,geo_lon,geo_city\n';
  const body = rows.map(r => [
    r.recorded_at instanceof Date ? r.recorded_at.toISOString() : (r.recorded_at ?? ''),
    r.device_id, r.seq,
    r.laeq_db ?? '', r.lceq_db ?? '', r.lzeq_db ?? '',
    r.laf_max_db ?? '', r.lc_peak_db ?? '',
    r.l10_db ?? '', r.l50_db ?? '', r.l90_db ?? '',
    r.dom_hz ?? '', r.sram_free ?? '', r.psram_free ?? '', r.rssi ?? '', r.source_mode ?? '',
    r.client_ip ?? '', r.geo_lat ?? '', r.geo_lon ?? '', r.geo_city ?? ''
  ].join(',')).join('\n');
  return header + body + (body ? '\n' : '');
}
