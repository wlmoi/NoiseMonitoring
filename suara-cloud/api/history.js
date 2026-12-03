import { queryReadings, computeSummary, getStorageBackendName } from '../lib/store.js';

export default async function handler(req, res) {
  if (req.method !== 'GET') {
    return res.status(405).json({ ok: false, error: 'Method not allowed' });
  }
  try {
    const url = new URL(req.url, 'http://localhost');
    const range = url.searchParams.get('range') || '24h';
    const limit = Number(url.searchParams.get('limit') || '2000');
    const rows = await queryReadings(range, limit);
    const latest = rows.length > 0 ? rows[rows.length - 1] : null;
    const online = latest ? (Date.now() - latest.ts_ms) < 180000 : false;
    return res.status(200).json({
      ok: true,
      range,
      backend: getStorageBackendName(),
      online,
      latest,
      summary: computeSummary(rows),
      points: rows
    });
  } catch (err) {
    return res.status(500).json({ ok: false, error: String(err?.message || err) });
  }
}
