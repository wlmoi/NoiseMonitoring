import { insertReadings, verifyIngestToken } from '../lib/store.js';

export default async function handler(req, res) {
  if (req.method === 'OPTIONS') {
    res.setHeader('Access-Control-Allow-Origin', '*');
    res.setHeader('Access-Control-Allow-Methods', 'POST, OPTIONS');
    res.setHeader('Access-Control-Allow-Headers', 'Content-Type, Authorization');
    return res.status(204).end();
  }
  if (req.method !== 'POST') {
    return res.status(405).json({ ok: false, error: 'Method not allowed; use POST' });
  }
  if (!verifyIngestToken(req.headers.authorization)) {
    return res.status(401).json({ ok: false, error: 'Invalid or missing Bearer token' });
  }
  try {
    const payload = typeof req.body === 'string' ? JSON.parse(req.body) : req.body;
    const items = Array.isArray(payload?.records) ? payload.records : payload;
    const inserted = await insertReadings(items);
    return res.status(200).json({ ok: true, inserted, ts: new Date().toISOString() });
  } catch (err) {
    return res.status(400).json({ ok: false, error: String(err?.message || err) });
  }
}
