import { timingSafeEqual, createHash } from 'node:crypto';
import { statSync } from 'node:fs';

const MAX_MEM_ROWS = 50000;
const STORAGE_LIMIT_BYTES = Math.max(64, Number(process.env.STORAGE_LIMIT_MB || 512)) * 1024 * 1024;
const DEFAULT_DEVICE_ID = 'sonometri-esp32s3-01';
const DEFAULT_SOURCE_MODE = '1_esp32s3';

// Multi-Tier Egress Shield: L1 in-process cache + optional L2 Upstash Redis REST (200 GB/mo free)
const l1Cache = new Map(); // key -> { exp, val }
const UPSTASH_URL = (process.env.UPSTASH_REDIS_REST_URL || '').replace(/\/$/, '');
const UPSTASH_TOKEN = process.env.UPSTASH_REDIS_REST_TOKEN || '';

async function cachedQuery(key, ttlMs, loader) {
  const now = Date.now();
  const hit = l1Cache.get(key);
  if (hit && hit.exp > now) return hit.val;

  if (UPSTASH_URL && UPSTASH_TOKEN && ttlMs >= 5000) {
    try {
      const r = await fetch(`${UPSTASH_URL}/get/${encodeURIComponent('sonometri:' + key)}`, {
        headers: { Authorization: `Bearer ${UPSTASH_TOKEN}` },
        signal: AbortSignal.timeout(900)
      });
      if (r.ok) {
        const j = await r.json();
        if (typeof j?.result === 'string' && j.result.length > 0) {
          const parsed = JSON.parse(j.result);
          l1Cache.set(key, { exp: now + ttlMs, val: parsed });
          return parsed;
        }
      }
    } catch {}
  }

  const val = await loader();
  if (val !== null && val !== undefined) {
    if (l1Cache.size > 160) {
      const firstKey = l1Cache.keys().next().value;
      if (firstKey) l1Cache.delete(firstKey);
    }
    l1Cache.set(key, { exp: Date.now() + ttlMs, val });
    if (UPSTASH_URL && UPSTASH_TOKEN && ttlMs >= 5000) {
      const ttlSec = Math.max(5, Math.round(ttlMs / 1000));
      fetch(`${UPSTASH_URL}/set/${encodeURIComponent('sonometri:' + key)}?EX=${ttlSec}`, {
        method: 'POST',
        headers: { Authorization: `Bearer ${UPSTASH_TOKEN}`, 'Content-Type': 'application/json' },
        body: JSON.stringify(val),
        signal: AbortSignal.timeout(900)
      }).catch(() => {});
    }
  }
  return val;
}

export function invalidateCachePrefixes(prefixes = []) {
  for (const k of Array.from(l1Cache.keys())) {
    if (prefixes.some(p => k.startsWith(p))) l1Cache.delete(k);
  }
}
const TZ_MAP = {
  WIB:  { code: 'WIB',  iana: 'Asia/Jakarta',  offsetMin: 420 },
  WITA: { code: 'WITA', iana: 'Asia/Makassar', offsetMin: 480 },
  WIT:  { code: 'WIT',  iana: 'Asia/Jayapura', offsetMin: 540 },
  UTC:  { code: 'UTC',  iana: 'UTC',           offsetMin: 0 }
};

export function resolveTz(tzParam = 'WIB') {
  const key = String(tzParam || 'WIB').toUpperCase().trim();
  if (TZ_MAP[key]) return TZ_MAP[key];
  if (key.includes('MAKASSAR')) return TZ_MAP.WITA;
  if (key.includes('JAYAPURA')) return TZ_MAP.WIT;
  if (key.includes('UTC') || key.includes('GMT')) return TZ_MAP.UTC;
  return TZ_MAP.WIB;
}

function cleanDeviceId(id) {
  const s = String(id || DEFAULT_DEVICE_ID).trim();
  if (!s || s === 'suara-esp32s3-01') return DEFAULT_DEVICE_ID;
  return s.replace(/^suara-/i, 'sonometri-').slice(0, 48);
}

function deviceFilterList(deviceId) {
  const raw = String(deviceId || '').trim();
  if (!raw || raw.toLowerCase() === 'all') return null;
  const norm = cleanDeviceId(raw);
  if (norm === DEFAULT_DEVICE_ID) return [DEFAULT_DEVICE_ID, 'suara-esp32s3-01'];
  return [norm];
}

function cleanSourceMode(src) {
  const s = String(src || DEFAULT_SOURCE_MODE).trim();
  if (!s || s === 'esp32_1s' || s === 'cloud_push') return DEFAULT_SOURCE_MODE;
  return s.slice(0, 24);
}

const wpsCache = new Map(); // key -> { ts, loc }
const nominatimCache = new Map(); // "lat,lon" -> { ts, address, city }
let lastSeenWifiAps = []; // Latest BSSID scan seen from ESP32 for self-learning GPS calibration

// Campus Wi-Fi Fingerprint Anchors (RSSI-weighted indoor/campus fallback when global crowdsourced DB lacks Wi-Fi 6 APs)
const CAMPUS_WIFI_ANCHORS = [
  { match: /lskk|labtek\s*8|labtek\s*viii|stei/i, lat: -6.89056, lon: 107.61083, acc: 35,  city: 'Labtek VIII STEI ITB Ganesha, Bandung', source: 'Wi-Fi WPS Fingerprint STEI ITB' },
  { match: /^itb\s*(hotspot|guest|iot)$/i,        lat: -6.89148, lon: 107.61066, acc: 120, city: 'Kampus ITB Ganesha, Bandung',            source: 'Wi-Fi WPS Fingerprint ITB Ganesha' }
];

export async function reverseGeocodeNominatim(lat, lon) {
  if (!Number.isFinite(Number(lat)) || !Number.isFinite(Number(lon))) return null;
  const key = `${Number(lat).toFixed(4)},${Number(lon).toFixed(4)}`;
  const cached = nominatimCache.get(key);
  if (cached && (Date.now() - cached.ts) < 900000) return cached;
  try {
    const url = `https://nominatim.openstreetmap.org/reverse?format=jsonv2&lat=${Number(lat).toFixed(6)}&lon=${Number(lon).toFixed(6)}&zoom=18&addressdetails=1`;
    const res = await fetch(url, {
      headers: { 'User-Agent': 'SONOMETRI-ITB-STEI/1.0 (https://sonometri.vercel.app)' },
      signal: AbortSignal.timeout(3000)
    });
    if (!res.ok) return null;
    const j = await res.json();
    const a = j?.address || {};
    const parts = [a.building || a.amenity || a.university, a.road, a.suburb || a.village, a.city || a.town || a.county, a.state].filter(Boolean);
    const out = {
      ts: Date.now(),
      address: parts.length ? parts.join(', ') : (j?.display_name || ''),
      city: [a.building || a.amenity || a.road || a.suburb, a.city || a.town || 'Bandung'].filter(Boolean).slice(0, 2).join(', ')
    };
    nominatimCache.set(key, out);
    return out;
  } catch {
    return null;
  }
}

function haversineMeters(lat1, lon1, lat2, lon2) {
  const R = 6371000;
  const toRad = d => (d * Math.PI) / 180;
  const dLat = toRad(lat2 - lat1);
  const dLon = toRad(lon2 - lon1);
  const a = Math.sin(dLat / 2) ** 2 + Math.cos(toRad(lat1)) * Math.cos(toRad(lat2)) * Math.sin(dLon / 2) ** 2;
  return 2 * R * Math.atan2(Math.sqrt(a), Math.sqrt(1 - a));
}

async function lookupDbWifiAnchors(aps, deviceId = DEFAULT_DEVICE_ID, allowDeviceFallback = true) {
  const macs = aps.map(a => String(a.mac || a.bssid || '').toUpperCase()).filter(Boolean).sort();
  const normDev = cleanDeviceId(deviceId);
  const cacheKey = `loc:anchor:${normDev}:${allowDeviceFallback ? 1 : 0}:${macs.slice(0, 6).join(',')}`;
  return cachedQuery(cacheKey, 60000, async () => {
    const devKeys = normDev === DEFAULT_DEVICE_ID
      ? ['DEVICE:sonometri-esp32s3-01', 'DEVICE:suara-esp32s3-01']
      : [`DEVICE:${normDev}`];
    const pg = await getPg();
    if (pg) {
      const res = allowDeviceFallback
        ? await pg.query(
            `SELECT bssid, ssid, lat, lon, accuracy_m, address, city, source, updated_at
               FROM suara_wifi_anchors
              WHERE bssid = ANY($1::text[]) OR bssid = ANY($2::text[])
              ORDER BY CASE WHEN bssid = ANY($2::text[]) THEN 0 ELSE 1 END, updated_at DESC
              LIMIT 8`,
            [macs, devKeys]
          )
        : (macs.length > 0
            ? await pg.query(
                `SELECT bssid, ssid, lat, lon, accuracy_m, address, city, source, updated_at
                   FROM suara_wifi_anchors
                  WHERE bssid = ANY($1::text[]) AND device_id = $2
                  ORDER BY updated_at DESC
                  LIMIT 8`,
                [macs, normDev]
              )
            : { rows: [] });
      if (res.rows.length > 0) {
        const top = res.rows[0];
        return {
          geo_lat: Number(Number(top.lat).toFixed(5)),
          geo_lon: Number(Number(top.lon).toFixed(5)),
          geo_accuracy_m: Number(top.accuracy_m || 250),
          geo_city: top.city || top.address || 'Lokasi Terkunci',
          geo_address: top.address || top.city || '',
          geo_source: top.source || 'Anchor Terkunci',
          anchor_mode: top.ssid === 'MANUAL_ANCHOR' ? 'manual' : (top.ssid === 'AUTO_LOCKED' ? 'auto_locked' : 'gps'),
          updated_at: top.updated_at instanceof Date ? top.updated_at.toISOString() : (top.updated_at || null)
        };
      }
      return null;
    }
    if (sqliteDb && allowDeviceFallback) {
      const row = sqliteDb.prepare(
        `SELECT bssid, ssid, lat, lon, accuracy_m, address, city, source, updated_at FROM suara_wifi_anchors WHERE bssid IN (?, ?, ?) ORDER BY updated_at DESC LIMIT 1`
      ).get(devKeys[0], devKeys[1] || devKeys[0], devKeys[2] || devKeys[0]);
      if (row) {
        return {
          geo_lat: Number(Number(row.lat).toFixed(5)),
          geo_lon: Number(Number(row.lon).toFixed(5)),
          geo_accuracy_m: Number(row.accuracy_m || 250),
          geo_city: row.city || row.address || 'Lokasi Terkunci',
          geo_address: row.address || row.city || '',
          geo_source: row.source || 'Anchor Terkunci',
          anchor_mode: row.ssid === 'MANUAL_ANCHOR' ? 'manual' : (row.ssid === 'AUTO_LOCKED' ? 'auto_locked' : 'gps'),
          updated_at: row.updated_at || null
        };
      }
    }
    return null;
  });
}

export async function clearDeviceAnchor(device_id = DEFAULT_DEVICE_ID) {
  device_id = cleanDeviceId(device_id);
  const devKeys = device_id === DEFAULT_DEVICE_ID
    ? ['DEVICE:sonometri-esp32s3-01', 'DEVICE:suara-esp32s3-01']
    : [`DEVICE:${device_id}`];
  const pg = await getPg();
  if (pg) {
    await pg.query(`DELETE FROM suara_wifi_anchors WHERE bssid = ANY($1::text[]) OR device_id = $2`, [devKeys, device_id]);
  } else if (sqliteDb) {
    sqliteDb.prepare(`DELETE FROM suara_wifi_anchors WHERE device_id = ? OR bssid IN (?, ?)`).run(device_id, devKeys[0], devKeys[1] || devKeys[0]);
  }
  wpsCache.clear();
  invalidateCachePrefixes(['loc:']);
  return { device_id, mode: 'auto', cleared: true };
}

export async function saveGpsCalibrationAnchor({ device_id = DEFAULT_DEVICE_ID, lat, lon, accuracy_m = 250, label = '', mode = 'gps' }) {
  device_id = cleanDeviceId(device_id);
  const nLat = Number(lat), nLon = Number(lon);
  if (!Number.isFinite(nLat) || !Number.isFinite(nLon) || Math.abs(nLat) > 90 || Math.abs(nLon) > 180) {
    throw new Error('Koordinat lat/lon tidak valid');
  }
  const radiusM = Number.isFinite(Number(accuracy_m)) ? Math.max(50, Math.min(5000, Number(Number(accuracy_m).toFixed(0)))) : 250;
  const nom = await reverseGeocodeNominatim(nLat, nLon);
  const cleanLabel = String(label || '').trim();
  const address = cleanLabel || nom?.address || `${nLat.toFixed(5)}, ${nLon.toFixed(5)}`;
  const city = cleanLabel || nom?.city || 'Bandung, ID';
  const anchorTag = mode === 'manual' ? 'MANUAL_ANCHOR' : (mode === 'auto_locked' ? 'AUTO_LOCKED' : 'PINNED_GPS');
  const source = mode === 'manual' ? 'Manual Pin (Geofence)' : (mode === 'auto_locked' ? 'Auto Locked (Geofence)' : 'GPS Lock (Geofence)');
  const nowIso = new Date().toISOString();

  // Bind to DEVICE:<id> + currently seen Wi-Fi BSSIDs for anti-theft environment fingerprint
  const keysToBind = [{ mac: `DEVICE:${device_id}`, ssid: anchorTag }];
  for (const ap of lastSeenWifiAps.slice(0, 8)) {
    const m = String(ap?.mac || ap?.bssid || '').toUpperCase();
    if (m.length >= 11) keysToBind.push({ mac: m, ssid: String(ap.ssid || '') });
  }

  const pg = await getPg();
  if (pg) {
    for (const k of keysToBind) {
      await pg.query(
        `INSERT INTO suara_wifi_anchors (bssid, device_id, ssid, lat, lon, accuracy_m, address, city, source, updated_at)
         VALUES ($1,$2,$3,$4,$5,$6,$7,$8,$9,$10)
         ON CONFLICT (bssid) DO UPDATE SET
           device_id = EXCLUDED.device_id, ssid = EXCLUDED.ssid, lat = EXCLUDED.lat, lon = EXCLUDED.lon,
           accuracy_m = EXCLUDED.accuracy_m, address = EXCLUDED.address, city = EXCLUDED.city,
           source = EXCLUDED.source, updated_at = EXCLUDED.updated_at`,
        [k.mac, device_id, k.ssid, nLat, nLon, radiusM, address, city, source, nowIso]
      );
    }
  } else if (sqliteDb) {
    const stmt = sqliteDb.prepare(
      `INSERT OR REPLACE INTO suara_wifi_anchors (bssid, device_id, ssid, lat, lon, accuracy_m, address, city, source, updated_at)
       VALUES (?,?,?,?,?,?,?,?,?,?)`
    );
    for (const k of keysToBind) {
      stmt.run(k.mac, device_id, k.ssid, nLat, nLon, radiusM, address, city, source, nowIso);
    }
  }
  wpsCache.clear();
  invalidateCachePrefixes(['loc:']);
  return {
    device_id,
    mode: mode === 'manual' ? 'manual' : (mode === 'auto_locked' ? 'auto_locked' : 'gps'),
    lat: Number(nLat.toFixed(6)),
    lon: Number(nLon.toFixed(6)),
    radius_m: radiusM,
    accuracy_m: radiusM,
    address,
    city,
    source,
    bound_bssids: keysToBind.length - 1,
    updated_at: nowIso
  };
}

async function queryLatestGeoRowOnly(deviceId = '') {
  const devList = deviceFilterList(deviceId);
  const pg = await getPg();
  if (pg) {
    // Strictly latest recorded_at row so real movement / GPS changes are always visible immediately!
    const res = devList
      ? await pg.query(`
          SELECT client_ip, geo_lat, geo_lon, geo_city, geo_region, geo_country, geo_source, geo_accuracy_m, recorded_at, laf_max_db
            FROM suara_readings
           WHERE geo_lat IS NOT NULL AND geo_lon IS NOT NULL AND device_id = ANY($1::text[])
           ORDER BY recorded_at DESC
           LIMIT 1
        `, [devList])
      : await pg.query(`
          SELECT client_ip, geo_lat, geo_lon, geo_city, geo_region, geo_country, geo_source, geo_accuracy_m, recorded_at, laf_max_db
            FROM suara_readings
           WHERE geo_lat IS NOT NULL AND geo_lon IS NOT NULL
           ORDER BY recorded_at DESC
           LIMIT 1
        `);
    const r = res.rows[0];
    if (!r) return null;
    const src = String(r.geo_source || '');
    return {
      client_ip: r.client_ip || null,
      lat: Number(r.geo_lat),
      lon: Number(r.geo_lon),
      city: r.geo_city || null,
      region: r.geo_region || null,
      country: r.geo_country || null,
      accuracy_m: r.geo_accuracy_m ?? (src.includes('GPS') ? 10 : (src.startsWith('Wi-Fi') ? 50 : 8000)),
      updated_at: r.recorded_at instanceof Date ? r.recorded_at.toISOString() : (r.recorded_at || null),
      laf_max_db: r.laf_max_db != null ? Number(r.laf_max_db) : null,
      source: src || 'IP Geolocation Gateway ISP'
    };
  }
  if (sqliteDb) {
    const r = sqliteDb.prepare(`
      SELECT client_ip, geo_lat, geo_lon, geo_city, geo_region, geo_country, geo_source, geo_accuracy_m, recorded_at
        FROM suara_readings
       WHERE geo_lat IS NOT NULL AND geo_lon IS NOT NULL
       ORDER BY ts_ms DESC
       LIMIT 1
    `).get();
    if (!r) return null;
    const src = String(r.geo_source || '');
    return {
      client_ip: r.client_ip || null,
      lat: Number(r.geo_lat),
      lon: Number(r.geo_lon),
      city: r.geo_city || null,
      region: r.geo_region || null,
      country: r.geo_country || null,
      accuracy_m: r.geo_accuracy_m ?? (src.startsWith('Wi-Fi') ? 50 : 8000),
      updated_at: r.recorded_at || null,
      source: src || 'IP Geolocation Gateway ISP'
    };
  }
  for (let i = memRows.length - 1; i >= 0; i--) {
    const r = memRows[i];
    if (devList && !devList.includes(r.device_id)) continue;
    if (r.geo_lat != null && r.geo_lon != null) {
      return {
        client_ip: r.client_ip || null,
        lat: Number(r.geo_lat),
        lon: Number(r.geo_lon),
        city: r.geo_city || null,
        region: r.geo_region || null,
        country: r.geo_country || null,
        accuracy_m: r.geo_accuracy_m ?? 50,
        updated_at: r.recorded_at || null,
        source: r.geo_source || 'IP Geolocation Gateway ISP'
      };
    }
  }
  return null;
}

export async function getLatestLocationFull(deviceId = DEFAULT_DEVICE_ID) {
  const isAll = !deviceId || String(deviceId).toLowerCase() === 'all';
  const normId = isAll ? 'all' : cleanDeviceId(deviceId);
  return cachedQuery(`loc:${normId}`, 30000, async () => {
    const [dbAnchor, rowLoc] = await Promise.all([
      lookupDbWifiAnchors([], isAll ? DEFAULT_DEVICE_ID : normId, true).catch(() => null),
      queryLatestGeoRowOnly(isAll ? '' : normId).catch(() => null)
    ]);

    const chosen = dbAnchor
      ? {
          lat: dbAnchor.geo_lat,
          lon: dbAnchor.geo_lon,
          accuracy_m: dbAnchor.geo_accuracy_m,
          city: dbAnchor.geo_city,
          source: dbAnchor.geo_source,
          client_ip: rowLoc?.client_ip || null,
          updated_at: rowLoc?.updated_at || dbAnchor.updated_at || new Date().toISOString()
        }
      : rowLoc;

    if (!chosen) return null;

    // Anti-Theft Geofence Evaluation: Compare Installed Anchor vs Live Telemetry Location
    let security = {
      armed: false,
      status: 'UNARMED',
      distance_m: null,
      radius_m: 250,
      note: 'Auto mode'
    };
    if (dbAnchor) {
      const radiusM = Math.max(50, Number(dbAnchor.geo_accuracy_m || 250));
      const lastSeenMs = rowLoc?.updated_at ? Date.parse(rowLoc.updated_at) : 0;
      const ageSec = lastSeenMs ? Math.round((Date.now() - lastSeenMs) / 1000) : 999999;
      const isOnline = ageSec < 180;
      const liveAcc = Number(rowLoc?.accuracy_m ?? 8000);
      const isCoarseIp = liveAcc >= 2000 && !String(rowLoc?.source || '').includes('GPS') && !String(rowLoc?.source || '').includes('Wi-Fi');
      const distM = (rowLoc && Number.isFinite(rowLoc.lat) && Number.isFinite(rowLoc.lon))
        ? Math.round(haversineMeters(dbAnchor.geo_lat, dbAnchor.geo_lon, rowLoc.lat, rowLoc.lon))
        : null;
      const effectiveThresh = isCoarseIp ? Math.max(15000, radiusM) : Math.max(radiusM, Math.round(liveAcc * 1.2));
      let status = 'SAFE';
      let note = distM != null ? (`Locked (${distM} m)`) : 'Locked';
      if (distM != null && distM > effectiveThresh) {
        status = 'ALERT_MOVED';
        note = `MOVED ${distM >= 1000 ? (distM / 1000).toFixed(1) + ' km' : distM + ' m'} (> ${radiusM} m)`;
      } else if (!isOnline) {
        const shocked = rowLoc?.laf_max_db != null && rowLoc.laf_max_db >= 105;
        status = shocked ? 'ALERT_TAMPER' : 'OFFLINE';
        note = shocked ? `Tamper shock (${rowLoc.laf_max_db.toFixed(0)} dB) + Offline` : `Offline (${Math.round(ageSec / 60)}m)`;
      } else if (isCoarseIp) {
        note = `Armed (${radiusM} m) - IP coarse`;
      }
      security = { armed: true, status, distance_m: distM, radius_m: radiusM, is_coarse_ip: isCoarseIp, note };
    }

    const nom = await reverseGeocodeNominatim(chosen.lat, chosen.lon);
    return {
      device_id: isAll ? DEFAULT_DEVICE_ID : normId,
      mode: dbAnchor ? (dbAnchor.anchor_mode || 'manual') : 'auto',
      lat: chosen.lat,
      lon: chosen.lon,
      accuracy_m: chosen.accuracy_m,
      source: chosen.source,
      city: chosen.city || nom?.city || 'Bandung, ID',
      address: dbAnchor?.geo_address || nom?.address || chosen.city || '',
      client_ip: chosen.client_ip || null,
      anchor: dbAnchor ? {
        lat: dbAnchor.geo_lat,
        lon: dbAnchor.geo_lon,
        city: dbAnchor.geo_city,
        radius_m: dbAnchor.geo_accuracy_m,
        source: dbAnchor.geo_source,
        mode: dbAnchor.anchor_mode || 'manual'
      } : null,
      live: rowLoc ? {
        lat: rowLoc.lat,
        lon: rowLoc.lon,
        city: rowLoc.city,
        source: rowLoc.source,
        accuracy_m: rowLoc.accuracy_m,
        updated_at: rowLoc.updated_at
      } : null,
      security,
      osm_url: `https://www.openstreetmap.org/?mlat=${Number(chosen.lat).toFixed(5)}&mlon=${Number(chosen.lon).toFixed(5)}#map=17/${Number(chosen.lat).toFixed(5)}/${Number(chosen.lon).toFixed(5)}`,
      updated_at: chosen.updated_at || new Date().toISOString()
    };
  });
}

export async function resolveDeviceLocation(wifiAps, headerGeo = {}, deviceId = DEFAULT_DEVICE_ID) {
  deviceId = cleanDeviceId(deviceId);
  const aps = Array.isArray(wifiAps)
    ? wifiAps
        .map(a => ({ ...a, mac: String(a?.mac || a?.bssid || '').toUpperCase() }))
        .filter(a => a.mac.length >= 11)
        .slice(0, 10)
    : [];
  if (aps.length > 0) lastSeenWifiAps = aps;

  // Tier 1: Match LIVE scanned BSSIDs ONLY (never force DEVICE:<id> fallback, so real movement is detectable for anti-theft!)
  if (aps.length > 0) {
    try {
      const dbMatch = await lookupDbWifiAnchors(aps, deviceId, false);
      if (dbMatch) return { ...headerGeo, ...dbMatch, geo_source: 'Wi-Fi WPS Verified Anchor' };
    } catch {}
  }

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

    // Tier 2: Optional Google Geolocation API (15-35 m worldwide)
    const gKey = process.env.GOOGLE_GEOLOCATION_API_KEY || '';
    if (gKey && wifiAccessPoints.length >= 2) {
      try {
        const res = await fetch(`https://www.googleapis.com/geolocation/v1/geolocate?key=${encodeURIComponent(gKey)}`, {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ considerIp: false, wifiAccessPoints }),
          signal: AbortSignal.timeout(2200)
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

    // Tier 3A: Free Open-Source BeaconDB (Mozilla MLS successor, no API key)
    if (wifiAccessPoints.length >= 2) {
      try {
        const res = await fetch('https://api.beacondb.net/v1/geolocate', {
          method: 'POST',
          headers: {
            'Content-Type': 'application/json',
            'User-Agent': 'SONOMETRI-ITB-STEI/1.0 (https://sonometri.vercel.app)'
          },
          body: JSON.stringify({ considerIp: false, wifiAccessPoints }),
          signal: AbortSignal.timeout(2200)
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

    // Tier 3B: Free Simple HTTP GET Mylnikov Wi-Fi BSSID API (no API key)
    for (const ap of wifiAccessPoints.slice(0, 2)) {
      try {
        const res = await fetch(`https://api.mylnikov.org/geolocation/wifi?v=1.1&data=open&bssid=${encodeURIComponent(ap.macAddress)}`, {
          headers: { 'User-Agent': 'SONOMETRI-ITB-STEI/1.0' },
          signal: AbortSignal.timeout(1800)
        });
        if (res.ok) {
          const j = await res.json();
          if (j?.result === 200 && Number.isFinite(j?.data?.lat) && Number.isFinite(j?.data?.lon)) {
            const loc = {
              geo_lat: Number(Number(j.data.lat).toFixed(5)),
              geo_lon: Number(Number(j.data.lon).toFixed(5)),
              geo_accuracy_m: Number((j.data.range || 80).toFixed(0)),
              geo_source: 'Wi-Fi WPS Mylnikov GET'
            };
            wpsCache.set(cacheKey, { ts: Date.now(), loc });
            return { ...headerGeo, ...loc };
          }
        }
      } catch {}
    }

    // Tier 4: RSSI-Weighted Campus Wi-Fi Fingerprint Registry (ITB Ganesha)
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

  // Tier 5: Fallback to Vercel Edge IP Geolocation
  return {
    ...headerGeo,
    geo_accuracy_m: 8000,
    geo_source: 'IP Geolocation Gateway ISP'
  };
}

const memRows = [];
let pgPool = null;
let pgReady = false;
let hasTimescaleDb = false;
let sqliteDb = null;
let sqlitePath = '';

function getDbUrl() {
  return process.env.TIMESCALE_URL || process.env.DATABASE_URL || process.env.POSTGRES_URL || process.env.POSTGRES_PRISMA_URL || '';
}

function resolveSslConfig() {
  const mode = String(process.env.DATABASE_SSL || '').toLowerCase().trim();
  if (mode === 'false' || mode === 'disable' || mode === '0') return false;
  const rawCa = process.env.DATABASE_CA_CERT || '';
  if (rawCa) {
    const pem = rawCa.includes('BEGIN CERTIFICATE')
      ? rawCa.replace(/\\n/g, '\n')
      : Buffer.from(rawCa, 'base64').toString('utf8');
    return { rejectUnauthorized: mode !== 'no-verify', ca: pem };
  }
  return { rejectUnauthorized: false };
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
    device_id: cleanDeviceId(body.device_id),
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
    source_mode: cleanSourceMode(body.source_mode),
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
      ssl: resolveSslConfig(),
      max: Math.min(10, Math.max(1, Number(process.env.PG_POOL_MAX || 3))),
      idleTimeoutMillis: 20000,
      connectionTimeoutMillis: 8000
    });
  }
  if (!pgReady) {
    await pgPool.query(`
      CREATE TABLE IF NOT EXISTS suara_readings (
        id BIGSERIAL PRIMARY KEY,
        device_id TEXT NOT NULL DEFAULT 'sonometri-esp32s3-01',
        seq BIGINT NOT NULL DEFAULT 0,
        recorded_at TIMESTAMPTZ NOT NULL DEFAULT NOW(),
        laeq_db REAL NOT NULL,
        lceq_db REAL, lzeq_db REAL, laf_max_db REAL, lc_peak_db REAL,
        l10_db REAL, l50_db REAL, l90_db REAL, dom_hz REAL,
        oct31 JSONB, fft96 JSONB, wave64 JSONB,
        sram_free INTEGER, psram_free INTEGER, rssi INTEGER,
        oled_ok BOOLEAN DEFAULT FALSE, source_mode TEXT DEFAULT '1_esp32s3',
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
      CREATE INDEX IF NOT EXISTS idx_suara_recorded_at ON suara_readings (recorded_at DESC);
      CREATE INDEX IF NOT EXISTS idx_suara_geo_latest ON suara_readings (recorded_at DESC) WHERE geo_lat IS NOT NULL;
      CREATE INDEX IF NOT EXISTS idx_suara_spec_latest ON suara_readings (recorded_at DESC) WHERE oct31 IS NOT NULL;
      CREATE TABLE IF NOT EXISTS suara_wifi_anchors (
        bssid TEXT PRIMARY KEY,
        device_id TEXT NOT NULL DEFAULT 'sonometri-esp32s3-01',
        ssid TEXT,
        lat REAL NOT NULL,
        lon REAL NOT NULL,
        accuracy_m REAL DEFAULT 10,
        address TEXT,
        city TEXT,
        source TEXT DEFAULT 'Kalibrasi GPS HP dan BSSID',
        updated_at TIMESTAMPTZ NOT NULL DEFAULT NOW()
      );
      CREATE TABLE IF NOT EXISTS suara_live_spectrum (
        device_id TEXT PRIMARY KEY,
        updated_at TIMESTAMPTZ NOT NULL DEFAULT NOW(),
        ts_ms BIGINT NOT NULL DEFAULT 0,
        laeq_db REAL,
        lzeq_db REAL,
        dom_hz REAL,
        oct31 JSONB
      );
      CREATE TABLE IF NOT EXISTS suara_alert_cursor (
        device_id TEXT PRIMARY KEY,
        above_noise BOOLEAN NOT NULL DEFAULT FALSE,
        last_ts_ms BIGINT NOT NULL DEFAULT 0,
        last_security_status TEXT NOT NULL DEFAULT 'UNARMED',
        last_theft_alert_ms BIGINT NOT NULL DEFAULT 0,
        updated_at TIMESTAMPTZ NOT NULL DEFAULT NOW()
      );
      CREATE TABLE IF NOT EXISTS suara_alert_queue (
        id BIGSERIAL PRIMARY KEY,
        device_id TEXT NOT NULL,
        alert_type TEXT NOT NULL DEFAULT 'NOISE_HIGH',
        ts_ms BIGINT NOT NULL,
        laeq_db REAL,
        threshold_db REAL,
        message_text TEXT NOT NULL,
        status TEXT NOT NULL DEFAULT 'pending',
        try_after_ms BIGINT NOT NULL DEFAULT 0,
        claimed_at_ms BIGINT,
        message_id TEXT,
        created_at TIMESTAMPTZ NOT NULL DEFAULT NOW()
      );
      CREATE INDEX IF NOT EXISTS idx_alert_queue_pending
        ON suara_alert_queue (status, id) WHERE status IN ('pending', 'sending');
    `);
    try {
      await pgPool.query(`
        DELETE FROM suara_readings a
        USING suara_readings b
        WHERE a.id > b.id
          AND a.device_id = b.device_id
          AND a.recorded_at = b.recorded_at;
        CREATE UNIQUE INDEX IF NOT EXISTS idx_suara_device_recorded_uniq
          ON suara_readings (device_id, recorded_at);
      `);
    } catch {}
    try {
      const tsCheck = await pgPool.query(`SELECT extname FROM pg_extension WHERE extname = 'timescaledb' LIMIT 1`);
      hasTimescaleDb = tsCheck.rows.length > 0;
    } catch {
      hasTimescaleDb = false;
    }
    pgReady = true;
  }
  return pgPool;
}

export async function getDbHandles() {
  const pg = await getPg();
  return { pg, sqliteDb };
}

export function normalizeDeviceIdPublic(id) {
  return cleanDeviceId(id);
}

export async function initLocalSqlite(dbPath) {
  const { DatabaseSync } = await import('node:sqlite');
  sqlitePath = dbPath;
  sqliteDb = new DatabaseSync(dbPath);
  sqliteDb.exec(`
    PRAGMA busy_timeout = 5000;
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
    CREATE UNIQUE INDEX IF NOT EXISTS idx_local_device_recorded_uniq ON suara_readings (device_id, recorded_at);
    CREATE TABLE IF NOT EXISTS suara_wifi_anchors (
      bssid TEXT PRIMARY KEY,
      device_id TEXT NOT NULL DEFAULT 'suara-esp32s3-01',
      ssid TEXT,
      lat REAL NOT NULL,
      lon REAL NOT NULL,
      accuracy_m REAL DEFAULT 10,
      address TEXT,
      city TEXT,
      source TEXT DEFAULT 'Kalibrasi GPS HP dan BSSID',
      updated_at TEXT NOT NULL
    );
    CREATE TABLE IF NOT EXISTS suara_alert_cursor (
      device_id TEXT PRIMARY KEY,
      above_noise INTEGER NOT NULL DEFAULT 0,
      last_ts_ms INTEGER NOT NULL DEFAULT 0,
      last_security_status TEXT NOT NULL DEFAULT 'UNARMED',
      last_theft_alert_ms INTEGER NOT NULL DEFAULT 0,
      updated_at TEXT NOT NULL DEFAULT ''
    );
    CREATE TABLE IF NOT EXISTS suara_alert_queue (
      id INTEGER PRIMARY KEY AUTOINCREMENT,
      device_id TEXT NOT NULL,
      alert_type TEXT NOT NULL DEFAULT 'NOISE_HIGH',
      ts_ms INTEGER NOT NULL,
      laeq_db REAL,
      threshold_db REAL,
      message_text TEXT NOT NULL,
      status TEXT NOT NULL DEFAULT 'pending',
      try_after_ms INTEGER NOT NULL DEFAULT 0,
      claimed_at_ms INTEGER,
      message_id TEXT,
      created_at TEXT NOT NULL DEFAULT ''
    );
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
  if (getDbUrl()) {
    if (hasTimescaleDb || process.env.TIMESCALE_URL) return 'PostgreSQL TimescaleDB High Egress';
    return 'PostgreSQL Permanen Edge Cached';
  }
  if (sqliteDb) return 'Node.js SQLite Permanen Lokal';
  return 'Vercel Serverless Memori Sementara';
}

export async function insertReadings(items) {
  const list = (Array.isArray(items) ? items : [items]).map(normalizeReading).filter(Boolean);
  if (list.length === 0) return 0;

  const pg = await getPg();
  if (pg) {
    let insertedCount = 0;
    for (const r of list) {
      const ins = await pg.query(
        `INSERT INTO suara_readings
          (device_id, seq, recorded_at, laeq_db, lceq_db, lzeq_db, laf_max_db, lc_peak_db,
           l10_db, l50_db, l90_db, dom_hz, oct31, fft96, wave64, sram_free, psram_free, rssi, oled_ok, source_mode,
           client_ip, geo_lat, geo_lon, geo_city, geo_region, geo_country, geo_source, geo_accuracy_m)
         VALUES ($1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12,$13,$14,$15,$16,$17,$18,$19,$20,$21,$22,$23,$24,$25,$26,$27,$28)
         ON CONFLICT (device_id, recorded_at) DO NOTHING
         RETURNING id`,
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
      if (ins.rowCount > 0) insertedCount++;
    }
    invalidateCachePrefixes(['recent:', 'latest:', 'devices:', 'series:', 'diurnal:']);
    return insertedCount;
  }

  if (sqliteDb) {
    const stmt = sqliteDb.prepare(
      `INSERT OR IGNORE INTO suara_readings
        (device_id, seq, ts_ms, recorded_at, laeq_db, lceq_db, lzeq_db, laf_max_db, lc_peak_db,
         l10_db, l50_db, l90_db, dom_hz, oct31, fft96, wave64, sram_free, psram_free, rssi, oled_ok, source_mode,
         client_ip, geo_lat, geo_lon, geo_city, geo_region, geo_country, geo_source, geo_accuracy_m)
       VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)`
    );
    let insertedCount = 0;
    for (const r of list) {
      const info = stmt.run(
        r.device_id, r.seq, r.ts_ms, r.recorded_at, r.laeq_db, r.lceq_db, r.lzeq_db, r.laf_max_db, r.lc_peak_db,
        r.l10_db, r.l50_db, r.l90_db, r.dom_hz,
        r.oct31 ? JSON.stringify(r.oct31) : null,
        r.fft96 ? JSON.stringify(r.fft96) : null,
        r.wave64 ? JSON.stringify(r.wave64) : null,
        r.sram_free, r.psram_free, r.rssi, r.oled_ok ? 1 : 0, r.source_mode,
        r.client_ip, r.geo_lat, r.geo_lon, r.geo_city, r.geo_region, r.geo_country, r.geo_source, r.geo_accuracy_m
      );
      if (info && info.changes > 0) insertedCount++;
    }
    return insertedCount;
  }

  for (const r of list) memRows.push(r);
  while (memRows.length > MAX_MEM_ROWS) memRows.shift();
  return list.length;
}

export async function queryDevices() {
  return cachedQuery('devices:list', 45000, async () => {
    const defaults = new Map([
      ['sonometri-esp32s3-01', { device_id: 'sonometri-esp32s3-01', label: 'Node 1: ESP32 S3 (1_esp32s3)', source_mode: '1_esp32s3', online: false, laeq_db: null, ts_ms: null, geo_city: null }],
      ['sonometri-rpi4-01',    { device_id: 'sonometri-rpi4-01',    label: 'Node 2: SONOMETRI (2_esp32s3)', source_mode: '2_esp32s3', online: false, laeq_db: null, ts_ms: null, geo_city: null }],
      ['sonometri-esp32s3-03', { device_id: 'sonometri-esp32s3-03', label: 'Node 3: ESP32 S3 (3_esp32s3)', source_mode: '3_esp32s3', online: false, laeq_db: null, ts_ms: null, geo_city: null }]
    ]);
    const pg = await getPg();
    if (pg) {
      const res = await pg.query(`
        SELECT DISTINCT ON (device_id)
          device_id, source_mode, laeq_db, lceq_db, lzeq_db, dom_hz, sram_free, psram_free, geo_city,
          EXTRACT(EPOCH FROM recorded_at)*1000 AS ts_ms
        FROM suara_readings
        ORDER BY device_id, recorded_at DESC
      `);
      for (const r of res.rows) {
        const id = cleanDeviceId(r.device_id);
        const tsMs = Math.round(Number(r.ts_ms));
        const prev = defaults.get(id);
        if (!prev || !prev.ts_ms || tsMs > prev.ts_ms) {
          const src = cleanSourceMode(r.source_mode);
          const lbl = id === 'sonometri-esp32s3-01'
            ? `Node 1: ESP32 S3 (${src})`
            : (id === 'sonometri-rpi4-01'
              ? `Node 2: ${src.includes('rpi4') ? 'Raspberry Pi 4' : 'ESP32 S3'} (${src})`
              : (id === 'sonometri-esp32s3-03' ? `Node 3: ESP32 S3 (${src})` : `${id} (${src})`));
          defaults.set(id, {
            device_id: id,
            label: lbl,
            source_mode: src,
            online: (Date.now() - tsMs) < 180000,
            laeq_db: r.laeq_db != null ? Number(r.laeq_db) : null,
            lceq_db: r.lceq_db != null ? Number(r.lceq_db) : null,
            lzeq_db: r.lzeq_db != null ? Number(r.lzeq_db) : null,
            dom_hz: r.dom_hz != null ? Number(r.dom_hz) : null,
            sram_free: r.sram_free != null ? Number(r.sram_free) : null,
            psram_free: r.psram_free != null ? Number(r.psram_free) : null,
            ts_ms: tsMs,
            geo_city: r.geo_city || null
          });
        }
      }
    }
    return Array.from(defaults.values());
  });
}

export async function queryReadings(rangeKey = '24h', limit = 1200, deviceId = '', fromMs = 0, toMs = 0) {
  const ranges = {
    '1h': 3600e3,
    '5h': 5 * 3600e3,
    '6h': 6 * 3600e3,
    '24h': 24 * 3600e3,
    '1d': 24 * 3600e3,
    '3d': 3 * 24 * 3600e3,
    '7d': 7 * 24 * 3600e3,
    '31d': 31 * 24 * 3600e3,
    'all': null
  };
  const useCustom = Number.isFinite(fromMs) && Number.isFinite(toMs) && fromMs > 1700000000000 && toMs > fromMs;
  const spanMs = (rangeKey in ranges) ? ranges[rangeKey] : ranges['24h'];
  const sinceMs = useCustom ? fromMs : (spanMs ? (Date.now() - spanMs) : 0);
  const untilMs = useCustom ? toMs : 0;
  const maxRows = Math.min(Math.max(Number(limit) || 1200, 10), 250000);
  const devList = deviceFilterList(deviceId);

  const pg = await getPg();
  if (pg) {
    let sql = `SELECT device_id, seq, EXTRACT(EPOCH FROM recorded_at)*1000 AS ts_ms, recorded_at,
                      laeq_db, lzeq_db, laf_max_db, l10_db, l90_db, dom_hz, oct31, sram_free, psram_free, rssi, oled_ok, source_mode,
                      client_ip, geo_lat, geo_lon, geo_city, geo_region, geo_country, geo_source, geo_accuracy_m
                 FROM suara_readings
                WHERE recorded_at >= TO_TIMESTAMP($1 / 1000.0)`;
    const params = [sinceMs];
    if (untilMs > 0) {
      params.push(untilMs);
      sql += ` AND recorded_at <= TO_TIMESTAMP($${params.length} / 1000.0)`;
    }
    if (devList) {
      params.push(devList);
      sql += ` AND device_id = ANY($${params.length}::text[])`;
    }
    params.push(maxRows);
    sql += ` ORDER BY recorded_at DESC LIMIT $${params.length}`;
    const res = await pg.query(sql, params);
    return res.rows.reverse().map(r => ({
      ...r,
      device_id: cleanDeviceId(r.device_id),
      source_mode: cleanSourceMode(r.source_mode),
      recorded_at: r.recorded_at instanceof Date ? r.recorded_at.toISOString() : r.recorded_at,
      ts_ms: Math.round(Number(r.ts_ms))
    }));
  }

  if (sqliteDb) {
    const rows = sqliteDb.prepare(
      `SELECT device_id, seq, ts_ms, recorded_at, laeq_db, lzeq_db, laf_max_db, l10_db, l90_db, dom_hz, oct31, sram_free, psram_free, rssi, oled_ok, source_mode,
              client_ip, geo_lat, geo_lon, geo_city, geo_region, geo_country, geo_source, geo_accuracy_m
         FROM suara_readings
        WHERE ts_ms >= ? AND (? = 0 OR ts_ms <= ?)
        ORDER BY ts_ms DESC
        LIMIT ?`
    ).all(sinceMs, untilMs, untilMs, maxRows);
    return rows.reverse().filter(r => !devList || devList.includes(cleanDeviceId(r.device_id))).map(r => ({
      ...r,
      device_id: cleanDeviceId(r.device_id),
      source_mode: cleanSourceMode(r.source_mode),
      oct31: r.oct31 ? JSON.parse(r.oct31) : null,
      oled_ok: Boolean(r.oled_ok)
    }));
  }

  return memRows.filter(r => r.ts_ms >= sinceMs && (untilMs === 0 || r.ts_ms <= untilMs) && (!devList || devList.includes(cleanDeviceId(r.device_id)))).slice(-maxRows);
}

// Ultra-low-egress recent scalar rows (only the single newest row attaches atomic oct31 -> 100% synced, 96% smaller!)
export async function queryRecentScalar(limit = 25, deviceId = '') {
  const maxRows = Math.min(Math.max(Number(limit) || 25, 1), 100);
  const devList = deviceFilterList(deviceId);
  const cacheKey = `recent:scalar:${devList ? devList[0] : 'all'}:${maxRows}`;
  const ttlMs = 5000;
  return cachedQuery(cacheKey, ttlMs, async () => {
    const pg = await getPg();
    if (pg) {
      const res = devList
        ? await pg.query(
            `SELECT device_id, seq, EXTRACT(EPOCH FROM recorded_at)*1000 AS ts_ms, recorded_at,
                    laeq_db, lceq_db, lzeq_db, laf_max_db, lc_peak_db, l10_db, l50_db, l90_db, dom_hz,
                    sram_free, psram_free, rssi, oled_ok, source_mode,
                    (oct31 IS NOT NULL OR fft96 IS NOT NULL) AS has_spec,
                    CASE WHEN ROW_NUMBER() OVER (ORDER BY recorded_at DESC) = 1 THEN oct31 ELSE NULL END AS oct31
               FROM suara_readings
              WHERE device_id = ANY($2::text[])
              ORDER BY recorded_at DESC
              LIMIT $1`,
            [maxRows, devList]
          )
        : await pg.query(
            `SELECT device_id, seq, EXTRACT(EPOCH FROM recorded_at)*1000 AS ts_ms, recorded_at,
                    laeq_db, lceq_db, lzeq_db, laf_max_db, lc_peak_db, l10_db, l50_db, l90_db, dom_hz,
                    sram_free, psram_free, rssi, oled_ok, source_mode,
                    (oct31 IS NOT NULL OR fft96 IS NOT NULL) AS has_spec,
                    CASE WHEN ROW_NUMBER() OVER (ORDER BY recorded_at DESC) = 1 THEN oct31 ELSE NULL END AS oct31
               FROM suara_readings
              ORDER BY recorded_at DESC
              LIMIT $1`,
            [maxRows]
          );
      return res.rows.reverse().map(r => ({
        ...r,
        device_id: cleanDeviceId(r.device_id),
        source_mode: cleanSourceMode(r.source_mode),
        recorded_at: r.recorded_at instanceof Date ? r.recorded_at.toISOString() : r.recorded_at,
        ts_ms: Math.round(Number(r.ts_ms)),
        has_spec: Boolean(r.has_spec),
        ...(Array.isArray(r.oct31) ? { oct31: r.oct31 } : {})
      }));
    }
    if (sqliteDb) {
      const rows = sqliteDb.prepare(
        `SELECT device_id, seq, ts_ms, recorded_at, laeq_db, lceq_db, lzeq_db, laf_max_db, lc_peak_db,
                l10_db, l50_db, l90_db, dom_hz, oct31, sram_free, psram_free, rssi, oled_ok, source_mode,
                (oct31 IS NOT NULL OR fft96 IS NOT NULL) AS has_spec
           FROM suara_readings
          ORDER BY ts_ms DESC
          LIMIT ?`
      ).all(maxRows * 3);
      const filtered = rows.filter(r => !devList || devList.includes(cleanDeviceId(r.device_id))).slice(0, maxRows).reverse();
      return filtered.map((r, idx) => ({
        ...r,
        device_id: cleanDeviceId(r.device_id),
        source_mode: cleanSourceMode(r.source_mode),
        oled_ok: Boolean(r.oled_ok),
        has_spec: Boolean(r.has_spec),
        oct31: (idx === filtered.length - 1 && r.oct31) ? JSON.parse(r.oct31) : undefined
      }));
    }
    const memSlice = memRows.filter(r => !devList || devList.includes(cleanDeviceId(r.device_id))).slice(-maxRows);
    return memSlice.map((r, idx) => ({
      device_id: cleanDeviceId(r.device_id), seq: r.seq, ts_ms: r.ts_ms, recorded_at: r.recorded_at,
      laeq_db: r.laeq_db, lceq_db: r.lceq_db, lzeq_db: r.lzeq_db, laf_max_db: r.laf_max_db,
      lc_peak_db: r.lc_peak_db, l10_db: r.l10_db, l50_db: r.l50_db, l90_db: r.l90_db,
      dom_hz: r.dom_hz, sram_free: r.sram_free, psram_free: r.psram_free, rssi: r.rssi,
      oled_ok: Boolean(r.oled_ok), source_mode: cleanSourceMode(r.source_mode),
      has_spec: Boolean((Array.isArray(r.oct31) && r.oct31.length) || (Array.isArray(r.fft96) && r.fft96.length)),
      ...(idx === memSlice.length - 1 && Array.isArray(r.oct31) ? { oct31: r.oct31 } : {})
    }));
  });
}

const liveSpecMem = new Map();

export async function upsertLiveSpectrum(body = {}) {
  const devId = cleanDeviceId(body.device_id || DEFAULT_DEVICE_ID);
  const rawOct = Array.isArray(body.oct31) ? body.oct31.slice(0, 31).map(v => numOrNull(v) ?? 0) : null;
  if (!rawOct || rawOct.length < 22) return false;
  const tsMs = Date.now();
  const rec = {
    device_id: devId,
    ts_ms: tsMs,
    laeq_db: numOrNull(body.laeq_db),
    lzeq_db: numOrNull(body.lzeq_db),
    dom_hz: numOrNull(body.dom_hz),
    oct31: rawOct
  };
  liveSpecMem.set(devId, rec);
  const pg = await getPg();
  if (pg) {
    await pg.query(
      `INSERT INTO suara_live_spectrum (device_id, updated_at, ts_ms, laeq_db, lzeq_db, dom_hz, oct31)
       VALUES ($1, NOW(), $2, $3, $4, $5, $6)
       ON CONFLICT (device_id) DO UPDATE SET
         updated_at = NOW(), ts_ms = EXCLUDED.ts_ms,
         laeq_db = EXCLUDED.laeq_db, lzeq_db = EXCLUDED.lzeq_db,
         dom_hz = EXCLUDED.dom_hz, oct31 = EXCLUDED.oct31`,
      [devId, tsMs, rec.laeq_db, rec.lzeq_db, rec.dom_hz, JSON.stringify(rawOct)]
    );
  }
  invalidateCachePrefixes(['latest:spec:']);
  return true;
}

// Single newest spectrum row ONLY (1.2 KB, cached 5s, returns atomic laeq/lzeq/dom_hz when from live_spectrum)
export async function queryLatestSpectrumOnly(deviceId = '') {
  const devList = deviceFilterList(deviceId);
  const cacheKey = `latest:spec:${devList ? devList[0] : 'all'}`;
  return cachedQuery(cacheKey, 5000, async () => {
    const pg = await getPg();
    if (pg) {
      const res = devList
        ? await pg.query(
            `(SELECT 0 AS prio, oct31, NULL::jsonb AS fft96, NULL::jsonb AS wave64, ts_ms AS live_ts_ms, laeq_db, lzeq_db, dom_hz
                FROM suara_live_spectrum
               WHERE oct31 IS NOT NULL AND device_id = ANY($1::text[])
                 AND updated_at >= NOW() - INTERVAL '30 seconds'
               ORDER BY updated_at DESC LIMIT 1)
             UNION ALL
             (SELECT 1 AS prio, oct31, fft96, wave64, NULL::bigint AS live_ts_ms, laeq_db, lzeq_db, dom_hz
                FROM suara_readings
               WHERE oct31 IS NOT NULL AND device_id = ANY($1::text[])
               ORDER BY recorded_at DESC LIMIT 1)
             ORDER BY prio ASC
             LIMIT 1`,
            [devList]
          )
        : await pg.query(
            `(SELECT 0 AS prio, oct31, NULL::jsonb AS fft96, NULL::jsonb AS wave64, ts_ms AS live_ts_ms, laeq_db, lzeq_db, dom_hz
                FROM suara_live_spectrum
               WHERE oct31 IS NOT NULL
                 AND updated_at >= NOW() - INTERVAL '30 seconds'
               ORDER BY updated_at DESC LIMIT 1)
             UNION ALL
             (SELECT 1 AS prio, oct31, fft96, wave64, NULL::bigint AS live_ts_ms, laeq_db, lzeq_db, dom_hz
                FROM suara_readings
               WHERE oct31 IS NOT NULL
               ORDER BY recorded_at DESC LIMIT 1)
             ORDER BY prio ASC
             LIMIT 1`
          );
      const row = res.rows[0];
      if (!row) return null;
      return {
        oct31: row.oct31 || null,
        fft96: row.fft96 || null,
        wave64: row.wave64 || null,
        ...(row.live_ts_ms != null ? {
          live_ts_ms: Number(row.live_ts_ms),
          laeq_db: row.laeq_db != null ? Number(row.laeq_db) : null,
          lzeq_db: row.lzeq_db != null ? Number(row.lzeq_db) : null,
          dom_hz: row.dom_hz != null ? Number(row.dom_hz) : null
        } : {})
      };
    }
    const nowMs = Date.now();
    for (const [k, v] of liveSpecMem.entries()) {
      if (devList && !devList.includes(k)) continue;
      if ((nowMs - v.ts_ms) < 30000 && Array.isArray(v.oct31)) {
        return { oct31: v.oct31, fft96: null, wave64: null, live_ts_ms: v.ts_ms };
      }
    }
    if (sqliteDb) {
      const r = sqliteDb.prepare(
        `SELECT oct31, fft96, wave64 FROM suara_readings WHERE oct31 IS NOT NULL ORDER BY ts_ms DESC LIMIT 1`
      ).get();
      if (!r) return null;
      return {
        oct31: r.oct31 ? JSON.parse(r.oct31) : null,
        fft96: r.fft96 ? JSON.parse(r.fft96) : null,
        wave64: r.wave64 ? JSON.parse(r.wave64) : null
      };
    }
    for (let i = memRows.length - 1; i >= 0; i--) {
      if (devList && !devList.includes(cleanDeviceId(memRows[i].device_id))) continue;
      if (Array.isArray(memRows[i].oct31) && memRows[i].oct31.length > 0) {
        return { oct31: memRows[i].oct31, fft96: memRows[i].fft96, wave64: memRows[i].wave64 };
      }
    }
    return null;
  });
}

export async function queryLatestEnrichedFast(includeSpectrum = true, deviceId = '') {
  const [recent, spec] = await Promise.all([
    queryRecentScalar(1, deviceId),
    includeSpectrum ? queryLatestSpectrumOnly(deviceId).catch(() => null) : Promise.resolve(null)
  ]);
  if (!recent || recent.length === 0) return null;
  const latest = { ...recent[recent.length - 1] };
  if (spec) {
    const hasFresherLive = Boolean(spec.live_ts_ms && spec.live_ts_ms > (latest.ts_ms || 0) && Array.isArray(spec.oct31));
    if (hasFresherLive) {
      latest.oct31 = spec.oct31;
      if (spec.laeq_db != null) latest.laeq_db = spec.laeq_db;
      if (spec.lzeq_db != null) latest.lzeq_db = spec.lzeq_db;
      if (spec.dom_hz != null) latest.dom_hz = spec.dom_hz;
      latest.live_ts_ms = spec.live_ts_ms;
    } else if (!Array.isArray(latest.oct31) || latest.oct31.length === 0) {
      latest.oct31 = spec.oct31 || null;
    }
    latest.fft96 = spec.fft96 || null;
    latest.wave64 = spec.wave64 || null;
  }
  return latest;
}

export async function queryHistoricalOctave(fromMs = 0, toMs = 0, deviceId = '', limit = 60) {
  const devList = deviceFilterList(deviceId);
  const fMs = Number.isFinite(Number(fromMs)) && Number(fromMs) > 0 ? Number(fromMs) : 0;
  const tMs = Number.isFinite(Number(toMs)) && Number(toMs) > 0 ? Number(toMs) : 0;
  const maxRows = Math.min(120, Math.max(5, Number(limit) || 60));
  const cacheKey = `octhist:${devList ? devList[0] : 'all'}:${fMs}:${tMs}:${maxRows}`;

  return cachedQuery(cacheKey, 60000, async () => {
    let rows = [];
    const pg = await getPg();
    if (pg) {
      const conds = ['oct31 IS NOT NULL'];
      const params = [];
      if (devList) {
        params.push(devList);
        conds.push(`device_id = ANY($${params.length}::text[])`);
      }
      if (fMs > 0) {
        params.push(fMs);
        conds.push(`recorded_at >= TO_TIMESTAMP($${params.length} / 1000.0)`);
      }
      if (tMs > 0) {
        params.push(tMs);
        conds.push(`recorded_at <= TO_TIMESTAMP($${params.length} / 1000.0)`);
      }
      params.push(maxRows);
      const res = await pg.query(
        `SELECT device_id, EXTRACT(EPOCH FROM recorded_at)*1000 AS ts_ms, recorded_at,
                laeq_db, lzeq_db, oct31
           FROM suara_readings
          WHERE ${conds.join(' AND ')}
          ORDER BY recorded_at DESC
          LIMIT $${params.length}`,
        params
      );
      rows = res.rows.map(r => ({
        device_id: cleanDeviceId(r.device_id),
        ts_ms: Math.round(Number(r.ts_ms)),
        recorded_at: r.recorded_at instanceof Date ? r.recorded_at.toISOString() : r.recorded_at,
        laeq_db: r.laeq_db != null ? Number(r.laeq_db) : null,
        lzeq_db: r.lzeq_db != null ? Number(r.lzeq_db) : null,
        oct31: Array.isArray(r.oct31) ? r.oct31.map(Number) : null
      })).filter(r => Array.isArray(r.oct31) && r.oct31.length >= 22);
    } else if (sqliteDb) {
      const conds = ['oct31 IS NOT NULL'];
      const params = [];
      if (fMs > 0) { conds.push('ts_ms >= ?'); params.push(fMs); }
      if (tMs > 0) { conds.push('ts_ms <= ?'); params.push(tMs); }
      params.push(maxRows * 2);
      const raw = sqliteDb.prepare(
        `SELECT device_id, ts_ms, recorded_at, laeq_db, lzeq_db, oct31
           FROM suara_readings
          WHERE ${conds.join(' AND ')}
          ORDER BY ts_ms DESC
          LIMIT ?`
      ).all(...params);
      rows = raw
        .filter(r => !devList || devList.includes(cleanDeviceId(r.device_id)))
        .slice(0, maxRows)
        .map(r => ({
          device_id: cleanDeviceId(r.device_id),
          ts_ms: Number(r.ts_ms),
          recorded_at: r.recorded_at,
          laeq_db: r.laeq_db != null ? Number(r.laeq_db) : null,
          lzeq_db: r.lzeq_db != null ? Number(r.lzeq_db) : null,
          oct31: r.oct31 ? JSON.parse(r.oct31).map(Number) : null
        })).filter(r => Array.isArray(r.oct31) && r.oct31.length >= 22);
    } else {
      rows = memRows
        .filter(r => Array.isArray(r.oct31) && r.oct31.length >= 22)
        .filter(r => !devList || devList.includes(cleanDeviceId(r.device_id)))
        .filter(r => (!fMs || r.ts_ms >= fMs) && (!tMs || r.ts_ms <= tMs))
        .slice(-maxRows)
        .reverse()
        .map(r => ({
          device_id: cleanDeviceId(r.device_id),
          ts_ms: Number(r.ts_ms),
          recorded_at: r.recorded_at,
          laeq_db: r.laeq_db != null ? Number(r.laeq_db) : null,
          lzeq_db: r.lzeq_db != null ? Number(r.lzeq_db) : null,
          oct31: r.oct31.map(Number)
        }));
    }

    const avgBands = list => {
      if (!list.length) return null;
      const bandLen = list[0].oct31.length;
      return Array.from({ length: bandLen }, (_, i) => {
        let eSum = 0, cnt = 0;
        for (const r of list) {
          const v = Number(r.oct31[i]);
          if (Number.isFinite(v) && v > 0) { eSum += Math.pow(10, v / 10); cnt++; }
        }
        return cnt > 0 ? Number((10 * Math.log10(eSum / cnt)).toFixed(2)) : 0;
      });
    };
    const avg_oct31 = avgBands(rows);
    const by_device = {};
    if (!devList && rows.length > 0) {
      const grouped = new Map();
      for (const r of rows) {
        const id = cleanDeviceId(r.device_id);
        if (!grouped.has(id)) grouped.set(id, []);
        grouped.get(id).push(r);
      }
      for (const [id, list] of grouped.entries()) {
        by_device[id] = { count: list.length, avg_oct31: avgBands(list) };
      }
    }
    return { count: rows.length, avg_oct31, by_device, records: rows };
  });
}

// Simultaneous latest 1/3-octave spectra for ALL nodes (1 SQL query, cached 5s)
export async function queryMultiNodeSpectra() {
  return cachedQuery('latest:spec:multi', 5000, async () => {
    const out = {};
    const pg = await getPg();
    if (pg) {
      const res = await pg.query(`
        SELECT DISTINCT ON (norm_id)
          norm_id AS device_id, prio, oct31, ts_ms, laeq_db, lzeq_db, dom_hz
        FROM (
          (SELECT
            CASE WHEN device_id = 'suara-esp32s3-01' THEN 'sonometri-esp32s3-01' ELSE device_id END AS norm_id,
            0 AS prio, oct31, ts_ms, laeq_db, lzeq_db, dom_hz, updated_at AS sort_at
          FROM suara_live_spectrum
          WHERE oct31 IS NOT NULL AND updated_at >= NOW() - INTERVAL '30 seconds')
          UNION ALL
          (SELECT DISTINCT ON (CASE WHEN device_id = 'suara-esp32s3-01' THEN 'sonometri-esp32s3-01' ELSE device_id END)
            CASE WHEN device_id = 'suara-esp32s3-01' THEN 'sonometri-esp32s3-01' ELSE device_id END AS norm_id,
            1 AS prio, oct31, (EXTRACT(EPOCH FROM recorded_at)*1000)::bigint AS ts_ms, laeq_db, lzeq_db, dom_hz, recorded_at AS sort_at
          FROM suara_readings
          WHERE oct31 IS NOT NULL
          ORDER BY CASE WHEN device_id = 'suara-esp32s3-01' THEN 'sonometri-esp32s3-01' ELSE device_id END, recorded_at DESC)
        ) sub
        ORDER BY norm_id, prio ASC, sort_at DESC
      `);
      for (const r of res.rows) {
        const id = cleanDeviceId(r.device_id);
        if (Array.isArray(r.oct31) && r.oct31.length >= 22) {
          out[id] = {
            device_id: id,
            ts_ms: Number(r.ts_ms),
            laeq_db: r.laeq_db != null ? Number(r.laeq_db) : null,
            lzeq_db: r.lzeq_db != null ? Number(r.lzeq_db) : null,
            dom_hz: r.dom_hz != null ? Number(r.dom_hz) : null,
            oct31: r.oct31.map(Number),
            live: Number(r.prio) === 0
          };
        }
      }
      return out;
    }
    const nowMs = Date.now();
    for (const [k, v] of liveSpecMem.entries()) {
      const id = cleanDeviceId(k);
      if ((nowMs - v.ts_ms) < 30000 && Array.isArray(v.oct31)) {
        out[id] = { device_id: id, ts_ms: v.ts_ms, laeq_db: v.laeq_db, lzeq_db: v.lzeq_db, dom_hz: v.dom_hz, oct31: v.oct31.map(Number), live: true };
      }
    }
    if (sqliteDb) {
      const rows = sqliteDb.prepare(
        `SELECT device_id, ts_ms, laeq_db, lzeq_db, dom_hz, oct31 FROM suara_readings WHERE oct31 IS NOT NULL ORDER BY ts_ms DESC LIMIT 200`
      ).all();
      for (const r of rows) {
        const id = cleanDeviceId(r.device_id);
        if (out[id]) continue;
        try {
          const parsed = JSON.parse(r.oct31);
          if (Array.isArray(parsed) && parsed.length >= 22) {
            out[id] = { device_id: id, ts_ms: Number(r.ts_ms), laeq_db: numOrNull(r.laeq_db), lzeq_db: numOrNull(r.lzeq_db), dom_hz: numOrNull(r.dom_hz), oct31: parsed.map(Number), live: false };
          }
        } catch {}
      }
      return out;
    }
    for (let i = memRows.length - 1; i >= 0; i--) {
      const r = memRows[i];
      const id = cleanDeviceId(r.device_id);
      if (!out[id] && Array.isArray(r.oct31) && r.oct31.length >= 22) {
        out[id] = { device_id: id, ts_ms: Number(r.ts_ms), laeq_db: numOrNull(r.laeq_db), lzeq_db: numOrNull(r.lzeq_db), dom_hz: numOrNull(r.dom_hz), oct31: r.oct31.map(Number), live: false };
      }
    }
    return out;
  });
}

// Simultaneous per-node bucketed time-series for Compare Mode (1 SQL query, cached 45-180s)
export async function queryMultiNodeTimeSeries(rangeKey = '24h', fromMs = 0, toMs = 0) {
  const cfg = {
    '1h':  { spanMs: 3600e3,             bucketSec: 10,   ttlMs: 45000 },
    '6h':  { spanMs: 6 * 3600e3,         bucketSec: 60,   ttlMs: 60000 },
    '24h': { spanMs: 24 * 3600e3,        bucketSec: 240,  ttlMs: 60000 },
    '7d':  { spanMs: 7 * 24 * 3600e3,    bucketSec: 1800, ttlMs: 180000 },
    '31d': { spanMs: 31 * 24 * 3600e3,   bucketSec: 7200, ttlMs: 180000 },
    'all': { spanMs: null,               bucketSec: 3600, ttlMs: 180000 }
  };
  const isCustom = rangeKey === 'custom' && Number(fromMs) > 0 && Number(toMs) > Number(fromMs);
  const keyNorm = isCustom ? 'custom' : ((rangeKey in cfg) ? rangeKey : '24h');
  const spanMs = isCustom ? (Number(toMs) - Number(fromMs)) : cfg[keyNorm].spanMs;
  const bucketSec = isCustom
    ? (spanMs <= 2 * 3600e3 ? 60 : (spanMs <= 12 * 3600e3 ? 60 : (spanMs <= 48 * 3600e3 ? 240 : (spanMs <= 10 * 24 * 3600e3 ? 1800 : 3600))))
    : cfg[keyNorm].bucketSec;
  const ttlMs = isCustom ? 15000 : cfg[keyNorm].ttlMs;
  const cacheKey = isCustom
    ? `series:multi:custom:${Math.floor(Number(fromMs) / 60000)}:${Math.floor(Number(toMs) / 60000)}`
    : `series:multi:${keyNorm}`;

  return cachedQuery(cacheKey, ttlMs, async () => {
    const sinceMs = isCustom ? Number(fromMs) : (spanMs ? (Date.now() - spanMs) : 0);
    const untilMs = isCustom ? Number(toMs) : 0;
    const byDev = {};
    const pg = await getPg();
    if (pg) {
      const conds = ['laeq_db > 0', 'recorded_at >= TO_TIMESTAMP($1 / 1000.0)'];
      const params = [sinceMs, bucketSec];
      if (untilMs > 0) {
        params.push(untilMs);
        conds.push(`recorded_at <= TO_TIMESTAMP($${params.length} / 1000.0)`);
      }
      const res = await pg.query(
        `SELECT
           CASE WHEN device_id = 'suara-esp32s3-01' THEN 'sonometri-esp32s3-01' ELSE device_id END AS norm_id,
           (FLOOR(EXTRACT(EPOCH FROM recorded_at) / $2) * $2)::bigint * 1000 AS ts_ms,
           COUNT(*)::int AS cnt,
           ROUND((10 * LOG(AVG(POWER(10.0, laeq_db / 10.0))))::numeric, 2) AS laeq_db,
           ROUND((10 * LOG(AVG(POWER(10.0, COALESCE(lzeq_db, laeq_db) / 10.0))))::numeric, 2) AS lzeq_db,
           ROUND(MIN(laeq_db)::numeric, 1) AS min_laeq,
           ROUND(MAX(laeq_db)::numeric, 1) AS max_laeq,
           ROUND(AVG(dom_hz)::numeric, 1) AS dom_hz
         FROM suara_readings
         WHERE ${conds.join(' AND ')}
         GROUP BY 1, 2
         ORDER BY 2 DESC
         LIMIT 1800`,
        params
      );
      for (const r of res.rows.reverse()) {
        const id = cleanDeviceId(r.norm_id);
        if (!byDev[id]) byDev[id] = [];
        byDev[id].push({
          device_id: id,
          ts_ms: Number(r.ts_ms),
          recorded_at: new Date(Number(r.ts_ms)).toISOString(),
          cnt: Number(r.cnt || 1),
          laeq_db: Number(r.laeq_db),
          lzeq_db: r.lzeq_db != null ? Number(r.lzeq_db) : null,
          min_laeq: r.min_laeq != null ? Number(r.min_laeq) : null,
          max_laeq: r.max_laeq != null ? Number(r.max_laeq) : null,
          dom_hz: r.dom_hz != null ? Number(r.dom_hz) : null
        });
      }
      for (const id of Object.keys(byDev)) {
        if (byDev[id].length > 500) byDev[id] = byDev[id].slice(-500);
      }
      return byDev;
    }

    const baseRows = await queryReadings(isCustom ? 'all' : keyNorm, 4000, '');
    const filtered = isCustom ? baseRows.filter(r => r.ts_ms >= sinceMs && r.ts_ms <= untilMs) : baseRows;
    for (const r of filtered) {
      const id = cleanDeviceId(r.device_id);
      if (!byDev[id]) byDev[id] = [];
      byDev[id].push({
        device_id: id,
        ts_ms: Number(r.ts_ms),
        recorded_at: r.recorded_at,
        cnt: 1,
        laeq_db: Number(r.laeq_db),
        lzeq_db: r.lzeq_db != null ? Number(r.lzeq_db) : null,
        min_laeq: Number(r.laeq_db),
        max_laeq: Number(r.laeq_db),
        dom_hz: r.dom_hz != null ? Number(r.dom_hz) : null
      });
    }
    for (const id of Object.keys(byDev)) {
      if (byDev[id].length > 500) byDev[id] = byDev[id].slice(-500);
    }
    return byDev;
  });
}

// Simultaneous per-node 24-hour diurnal profiles for Compare Mode (1 SQL query, cached 60s)
export async function queryMultiNodeDiurnal(selectedDate = '', tzParam = 'WIB') {
  const tz = resolveTz(tzParam);
  const dateKey = String(selectedDate || 'all');
  return cachedQuery(`diurnal:multi:${tz.code}:${dateKey}`, 60000, async () => {
    const out = {};
    const ensureDev = id => {
      if (!out[id]) {
        out[id] = {
          hourly: Array(24).fill(null),
          hourly_lzeq: Array(24).fill(null),
          hourly_counts: Array(24).fill(0),
          hourly_valid_mins: Array(24).fill(0)
        };
      }
      return out[id];
    };
    const pg = await getPg();
    if (pg) {
      const isAll = dateKey === 'all' || !/^\d{4}-\d{2}-\d{2}$/.test(dateKey);
      const res = isAll
        ? await pg.query(
            `SELECT
               CASE WHEN device_id = 'suara-esp32s3-01' THEN 'sonometri-esp32s3-01' ELSE device_id END AS norm_id,
               EXTRACT(HOUR FROM recorded_at AT TIME ZONE $1)::int AS hr,
               COUNT(*)::bigint AS cnt,
               COUNT(DISTINCT EXTRACT(MINUTE FROM recorded_at AT TIME ZONE $1))::int AS valid_mins,
               ROUND((10 * LOG(AVG(POWER(10.0, laeq_db / 10.0))))::numeric, 1) AS laeq_avg,
               ROUND((10 * LOG(AVG(POWER(10.0, lzeq_db / 10.0)) FILTER (WHERE lzeq_db > 0)))::numeric, 1) AS lzeq_avg
             FROM suara_readings
             WHERE laeq_db > 0
             GROUP BY 1, 2
             ORDER BY 1, 2`,
            [tz.iana]
          )
        : await pg.query(
            `SELECT
               CASE WHEN device_id = 'suara-esp32s3-01' THEN 'sonometri-esp32s3-01' ELSE device_id END AS norm_id,
               EXTRACT(HOUR FROM recorded_at AT TIME ZONE $1)::int AS hr,
               COUNT(*)::bigint AS cnt,
               COUNT(DISTINCT EXTRACT(MINUTE FROM recorded_at AT TIME ZONE $1))::int AS valid_mins,
               ROUND((10 * LOG(AVG(POWER(10.0, laeq_db / 10.0))))::numeric, 1) AS laeq_avg,
               ROUND((10 * LOG(AVG(POWER(10.0, lzeq_db / 10.0)) FILTER (WHERE lzeq_db > 0)))::numeric, 1) AS lzeq_avg
             FROM suara_readings
             WHERE laeq_db > 0
               AND TO_CHAR(recorded_at AT TIME ZONE $1, 'YYYY-MM-DD') = $2
             GROUP BY 1, 2
             ORDER BY 1, 2`,
            [tz.iana, dateKey]
          );
      for (const r of res.rows) {
        const id = cleanDeviceId(r.norm_id);
        const h = Number(r.hr);
        if (h >= 0 && h < 24) {
          const d = ensureDev(id);
          d.hourly[h] = Number(r.laeq_avg);
          d.hourly_lzeq[h] = r.lzeq_avg != null ? Number(r.lzeq_avg) : null;
          d.hourly_counts[h] = Number(r.cnt || 0);
          d.hourly_valid_mins[h] = Math.min(60, Number(r.valid_mins || 0));
        }
      }
      return out;
    }

    const rows = sqliteDb
      ? sqliteDb.prepare(`SELECT device_id, ts_ms, laeq_db, lzeq_db FROM suara_readings WHERE laeq_db > 0 ORDER BY ts_ms DESC LIMIT 200000`).all()
      : memRows;
    const isAll = dateKey === 'all' || !/^\d{4}-\d{2}-\d{2}$/.test(dateKey);
    const acc = new Map();
    for (const r of rows) {
      const v = Number(r.laeq_db);
      if (!Number.isFinite(v) || v <= 0) continue;
      const localMs = Number(r.ts_ms) + tz.offsetMin * 60000;
      const dt = new Date(localMs);
      if (!isAll && dt.toISOString().slice(0, 10) !== dateKey) continue;
      const hr = dt.getUTCHours();
      const id = cleanDeviceId(r.device_id);
      if (!acc.has(id)) acc.set(id, { eA: Array(24).fill(0), cA: Array(24).fill(0), eZ: Array(24).fill(0), cZ: Array(24).fill(0) });
      const b = acc.get(id);
      b.eA[hr] += Math.pow(10, v / 10); b.cA[hr]++;
      const vz = Number(r.lzeq_db);
      if (Number.isFinite(vz) && vz > 0) { b.eZ[hr] += Math.pow(10, vz / 10); b.cZ[hr]++; }
    }
    for (const [id, b] of acc.entries()) {
      const d = ensureDev(id);
      for (let h = 0; h < 24; h++) {
        d.hourly[h] = b.cA[h] > 0 ? Number((10 * Math.log10(b.eA[h] / b.cA[h])).toFixed(1)) : null;
        d.hourly_lzeq[h] = b.cZ[h] > 0 ? Number((10 * Math.log10(b.eZ[h] / b.cZ[h])).toFixed(1)) : null;
        d.hourly_counts[h] = b.cA[h];
        d.hourly_valid_mins[h] = Math.min(60, b.cA[h]);
      }
    }
    return out;
  });
}

// Per-node locations map for Compare Mode (reuses cached 30s loc:<id> entries)
export async function queryMultiNodeLocations(deviceIds = ['sonometri-esp32s3-01', 'sonometri-rpi4-01', 'sonometri-esp32s3-03']) {
  const ids = [...new Set(deviceIds.map(cleanDeviceId))];
  const locs = await Promise.all(ids.map(id => getLatestLocationFull(id).catch(() => null)));
  const out = {};
  ids.forEach((id, idx) => { if (locs[idx]) out[id] = locs[idx]; });
  return out;
}

export async function queryTimeSeriesBucketed(rangeKey = '24h', deviceId = '', fromMs = 0, toMs = 0) {
  const cfg = {
    '1h':  { spanMs: 3600e3,             bucketSec: 10,   ttlMs: 45000 },
    '6h':  { spanMs: 6 * 3600e3,         bucketSec: 60,   ttlMs: 60000 },
    '24h': { spanMs: 24 * 3600e3,        bucketSec: 240,  ttlMs: 60000 },
    '7d':  { spanMs: 7 * 24 * 3600e3,    bucketSec: 1800, ttlMs: 180000 },
    '31d': { spanMs: 31 * 24 * 3600e3,   bucketSec: 7200, ttlMs: 180000 },
    'all': { spanMs: null,               bucketSec: 3600, ttlMs: 180000 }
  };
  const isCustom = rangeKey === 'custom' && Number(fromMs) > 0 && Number(toMs) > Number(fromMs);
  const keyNorm = isCustom ? 'custom' : ((rangeKey in cfg) ? rangeKey : '24h');
  let spanMs = isCustom ? (Number(toMs) - Number(fromMs)) : cfg[keyNorm].spanMs;
  let bucketSec = isCustom
    ? (spanMs <= 2 * 3600e3 ? 60 : (spanMs <= 12 * 3600e3 ? 60 : (spanMs <= 48 * 3600e3 ? 240 : (spanMs <= 10 * 24 * 3600e3 ? 1800 : 3600))))
    : cfg[keyNorm].bucketSec;
  const ttlMs = isCustom ? 15000 : cfg[keyNorm].ttlMs;
  const devList = deviceFilterList(deviceId);
  const cacheKey = isCustom
    ? `series:${devList ? devList[0] : 'all'}:custom:${Math.floor(Number(fromMs) / 60000)}:${Math.floor(Number(toMs) / 60000)}`
    : `series:${devList ? devList[0] : 'all'}:${keyNorm}`;

  return cachedQuery(cacheKey, ttlMs, async () => {
    const sinceMs = isCustom ? Number(fromMs) : (spanMs ? (Date.now() - spanMs) : 0);
    const untilMs = isCustom ? Number(toMs) : 0;
    const pg = await getPg();
    if (pg) {
      const conds = ['laeq_db > 0', 'recorded_at >= TO_TIMESTAMP($1 / 1000.0)'];
      const params = [sinceMs, bucketSec];
      if (untilMs > 0) {
        params.push(untilMs);
        conds.push(`recorded_at <= TO_TIMESTAMP($${params.length} / 1000.0)`);
      }
      if (devList) {
        params.push(devList);
        conds.push(`device_id = ANY($${params.length}::text[])`);
      }
      const res = await pg.query(
        `SELECT
           (FLOOR(EXTRACT(EPOCH FROM recorded_at) / $2) * $2)::bigint * 1000 AS ts_ms,
           COUNT(*)::int AS cnt,
           ROUND((10 * LOG(AVG(POWER(10.0, laeq_db / 10.0))))::numeric, 2) AS laeq_db,
           ROUND((10 * LOG(AVG(POWER(10.0, COALESCE(lceq_db, laeq_db) / 10.0))))::numeric, 2) AS lceq_db,
           ROUND((10 * LOG(AVG(POWER(10.0, COALESCE(lzeq_db, laeq_db) / 10.0))))::numeric, 2) AS lzeq_db,
           ROUND(MIN(laeq_db)::numeric, 1) AS min_laeq,
           ROUND(MAX(laeq_db)::numeric, 1) AS max_laeq,
           ROUND(AVG(dom_hz)::numeric, 1) AS dom_hz,
           MAX(source_mode) AS source_mode
         FROM suara_readings
         WHERE ${conds.join(' AND ')}
         GROUP BY 1
         ORDER BY 1 ASC
         LIMIT 600`,
        params
      );
      return res.rows.map(r => ({
        ts_ms: Number(r.ts_ms),
        recorded_at: new Date(Number(r.ts_ms)).toISOString(),
        cnt: Number(r.cnt || 1),
        laeq_db: Number(r.laeq_db),
        lceq_db: r.lceq_db != null ? Number(r.lceq_db) : null,
        lzeq_db: r.lzeq_db != null ? Number(r.lzeq_db) : null,
        min_laeq: r.min_laeq != null ? Number(r.min_laeq) : null,
        max_laeq: r.max_laeq != null ? Number(r.max_laeq) : null,
        dom_hz: r.dom_hz != null ? Number(r.dom_hz) : null,
        source_mode: cleanSourceMode(r.source_mode)
      }));
    }

    const baseRows = await queryReadings(isCustom ? 'all' : keyNorm, 2000, deviceId);
    return isCustom ? baseRows.filter(r => r.ts_ms >= sinceMs && r.ts_ms <= untilMs).slice(-600) : baseRows.slice(-600);
  });
}

export async function queryDiurnalProfile(dateParam = '', tzParam = 'WIB', deviceId = '') {
  const tz = resolveTz(tzParam);
  const devList = deviceFilterList(deviceId);
  const cacheKey = `diurnal:${devList ? devList[0] : 'all'}:${tz.code}:${String(dateParam || 'latest')}`;
  return cachedQuery(cacheKey, 60000, () => queryDiurnalProfileUncached(dateParam, tz, devList));
}

async function queryDiurnalProfileUncached(dateParam, tz, devList = null) {
  const wantAll = String(dateParam || '').toLowerCase() === 'all';
  const validDate = /^\d{4}-\d{2}-\d{2}$/.test(String(dateParam || '')) ? String(dateParam) : '';

  const emptyOut = {
    tz_code: tz.code,
    tz_name: tz.iana,
    offset_min: tz.offsetMin,
    selected_date: validDate || 'all',
    hours_recorded: 0,
    total_samples: 0,
    laeq_day: null,
    complete_24h: false,
    hourly: Array(24).fill(null),
    hourly_lzeq: Array(24).fill(null),
    hourly_dom_hz: Array(24).fill(null),
    hourly_counts: Array(24).fill(0),
    hourly_valid_mins: Array(24).fill(0),
    hourly_complete: Array(24).fill(false),
    hourly_min: Array(24).fill(null),
    hourly_max: Array(24).fill(null),
    available_dates: []
  };

  const pg = await getPg();
  if (pg) {
    const datesRes = devList
      ? await pg.query(
          `SELECT
             TO_CHAR(recorded_at AT TIME ZONE $1, 'YYYY-MM-DD') AS day,
             COUNT(*)::bigint AS total_rows,
             COUNT(DISTINCT EXTRACT(HOUR FROM recorded_at AT TIME ZONE $1))::int AS hours_recorded,
             ROUND((10 * LOG(AVG(POWER(10.0, laeq_db / 10.0))))::numeric, 1) AS laeq_avg
           FROM suara_readings
           WHERE laeq_db > 0 AND device_id = ANY($2::text[])
           GROUP BY 1
           ORDER BY 1 DESC
           LIMIT 62`,
          [tz.iana, devList]
        )
      : await pg.query(
          `SELECT
             TO_CHAR(recorded_at AT TIME ZONE $1, 'YYYY-MM-DD') AS day,
             COUNT(*)::bigint AS total_rows,
             COUNT(DISTINCT EXTRACT(HOUR FROM recorded_at AT TIME ZONE $1))::int AS hours_recorded,
             ROUND((10 * LOG(AVG(POWER(10.0, laeq_db / 10.0))))::numeric, 1) AS laeq_avg
           FROM suara_readings
           WHERE laeq_db > 0
           GROUP BY 1
           ORDER BY 1 DESC
           LIMIT 62`,
          [tz.iana]
        );
    const available_dates = datesRes.rows.map(r => ({
      date: String(r.day),
      total_rows: Number(r.total_rows || 0),
      hours_recorded: Number(r.hours_recorded || 0),
      laeq_avg: r.laeq_avg != null ? Number(r.laeq_avg) : null
    }));
    if (available_dates.length === 0) return emptyOut;

    const selectedDate = wantAll
      ? 'all'
      : (validDate && available_dates.some(d => d.date === validDate) ? validDate : available_dates[0].date);

    let hrRes;
    if (selectedDate === 'all') {
      hrRes = devList
        ? await pg.query(
            `SELECT
               EXTRACT(HOUR FROM recorded_at AT TIME ZONE $1)::int AS hr,
               COUNT(*)::bigint AS cnt,
               COUNT(DISTINCT EXTRACT(MINUTE FROM recorded_at AT TIME ZONE $1))::int AS valid_mins,
               ROUND((10 * LOG(AVG(POWER(10.0, laeq_db / 10.0))))::numeric, 1) AS laeq_avg,
               ROUND((10 * LOG(AVG(POWER(10.0, lzeq_db / 10.0)) FILTER (WHERE lzeq_db > 0)))::numeric, 1) AS lzeq_avg,
               ROUND((AVG(dom_hz) FILTER (WHERE dom_hz > 0 AND dom_hz <= 20000))::numeric, 1) AS dom_avg,
               ROUND(MIN(laeq_db)::numeric, 1) AS min_db,
               ROUND(MAX(laeq_db)::numeric, 1) AS max_db
             FROM suara_readings
             WHERE laeq_db > 0 AND device_id = ANY($2::text[])
             GROUP BY 1
             ORDER BY 1`,
            [tz.iana, devList]
          )
        : await pg.query(
            `SELECT
               EXTRACT(HOUR FROM recorded_at AT TIME ZONE $1)::int AS hr,
               COUNT(*)::bigint AS cnt,
               COUNT(DISTINCT EXTRACT(MINUTE FROM recorded_at AT TIME ZONE $1))::int AS valid_mins,
               ROUND((10 * LOG(AVG(POWER(10.0, laeq_db / 10.0))))::numeric, 1) AS laeq_avg,
               ROUND((10 * LOG(AVG(POWER(10.0, lzeq_db / 10.0)) FILTER (WHERE lzeq_db > 0)))::numeric, 1) AS lzeq_avg,
               ROUND((AVG(dom_hz) FILTER (WHERE dom_hz > 0 AND dom_hz <= 20000))::numeric, 1) AS dom_avg,
               ROUND(MIN(laeq_db)::numeric, 1) AS min_db,
               ROUND(MAX(laeq_db)::numeric, 1) AS max_db
             FROM suara_readings
             WHERE laeq_db > 0
             GROUP BY 1
             ORDER BY 1`,
            [tz.iana]
          );
    } else {
      hrRes = devList
        ? await pg.query(
            `SELECT
               EXTRACT(HOUR FROM recorded_at AT TIME ZONE $1)::int AS hr,
               COUNT(*)::bigint AS cnt,
               COUNT(DISTINCT EXTRACT(MINUTE FROM recorded_at AT TIME ZONE $1))::int AS valid_mins,
               ROUND((10 * LOG(AVG(POWER(10.0, laeq_db / 10.0))))::numeric, 1) AS laeq_avg,
               ROUND((10 * LOG(AVG(POWER(10.0, lzeq_db / 10.0)) FILTER (WHERE lzeq_db > 0)))::numeric, 1) AS lzeq_avg,
               ROUND((AVG(dom_hz) FILTER (WHERE dom_hz > 0 AND dom_hz <= 20000))::numeric, 1) AS dom_avg,
               ROUND(MIN(laeq_db)::numeric, 1) AS min_db,
               ROUND(MAX(laeq_db)::numeric, 1) AS max_db
             FROM suara_readings
             WHERE laeq_db > 0
               AND TO_CHAR(recorded_at AT TIME ZONE $1, 'YYYY-MM-DD') = $2
               AND device_id = ANY($3::text[])
             GROUP BY 1
             ORDER BY 1`,
            [tz.iana, selectedDate, devList]
          )
        : await pg.query(
            `SELECT
               EXTRACT(HOUR FROM recorded_at AT TIME ZONE $1)::int AS hr,
               COUNT(*)::bigint AS cnt,
               COUNT(DISTINCT EXTRACT(MINUTE FROM recorded_at AT TIME ZONE $1))::int AS valid_mins,
               ROUND((10 * LOG(AVG(POWER(10.0, laeq_db / 10.0))))::numeric, 1) AS laeq_avg,
               ROUND((10 * LOG(AVG(POWER(10.0, lzeq_db / 10.0)) FILTER (WHERE lzeq_db > 0)))::numeric, 1) AS lzeq_avg,
               ROUND((AVG(dom_hz) FILTER (WHERE dom_hz > 0 AND dom_hz <= 20000))::numeric, 1) AS dom_avg,
               ROUND(MIN(laeq_db)::numeric, 1) AS min_db,
               ROUND(MAX(laeq_db)::numeric, 1) AS max_db
             FROM suara_readings
             WHERE laeq_db > 0
               AND TO_CHAR(recorded_at AT TIME ZONE $1, 'YYYY-MM-DD') = $2
             GROUP BY 1
             ORDER BY 1`,
            [tz.iana, selectedDate]
          );
    }

    const hourly = Array(24).fill(null);
    const hourly_lzeq = Array(24).fill(null);
    const hourly_dom_hz = Array(24).fill(null);
    const hourly_counts = Array(24).fill(0);
    const hourly_valid_mins = Array(24).fill(0);
    const hourly_complete = Array(24).fill(false);
    const hourly_min = Array(24).fill(null);
    const hourly_max = Array(24).fill(null);
    let hoursRecorded = 0, totalSamples = 0, eWeighted = 0;

    for (const r of hrRes.rows) {
      const h = Number(r.hr);
      if (h >= 0 && h < 24) {
        const val = Number(r.laeq_avg);
        const cnt = Number(r.cnt || 0);
        const validMins = Math.min(60, Number(r.valid_mins || 0));
        hourly[h] = val;
        hourly_lzeq[h] = r.lzeq_avg != null ? Number(r.lzeq_avg) : null;
        hourly_dom_hz[h] = r.dom_avg != null ? Number(r.dom_avg) : null;
        hourly_counts[h] = cnt;
        hourly_valid_mins[h] = validMins;
        hourly_complete[h] = validMins >= 60;
        hourly_min[h] = r.min_db != null ? Number(r.min_db) : null;
        hourly_max[h] = r.max_db != null ? Number(r.max_db) : null;
        if (cnt > 0) {
          hoursRecorded++;
          totalSamples += cnt;
          eWeighted += cnt * Math.pow(10, val / 10);
        }
      }
    }
    const laeqDay = totalSamples > 0 ? Number((10 * Math.log10(eWeighted / totalSamples)).toFixed(1)) : null;
    return {
      tz_code: tz.code,
      tz_name: tz.iana,
      offset_min: tz.offsetMin,
      selected_date: selectedDate,
      hours_recorded: hoursRecorded,
      total_samples: totalSamples,
      laeq_day: laeqDay,
      complete_24h: hoursRecorded >= 24,
      hourly,
      hourly_lzeq,
      hourly_dom_hz,
      hourly_counts,
      hourly_valid_mins,
      hourly_complete,
      hourly_min,
      hourly_max,
      available_dates
    };
  }

  // Fallback for local SQLite or memory
  const rows = sqliteDb
    ? sqliteDb.prepare(`SELECT ts_ms, laeq_db, lzeq_db, dom_hz FROM suara_readings WHERE laeq_db > 0 ORDER BY ts_ms DESC LIMIT 200000`).all()
    : memRows;

  const byDay = new Map();
  for (const r of rows) {
    const v = Number(r.laeq_db);
    if (!Number.isFinite(v) || v <= 0) continue;
    const vz = Number(r.lzeq_db);
    const vd = Number(r.dom_hz);
    const localMs = Number(r.ts_ms) + tz.offsetMin * 60000;
    const d = new Date(localMs);
    const dayStr = d.toISOString().slice(0, 10);
    const hr = d.getUTCHours();
    if (!byDay.has(dayStr)) {
      byDay.set(dayStr, {
        eSum: 0, cnt: 0,
        hE: Array(24).fill(0), hC: Array(24).fill(0),
        hEZ: Array(24).fill(0), hCZ: Array(24).fill(0),
        hDomS: Array(24).fill(0), hDomC: Array(24).fill(0),
        hMin: Array(24).fill(999), hMax: Array(24).fill(-999)
      });
    }
    const b = byDay.get(dayStr);
    const e = Math.pow(10, v / 10);
    b.eSum += e; b.cnt++;
    b.hE[hr] += e; b.hC[hr]++;
    if (Number.isFinite(vz) && vz > 0) { b.hEZ[hr] += Math.pow(10, vz / 10); b.hCZ[hr]++; }
    if (Number.isFinite(vd) && vd > 0 && vd <= 20000) { b.hDomS[hr] += vd; b.hDomC[hr]++; }
    if (v < b.hMin[hr]) b.hMin[hr] = v;
    if (v > b.hMax[hr]) b.hMax[hr] = v;
  }

  const available_dates = Array.from(byDay.entries())
    .sort((a, b) => b[0].localeCompare(a[0]))
    .slice(0, 62)
    .map(([date, b]) => ({
      date,
      total_rows: b.cnt,
      hours_recorded: b.hC.filter(c => c > 0).length,
      laeq_avg: b.cnt > 0 ? Number((10 * Math.log10(b.eSum / b.cnt)).toFixed(1)) : null
    }));
  if (available_dates.length === 0) return emptyOut;

  const selectedDate = wantAll
    ? 'all'
    : (validDate && byDay.has(validDate) ? validDate : available_dates[0].date);

  const hE = Array(24).fill(0), hC = Array(24).fill(0);
  const hEZ = Array(24).fill(0), hCZ = Array(24).fill(0);
  const hDomS = Array(24).fill(0), hDomC = Array(24).fill(0);
  const hMin = Array(24).fill(999), hMax = Array(24).fill(-999);
  const pickDays = selectedDate === 'all' ? Array.from(byDay.values()) : [byDay.get(selectedDate)];
  for (const b of pickDays) {
    if (!b) continue;
    for (let h = 0; h < 24; h++) {
      hE[h] += b.hE[h]; hC[h] += b.hC[h];
      hEZ[h] += b.hEZ[h]; hCZ[h] += b.hCZ[h];
      hDomS[h] += b.hDomS[h]; hDomC[h] += b.hDomC[h];
      if (b.hC[h] > 0) {
        if (b.hMin[h] < hMin[h]) hMin[h] = b.hMin[h];
        if (b.hMax[h] > hMax[h]) hMax[h] = b.hMax[h];
      }
    }
  }
  const hourly = hC.map((c, h) => c > 0 ? Number((10 * Math.log10(hE[h] / c)).toFixed(1)) : null);
  const hourly_lzeq = hCZ.map((c, h) => c > 0 ? Number((10 * Math.log10(hEZ[h] / c)).toFixed(1)) : null);
  const hourly_dom_hz = hDomC.map((c, h) => c > 0 ? Number((hDomS[h] / c).toFixed(1)) : null);
  const totalSamples = hC.reduce((a, b) => a + b, 0);
  const eTot = hE.reduce((a, b) => a + b, 0);
  const hoursRecorded = hC.filter(c => c > 0).length;
  return {
    tz_code: tz.code,
    tz_name: tz.iana,
    offset_min: tz.offsetMin,
    selected_date: selectedDate,
    hours_recorded: hoursRecorded,
    total_samples: totalSamples,
    laeq_day: totalSamples > 0 ? Number((10 * Math.log10(eTot / totalSamples)).toFixed(1)) : null,
    complete_24h: hoursRecorded >= 24,
    hourly,
    hourly_lzeq,
    hourly_dom_hz,
    hourly_counts: hC,
    hourly_valid_mins: hC.map(c => Math.min(60, c)),
    hourly_complete: hC.map(c => c >= 60),
    hourly_min: hC.map((c, h) => c > 0 ? Number(hMin[h].toFixed(1)) : null),
    hourly_max: hC.map((c, h) => c > 0 ? Number(hMax[h].toFixed(1)) : null),
    available_dates
  };
}

export async function getStorageStats() {
  return cachedQuery('stats:storage', 180000, async () => {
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
      const freeBytes = Math.max(0, STORAGE_LIMIT_BYTES - dbBytes);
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
        limit_bytes: STORAGE_LIMIT_BYTES,
        used_pct: Number(((dbBytes / STORAGE_LIMIT_BYTES) * 100).toFixed(2)),
        avg_bytes_per_row: avgBytes,
        first_ts: r.first_ts instanceof Date ? r.first_ts.toISOString() : (r.first_ts || null),
        last_ts: r.last_ts instanceof Date ? r.last_ts.toISOString() : (r.last_ts || null),
        est_days_observed: estDaysObserved,
        est_days_1s: estDaysAt1sCompact,
        est_days_30s: estDaysAt30s,
        est_days_60s: estDaysAt60s,
        timescaledb: hasTimescaleDb,
        edge_cache: true,
        redis_cache: Boolean(UPSTASH_URL && UPSTASH_TOKEN)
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
        limit_bytes: STORAGE_LIMIT_BYTES,
        used_pct: Number(((fileBytes / STORAGE_LIMIT_BYTES) * 100).toFixed(2)),
        avg_bytes_per_row: avgBytes,
        first_ts: r?.first_ts || null,
        last_ts: r?.last_ts || null,
        est_days_observed: null,
        est_days_1s: Number(((STORAGE_LIMIT_BYTES - fileBytes) / (86400 * 424)).toFixed(1)),
        est_days_30s: Number(((STORAGE_LIMIT_BYTES - fileBytes) / (2880 * Math.max(avgBytes, 800))).toFixed(1)),
        est_days_60s: Number(((STORAGE_LIMIT_BYTES - fileBytes) / (1440 * Math.max(avgBytes, 800))).toFixed(1)),
        timescaledb: false,
        edge_cache: true,
        redis_cache: false
      };
    }

    return null;
  });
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

export function computeSummary(rows, tzParam = 'WIB') {
  const tz = resolveTz(tzParam);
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
    const hr = new Date(Number(r.ts_ms) + tz.offsetMin * 60000).getUTCHours();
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
  // Clean strictly-typed 31-band (20 Hz .. 20 kHz) CSV schema for direct Excel/Python/MATLAB processing:
  //   string: timestamp_utc, device_id, geo_city, freq_char_type, time_char_type
  //   int   : seq
  //   float : laeq_dBA, lzeq_dBZ, dominant_freq_Hz, band_20Hz..band_20000Hz, geo_lat, geo_lon, deltas, tonal_freq_Hz, tonal_prominence_dB
  const BAND_FREQS_31 = [
    20, 25, 31.5, 40, 50,
    63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630,
    800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000,
    10000, 12500, 16000, 20000
  ];
  const bandCols = BAND_FREQS_31.map(f => `band_${f}Hz`);
  const header = [
    'timestamp_utc', 'device_id', 'seq', 'laeq_dBA', 'lzeq_dBZ', 'dominant_freq_Hz',
    ...bandCols,
    'geo_lat', 'geo_lon', 'geo_city',
    'lzeq_minus_laeq_dB', 'lafmax_minus_laeq_dB', 'l10_minus_l90_dB',
    'tonal_freq_Hz', 'tonal_prominence_dB',
    'freq_char_type', 'time_char_type'
  ].join(',') + '\n';
  const csvEsc = v => {
    if (v === null || v === undefined) return '';
    const s = String(v);
    return /[",\r\n]/.test(s) ? `"${s.replace(/"/g, '""')}"` : s;
  };
  // Native Excel / Google Sheets / pandas / MATLAB DateTime format: "YYYY-MM-DD HH:MM:SS" (UTC)
  const fmtExcelUtc = raw => {
    if (raw === null || raw === undefined || raw === '') return '';
    const d = raw instanceof Date ? raw : new Date(raw);
    if (Number.isNaN(d.getTime())) return String(raw);
    return d.toISOString().slice(0, 19).replace('T', ' ');
  };
  const body = rows.map(r => {
    let oct = r.oct31;
    if (typeof oct === 'string') {
      try { oct = JSON.parse(oct); } catch { oct = null; }
    }
    const bands = BAND_FREQS_31.map((_, i) => {
      if (!Array.isArray(oct) || i >= oct.length) return '';
      const v = Number(oct[i]);
      return (Number.isFinite(v) && v > -110) ? v.toFixed(2) : '';
    });

    const toNum = v => (v === null || v === undefined || v === '') ? NaN : Number(v);
    const laeq = toNum(r.laeq_db);
    const lzeq = toNum(r.lzeq_db);
    const domHz = toNum(r.dom_hz);
    const lafMax = toNum(r.laf_max_db);
    const l10 = toNum(r.l10_db);
    const l90 = toNum(r.l90_db);
    const seqVal = toNum(r.seq);

    const lzMinusLa = (Number.isFinite(lzeq) && Number.isFinite(laeq)) ? (lzeq - laeq) : null;
    const peakDelta = (Number.isFinite(lafMax) && Number.isFinite(laeq) && lafMax > -110) ? Math.max(0, lafMax - laeq) : null;
    const spread = (Number.isFinite(l10) && Number.isFinite(l90) && l10 > -110 && l90 > -110) ? Math.max(0, l10 - l90) : null;

    // Derive clean typed Frequency & Time Characteristics (ISO 1996-2 / Murphy & King)
    let freqType = 'BROADBAND';
    let tonalFreq = 0.0;
    let tonalProm = 0.0;
    if (Array.isArray(oct) && oct.length >= 27) {
      let bestExcess = -1, bestProm = 0, bestFreq = 0;
      for (let i = 5; i <= 25; i++) {
        const cur = Number(oct[i]), prev = Number(oct[i - 1]), next = Number(oct[i + 1]);
        if (!Number.isFinite(cur) || !Number.isFinite(prev) || !Number.isFinite(next)) continue;
        const prom = cur - Math.max(prev, next);
        const f = BAND_FREQS_31[i];
        const thresh = (f <= 125) ? 15 : ((f <= 400) ? 8 : 5);
        const excess = prom - thresh;
        if (excess >= 0 && excess > bestExcess) {
          bestExcess = excess; bestProm = prom; bestFreq = f;
        }
      }
      if (bestExcess >= 0) {
        freqType = 'TONAL';
        tonalFreq = bestFreq;
        tonalProm = bestProm;
      } else if (lzMinusLa !== null && lzMinusLa >= 10) {
        freqType = 'LOW_FREQ_NOISE';
      }
    } else if (lzMinusLa !== null && lzMinusLa >= 10) {
      freqType = 'LOW_FREQ_NOISE';
    }

    let timeType = '';
    if (peakDelta !== null && peakDelta >= 10) {
      timeType = 'IMPULSIVE';
    } else if (spread !== null && spread >= 6) {
      timeType = 'FLUCTUATING';
    } else if (spread !== null || peakDelta !== null) {
      timeType = 'STEADY';
    }

    const latVal = (r.geo_lat !== null && r.geo_lat !== undefined) ? Number(r.geo_lat) : NaN;
    const lonVal = (r.geo_lon !== null && r.geo_lon !== undefined) ? Number(r.geo_lon) : NaN;
    return [
      fmtExcelUtc(r.recorded_at),
      r.device_id ?? '',
      Number.isFinite(seqVal) ? Math.trunc(seqVal) : '',
      Number.isFinite(laeq) ? laeq.toFixed(2) : '',
      Number.isFinite(lzeq) ? lzeq.toFixed(2) : '',
      Number.isFinite(domHz) ? domHz.toFixed(1) : '',
      ...bands,
      Number.isFinite(latVal) ? latVal.toFixed(5) : '',
      Number.isFinite(lonVal) ? lonVal.toFixed(5) : '',
      csvEsc(r.geo_city ?? ''),
      lzMinusLa !== null ? lzMinusLa.toFixed(2) : '',
      peakDelta !== null ? peakDelta.toFixed(2) : '',
      spread !== null ? spread.toFixed(2) : '',
      tonalFreq.toFixed(1),
      tonalProm.toFixed(2),
      freqType,
      timeType
    ].join(',');
  }).join('\n');
  return header + body + (body ? '\n' : '');
}
