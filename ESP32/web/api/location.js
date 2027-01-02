import { getLatestLocationFull, saveGpsCalibrationAnchor, clearDeviceAnchor } from '../lib/store.js';

// GET /api/location -> returns active location + anchor vs live + anti-theft geofence security status
// POST /api/location -> supports:
//   action='unlock'      -> switch back to pure Auto (device GPS / Wi-Fi WPS / IP)
//   action='lock_manual' -> pin manual site label + lat/lon + geofence radius_m (arms anti-theft)
//   action='lock_auto'   -> lock current live auto-detected device coordinates as geofence anchor
//   default ('lock_gps') -> pin phone GPS coordinates + bind surrounding Wi-Fi BSSIDs
export default async function handler(req, res) {
  res.setHeader('Access-Control-Allow-Origin', '*');
  res.setHeader('Access-Control-Allow-Methods', 'GET, POST, OPTIONS');
  res.setHeader('Access-Control-Allow-Headers', 'Content-Type, Authorization');
  res.setHeader('Cache-Control', req.method === 'GET' ? 'public, s-maxage=15, stale-while-revalidate=60' : 'no-store');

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
      const devId = body.device_id || 'sonometri-esp32s3-01';
      const action = String(body.action || 'lock_gps').toLowerCase();

      if (action === 'unlock' || action === 'auto') {
        await clearDeviceAnchor(devId);
        const loc = await getLatestLocationFull(devId);
        return res.status(200).json({ ok: true, mode: 'auto', location: loc });
      }

      if (action === 'lock_auto') {
        const cur = await getLatestLocationFull(devId);
        const src = cur?.live || cur;
        if (!src || !Number.isFinite(Number(src.lat)) || !Number.isFinite(Number(src.lon))) {
          return res.status(400).json({ ok: false, error: 'Belum ada koordinat otomatis dari alat' });
        }
        await saveGpsCalibrationAnchor({
          device_id: devId,
          lat: src.lat,
          lon: src.lon,
          accuracy_m: body.radius_m || 250,
          label: body.label || src.city || '',
          mode: 'auto_locked'
        });
        const loc = await getLatestLocationFull(devId);
        return res.status(200).json({ ok: true, location: loc });
      }

      await saveGpsCalibrationAnchor({
        device_id: devId,
        lat: body.lat,
        lon: body.lon,
        accuracy_m: body.radius_m || body.accuracy_m || 250,
        label: body.label || '',
        mode: action === 'lock_manual' ? 'manual' : 'gps'
      });
      const loc = await getLatestLocationFull(devId);
      return res.status(200).json({ ok: true, location: loc });
    }

    return res.status(405).json({ ok: false, error: 'Method not allowed' });
  } catch (err) {
    return res.status(400).json({ ok: false, error: String(err?.message || err) });
  }
}
