import {
  queryReadings,
  queryDiurnalProfile,
  computeSummary,
  getStorageBackendName,
  getStorageStats,
  extractLatestEnriched,
  getLatestLocationFull
} from '../lib/store.js';

export default async function handler(req, res) {
  if (req.method !== 'GET') {
    return res.status(405).json({ ok: false, error: 'Method not allowed' });
  }
  try {
    const url = new URL(req.url, 'http://localhost');
    const range = url.searchParams.get('range') || '24h';
    const limit = Number(url.searchParams.get('limit') || '1200');
    const dateParam = url.searchParams.get('date') || '';
    const tzParam = url.searchParams.get('tz') || 'WIB';

    const [rows, storage_stats, fullLoc, diurnal] = await Promise.all([
      queryReadings(range, limit),
      getStorageStats().catch(() => null),
      getLatestLocationFull().catch(() => null),
      queryDiurnalProfile(dateParam, tzParam).catch(() => null)
    ]);

    const { latest, location: rowLoc } = extractLatestEnriched(rows);
    const location = fullLoc || rowLoc;
    const online = latest ? (Date.now() - latest.ts_ms) < 180000 : false;
    const summary = computeSummary(rows, tzParam);
    if (diurnal && Array.isArray(diurnal.hourly)) {
      summary.hourly = diurnal.hourly;
    }

    return res.status(200).json({
      ok: true,
      range,
      tz: diurnal?.tz_code || tzParam,
      backend: getStorageBackendName(),
      online,
      latest,
      location,
      storage_stats,
      diurnal,
      summary,
      points: rows
    });
  } catch (err) {
    return res.status(500).json({ ok: false, error: String(err?.message || err) });
  }
}
