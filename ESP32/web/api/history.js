import {
  queryDevices,
  queryRecentScalar,
  queryLatestEnrichedFast,
  queryHistoricalOctave,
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
    const deviceId = url.searchParams.get('device_id') || '';
    const fromMs = Number(url.searchParams.get('from') || '0');
    const toMs = Number(url.searchParams.get('to') || '0');

    // Mode 0: Historical 1/3-octave spectra (recorded timestamps + energy-averaged spectrum)
    if (mode === 'octhist') {
      const hist = await queryHistoricalOctave(fromMs, toMs, deviceId, Number(url.searchParams.get('limit') || '60'));
      res.setHeader('Cache-Control', 'public, max-age=0, s-maxage=10, stale-while-revalidate=20');
      return res.status(200).json({
        ok: true,
        mode: 'octhist',
        device_id: deviceId || 'all',
        count: hist.count,
        avg_oct31: hist.avg_oct31,
        records: hist.records
      });
    }

    // Mode 1: Ultra-lightweight live tick (~2.4 KB, no-store) returning latest + latest 10s batch rows
    if (mode === 'live') {
      const [latest, recentBatch] = await Promise.all([
        queryLatestEnrichedFast(true, deviceId),
        queryRecentScalar(10, deviceId).catch(() => [])
      ]);
      const online = latest ? (Date.now() - Math.max(latest.ts_ms || 0, latest.live_ts_ms || 0)) < 180000 : false;
      res.setHeader('Cache-Control', 'no-store, max-age=0');
      return res.status(200).json({
        ok: true,
        mode: 'live',
        device_id: deviceId || 'all',
        backend: getStorageBackendName(),
        online,
        latest,
        recent_batch: recentBatch
      });
    }

    // Mode 2: Lightweight metrics stream for /api/metrics inspector (scalar-only, no JSONB arrays)
    if (mode === 'metrics') {
      const [devices, recent, storage_stats, location] = await Promise.all([
        queryDevices().catch(() => []),
        queryRecentScalar(Math.min(limit, 30), deviceId),
        getStorageStats().catch(() => null),
        getLatestLocationFull(deviceId || 'all').catch(() => null)
      ]);
      const latest = recent.length > 0 ? recent[recent.length - 1] : null;
      const online = latest ? (Date.now() - Math.max(latest.ts_ms || 0, latest.live_ts_ms || 0)) < 180000 : false;
      res.setHeader('Cache-Control', 'public, max-age=0, s-maxage=1, stale-while-revalidate=2');
      return res.status(200).json({
        ok: true,
        mode: 'metrics',
        device_id: deviceId || 'all',
        tz: tzParam,
        backend: getStorageBackendName(),
        online,
        devices,
        latest,
        location,
        storage_stats,
        points: recent
      });
    }

    // Mode 3: Full dashboard view (bucketed end-to-end series + cached diurnal + 1-row geo + 1-row spectrum)
    const [devices, recentScalar, latestFull, seriesPts, storage_stats, location, diurnal] = await Promise.all([
      queryDevices().catch(() => []),
      queryRecentScalar(25, deviceId),
      queryLatestEnrichedFast(true, deviceId),
      queryTimeSeriesBucketed(range, deviceId, fromMs, toMs).catch(() => []),
      getStorageStats().catch(() => null),
      getLatestLocationFull(deviceId || 'all').catch(() => null),
      queryDiurnalProfile(dateParam, tzParam, deviceId).catch(() => null)
    ]);

    const points = Array.isArray(seriesPts) ? seriesPts : [];
    const online = latestFull ? (Date.now() - latestFull.ts_ms) < 180000 : false;
    const summary = computeSummary(points, tzParam);
    if (diurnal && Array.isArray(diurnal.hourly)) {
      summary.hourly = diurnal.hourly;
    }

    res.setHeader('Cache-Control', 'public, s-maxage=10, stale-while-revalidate=30');
    return res.status(200).json({
      ok: true,
      mode: 'full',
      device_id: deviceId || 'all',
      range,
      tz: diurnal?.tz_code || tzParam,
      backend: getStorageBackendName(),
      online,
      devices,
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
