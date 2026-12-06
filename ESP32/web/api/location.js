import { getLatestLocationFull, saveGpsCalibrationAnchor } from '../lib/store.js';

// Easy GET /api/location (returns latest accurate coordinates + OpenStreetMap Nominatim address)
// & POST /api/location (locks accurate 5-10 m GPS from user's phone and binds live ESP32 BSSIDs)
export default async function handler(req, res) {
  res.setHeader('Access-Control-Allow-Origin', '*');
  res.setHeader('Access-Control-Allow-Methods', 'GET, POST, OPTIONS');
  res.setHeader('Access-Control-Allow-Headers', 'Content-Type, Authorization');
  res.setHeader('Cache-Control', req.method === 'GET' ? 'public, s-maxage=30, stale-while-revalidate=120' : 'no-store');

  if (req.method === 'OPTIONS') return res.status(204).end();

  try {
    if (req.method === 'GET') {
      const url = new URL(req.url, 'http://localhost');
      const dev = url.searchParams.get('device_id') || 'sonometri-esp32s3-01';
      const loc = await getLatestLocationFull(dev);
      if (!loc) return res.status(404).json({ ok: false, error: 'Belum ada data lokasi' });
      return res.status(200).json({ ok: true, ...loc });
    }

    if (req.method === 'POST') {
      const body = typeof req.body === 'string' ? JSON.parse(req.body || '{}') : (req.body || {});
      const saved = await saveGpsCalibrationAnchor({
        device_id: body.device_id || 'sonometri-esp32s3-01',
        lat: body.lat,
        lon: body.lon,
        accuracy_m: body.accuracy_m,
        label: body.label || ''
      });
      return res.status(200).json({ ok: true, location: saved });
    }

    return res.status(405).json({ ok: false, error: 'Method not allowed' });
  } catch (err) {
    return res.status(400).json({ ok: false, error: String(err?.message || err) });
  }
}
