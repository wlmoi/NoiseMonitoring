import { queryReadings, toCsv } from '../lib/store.js';

export default async function handler(req, res) {
  if (req.method !== 'GET') {
    return res.status(405).end('Method not allowed');
  }
  try {
    const url = new URL(req.url, 'http://localhost');
    const range = url.searchParams.get('range') || '7d';
    const rows = await queryReadings(range, 10080);
    const csv = toCsv(rows);
    res.setHeader('Content-Type', 'text/csv; charset=utf-8');
    if (!url.searchParams.has('inline')) {
      res.setHeader('Content-Disposition', `attachment; filename="suara_cloud_${range}.csv"`);
    }
    return res.status(200).send(csv);
  } catch (err) {
    return res.status(500).end(String(err?.message || err));
  }
}
