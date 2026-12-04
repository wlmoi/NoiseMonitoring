import { insertReadings, verifyIngestToken, extractGeoFromHeaders } from '../lib/store.js';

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
    const rawItems = Array.isArray(payload?.records) ? payload.records : [payload];
    const geo = extractGeoFromHeaders(req.headers);
    const enriched = rawItems.map(item => ({
      ...item,
      client_ip: item?.client_ip || geo.client_ip,
      geo_lat: item?.geo_lat ?? geo.geo_lat,
      geo_lon: item?.geo_lon ?? geo.geo_lon,
      geo_city: item?.geo_city || geo.geo_city,
      geo_region: item?.geo_region || geo.geo_region,
      geo_country: item?.geo_country || geo.geo_country
    }));
    const inserted = await insertReadings(enriched);
    return res.status(200).json({ ok: true, inserted, geo, ts: new Date().toISOString() });
  } catch (err) {
    return res.status(400).json({ ok: false, error: String(err?.message || err) });
  }
}
