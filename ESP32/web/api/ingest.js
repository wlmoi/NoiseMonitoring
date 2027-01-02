import { insertReadings, upsertLiveSpectrum, verifyIngestToken, extractGeoFromHeaders, resolveDeviceLocation } from '../lib/store.js';
import { evaluateAndDispatchAlerts } from '../lib/alerts.js';

export default async function handler(req, res) {
  if (req.method === 'OPTIONS') {
    res.setHeader('Access-Control-Allow-Origin', '*');
    res.setHeader('Access-Control-Allow-Methods', 'POST, OPTIONS');
    res.setHeader('Access-Control-Allow-Headers', 'Content-Type, Authorization');
    return res.status(204).end();
  }
  if (req.method !== 'POST') {
    return res.status(405).json({ ok: false, error: 'Method not allowed; use POST' });
  }
  if (!verifyIngestToken(req.headers.authorization)) {
    return res.status(401).json({ ok: false, error: 'Invalid or missing Bearer token' });
  }
  try {
    const payload = typeof req.body === 'string' ? JSON.parse(req.body) : req.body;
    if (payload && payload.live_only === true && Array.isArray(payload.oct31)) {
      await upsertLiveSpectrum(payload);
      return res.status(200).json({ ok: true, live_only: true, ts: new Date().toISOString() });
    }
    const rawItems = Array.isArray(payload?.records) ? payload.records : [payload];
    const headerGeo = extractGeoFromHeaders(req.headers);

    // Resolve precise Wi-Fi Positioning (BeaconDB / Google WPS / ITB Campus Fingerprint) when wifi_aps are provided
    const firstAps = payload?.wifi_aps || rawItems.find(x => Array.isArray(x?.wifi_aps))?.wifi_aps || null;
    const firstDevId = payload?.device_id || rawItems[0]?.device_id || 'sonometri-esp32s3-01';
    const resolvedGeo = firstAps
      ? await resolveDeviceLocation(firstAps, headerGeo, firstDevId)
      : { ...headerGeo, geo_source: 'IP Geolocation Gateway ISP', geo_accuracy_m: 8000 };

    const batchNowMs = Date.now();
    const enriched = rawItems.map(item => {
      const hasExplicitTs = Boolean(item?.recorded_at) || (Number.isFinite(Number(item?.ts_ms)) && Number(item?.ts_ms) > 1700000000000);
      const offS = Number(item?.offset_s);
      const fallbackIso = (!hasExplicitTs && Number.isFinite(offS))
        ? new Date(batchNowMs + Math.round(offS * 1000)).toISOString()
        : undefined;
      return {
        ...item,
        ...(fallbackIso ? { recorded_at: fallbackIso } : {}),
        client_ip: item?.client_ip || resolvedGeo.client_ip,
        geo_lat: item?.geo_lat ?? resolvedGeo.geo_lat,
        geo_lon: item?.geo_lon ?? resolvedGeo.geo_lon,
        geo_city: item?.geo_city || resolvedGeo.geo_city,
        geo_region: item?.geo_region || resolvedGeo.geo_region,
        geo_country: item?.geo_country || resolvedGeo.geo_country,
        geo_source: item?.geo_source || resolvedGeo.geo_source,
        geo_accuracy_m: item?.geo_accuracy_m ?? resolvedGeo.geo_accuracy_m
      };
    });
    const inserted = await insertReadings(enriched);
    let alerts = [];
    if (inserted > 0) {
      try {
        alerts = await evaluateAndDispatchAlerts(enriched);
      } catch {}
    }
    const nowIso = new Date().toISOString();
    return res.status(200).json({
      ok: true,
      ack: true,
      inserted,
      duplicate: inserted === 0 && enriched.length > 0,
      alerts_triggered: alerts.length,
      stored_at: nowIso,
      geo: resolvedGeo,
      ts: nowIso
    });
  } catch (err) {
    return res.status(400).json({ ok: false, error: String(err?.message || err) });
  }
}
