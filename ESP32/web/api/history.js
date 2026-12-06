import {
  queryRecentScalar,
  queryLatestEnrichedFast,
  queryTimeSeriesBucketed,
  queryDiurnalProfile,
  computeSummary,
  getStorageBackendName,
  getStorageStats,
  getLatestLocationFull
} from '../lib/store.js';

export default async function handler(req, res) {
  if (req.method !== 'GET') {
    return res.status(405).json({ ok: false, error: 'Method not allowed' });
  }
  try {
    const url = new URL(req.url, 'http://localhost');
    const mode = (url.searchParams.get('mode') || 'full').toLowerCase();
    const range = url.searchParams.get('range') || '24h';
    const limit = Math.min(100, Math.max(10, Number(url.searchParams.get('limit') || '25')));
    const dateParam = url.searchParams.get('date') || '';
    const tzParam = url.searchParams.get('tz') || 'WIB';

    // Mode 1: Ultra-lightweight live tick (~1.8 KB, 2s Edge CDN cache -> cuts DB egress by 98%+)
    if (mode === 'live') {
      const latest = await queryLatestEnrichedFast(true);
      const online = latest ? (Date.now() - latest.ts_ms) < 180000 : false;
      res.setHeader('Cache-Control', 'public, s-maxage=2, stale-while-revalidate=6');
      return res.status(200).json({
        ok: true,
        mode: 'live',
        backend: getStorageBackendName(),
        online,
        latest
      });
    }

    // Mode 2: Lightweight metrics stream for /api/metrics inspector (scalar-only 15 rows, no JSONB arrays)
    if (mode === 'metrics') {
      const [recent, storage_stats, location] = await Promise.all([
        queryRecentScalar(Math.min(limit, 30)),
        getStorageStats().catch(() => null),
        getLatestLocationFull().catch(() => null)
      ]);
      const latest = recent.length > 0 ? recent[recent.length - 1] : null;
      const online = latest ? (Date.now() - latest.ts_ms) < 180000 : false;
      res.setHeader('Cache-Control', 'public, s-maxage=2, stale-while-revalidate=6');
      return res.status(200).json({
        ok: true,
        mode: 'metrics',
        tz: tzParam,
        backend: getStorageBackendName(),
        online,
        latest,
        location,
        storage_stats,
        points: recent
      });
    }

    // Mode 3: Full dashboard view (bucketed end-to-end series + cached diurnal + 1-row geo + 1-row spectrum)
    const [recentScalar, latestFull, seriesPts, storage_stats, location, diurnal] = await Promise.all([
      queryRecentScalar(25),
      queryLatestEnrichedFast(true),
      queryTimeSeriesBucketed(range).catch(() => []),
      getStorageStats().catch(() => null),
      getLatestLocationFull().catch(() => null),
      queryDiurnalProfile(dateParam, tzParam).catch(() => null)
    ]);

    const points = (Array.isArray(seriesPts) && seriesPts.length > 0) ? seriesPts : recentScalar;
    const online = latestFull ? (Date.now() - latestFull.ts_ms) < 180000 : false;
    const summary = computeSummary(points, tzParam);
    if (diurnal && Array.isArray(diurnal.hourly)) {
      summary.hourly = diurnal.hourly;
    }

    res.setHeader('Cache-Control', 'public, s-maxage=10, stale-while-revalidate=30');
    return res.status(200).json({
      ok: true,
      mode: 'full',
      range,
      tz: diurnal?.tz_code || tzParam,
      backend: getStorageBackendName(),
      online,
      latest: latestFull,
      location,
      storage_stats,
      diurnal,
      summary,
      recent_rows: recentScalar,
      points
    });
  } catch (err) {
    return res.status(500).json({ ok: false, error: String(err?.message || err) });
  }
}
