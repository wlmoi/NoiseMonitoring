import {
  queryDevices,
  queryRecentScalar,
  queryLatestSpectrumOnly,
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
      res.setHeader('Cache-Control', 'public, max-age=0, s-maxage=60, stale-while-revalidate=120');
      return res.status(200).json({
        ok: true,
        mode: 'octhist',
        device_id: deviceId || 'all',
        count: hist.count,
        avg_oct31: hist.avg_oct31,
        records: hist.records
      });
    }

    // Mode 1: Ultra-low-egress live tick (atomic oct31 from newest row; Edge-cached 5s)
    if (mode === 'live') {
      const [recentBatch, spec] = await Promise.all([
        queryRecentScalar(10, deviceId).catch(() => []),
        queryLatestSpectrumOnly(deviceId).catch(() => null)
      ]);
      let latest = recentBatch.length > 0 ? { ...recentBatch[recentBatch.length - 1] } : null;
      if (latest && spec) {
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
      const online = latest ? (Date.now() - Math.max(latest.ts_ms || 0, latest.live_ts_ms || 0)) < 180000 : false;
      res.setHeader('Cache-Control', 'public, max-age=0, s-maxage=5, stale-while-revalidate=10');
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

    // Mode 2: Lightweight metrics stream for /api/metrics inspector (scalar-only, Edge-cached 15s)
    if (mode === 'metrics') {
      const [devices, recent, storage_stats, location] = await Promise.all([
        queryDevices().catch(() => []),
        queryRecentScalar(Math.min(limit, 30), deviceId),
        getStorageStats().catch(() => null),
        getLatestLocationFull(deviceId || 'all').catch(() => null)
      ]);
      const latest = recent.length > 0 ? recent[recent.length - 1] : null;
      const online = latest ? (Date.now() - Math.max(latest.ts_ms || 0, latest.live_ts_ms || 0)) < 180000 : false;
      res.setHeader('Cache-Control', 'public, max-age=0, s-maxage=15, stale-while-revalidate=30');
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

    // Mode 3: Full dashboard view (aligned to 1-minute UTC recap; worst-case end-to-end latency < 3.5 min)
    const [devices, recentScalar, latestSpec, seriesPts, storage_stats, location, diurnal] = await Promise.all([
      queryDevices().catch(() => []),
      queryRecentScalar(25, deviceId),
      queryLatestSpectrumOnly(deviceId).catch(() => null),
      queryTimeSeriesBucketed(range, deviceId, fromMs, toMs).catch(() => []),
      getStorageStats().catch(() => null),
      getLatestLocationFull(deviceId || 'all').catch(() => null),
      queryDiurnalProfile(dateParam, tzParam, deviceId).catch(() => null)
    ]);

    let latestFull = recentScalar.length > 0 ? { ...recentScalar[recentScalar.length - 1] } : null;
    if (latestFull && latestSpec) {
      const hasFresherLive = Boolean(latestSpec.live_ts_ms && latestSpec.live_ts_ms > (latestFull.ts_ms || 0) && Array.isArray(latestSpec.oct31));
      if (hasFresherLive) {
        latestFull.oct31 = latestSpec.oct31;
        if (latestSpec.laeq_db != null) latestFull.laeq_db = latestSpec.laeq_db;
        if (latestSpec.lzeq_db != null) latestFull.lzeq_db = latestSpec.lzeq_db;
        if (latestSpec.dom_hz != null) latestFull.dom_hz = latestSpec.dom_hz;
        latestFull.live_ts_ms = latestSpec.live_ts_ms;
      } else if (!Array.isArray(latestFull.oct31) || latestFull.oct31.length === 0) {
        latestFull.oct31 = latestSpec.oct31 || null;
      }
      latestFull.fft96 = latestSpec.fft96 || null;
      latestFull.wave64 = latestSpec.wave64 || null;
    }

    const points = Array.isArray(seriesPts) ? seriesPts : [];
    const online = latestFull ? (Date.now() - Math.max(latestFull.ts_ms || 0, latestFull.live_ts_ms || 0)) < 180000 : false;
    const summary = computeSummary(points, tzParam);
    if (diurnal && Array.isArray(diurnal.hourly)) {
      summary.hourly = diurnal.hourly;
    }

    res.setHeader('Cache-Control', 'public, max-age=0, s-maxage=15, stale-while-revalidate=30');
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
