import { queryReadings, toCsv } from '../lib/store.js';

export default async function handler(req, res) {
  if (req.method !== 'GET') {
    return res.status(405).end('Method not allowed');
  }
  try {
    const url = new URL(req.url, 'http://localhost');
    const range = url.searchParams.get('range') || 'all';
    const deviceId = url.searchParams.get('device_id') || '';
    const fromMs = Number(url.searchParams.get('from') || '0');
    const toMs = Number(url.searchParams.get('to') || '0');
    const rows = await queryReadings(range, 250000, deviceId, fromMs, toMs);
    const csv = toCsv(rows);
    const suffix = deviceId && deviceId !== 'all' ? `_${deviceId.replace(/[^a-zA-Z0-9_-]/g, '')}` : '';
    res.setHeader('Content-Type', 'text/csv; charset=utf-8');
    if (!url.searchParams.has('inline')) {
      res.setHeader('Content-Disposition', `attachment; filename="sonometri${suffix}_${range}.csv"`);
    }
    return res.status(200).send(csv);
  } catch (err) {
    return res.status(500).end(String(err?.message || err));
  }
}
