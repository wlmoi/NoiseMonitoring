import {
  queryReadings,
  queryTimeSeriesBucketed,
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
    const wantRaw = limit <= 100 || url.searchParams.get('raw') === '1';

    const [rawRecent, seriesPts, storage_stats, fullLoc, diurnal] = await Promise.all([
      queryReadings('1h', wantRaw ? limit : 40),
      wantRaw ? Promise.resolve(null) : queryTimeSeriesBucketed(range).catch(() => null),
      getStorageStats().catch(() => null),
      getLatestLocationFull().catch(() => null),
      queryDiurnalProfile(dateParam, tzParam).catch(() => null)
    ]);

    const points = (!wantRaw && Array.isArray(seriesPts) && seriesPts.length > 0) ? seriesPts : rawRecent;
    const { latest, location: rowLoc } = extractLatestEnriched(rawRecent.length > 0 ? rawRecent : points);
    const location = fullLoc || rowLoc;
    const online = latest ? (Date.now() - latest.ts_ms) < 180000 : false;
    const summary = computeSummary(points, tzParam);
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
      recent_rows: rawRecent.slice(-25),
      points
    });
  } catch (err) {
    return res.status(500).json({ ok: false, error: String(err?.message || err) });
  }
}
