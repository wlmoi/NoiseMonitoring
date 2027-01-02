import { verifyIngestToken } from '../lib/store.js';
import {
  claimPendingCloudAlert,
  finishCloudAlert,
  listAlertsStatus,
  sendTestAlert
} from '../lib/alerts.js';

// GET  /api/alerts                    -> safe public summary (configured channels & recent queue states, zero secrets)
// GET  /api/alerts?action=claim       -> Bearer INGEST_API_KEY protected worker pull (for PR #3 openwa-alerts.mjs)
// POST /api/alerts { action:'finish' }-> Bearer INGEST_API_KEY protected worker ACK (accepted/pending/failed/unknown)
// POST /api/alerts { action:'test' }  -> Bearer INGEST_API_KEY protected live test notification
export default async function handler(req, res) {
  res.setHeader('Access-Control-Allow-Origin', '*');
  res.setHeader('Access-Control-Allow-Methods', 'GET, POST, OPTIONS');
  res.setHeader('Access-Control-Allow-Headers', 'Content-Type, Authorization');
  res.setHeader('Cache-Control', 'no-store');

  if (req.method === 'OPTIONS') return res.status(204).end();

  try {
    if (req.method === 'GET') {
      const url = new URL(req.url, 'http://localhost');
      const action = (url.searchParams.get('action') || 'status').toLowerCase();

      if (action === 'claim') {
        if (!verifyIngestToken(req.headers.authorization)) {
          return res.status(401).json({ ok: false, error: 'Invalid or missing Bearer token' });
        }
        const deviceId = url.searchParams.get('device_id') || 'all';
        const alert = await claimPendingCloudAlert(deviceId);
        return res.status(200).json({ ok: true, alert });
      }

      const limit = Number(url.searchParams.get('limit') || '20');
      const data = await listAlertsStatus(limit);
      return res.status(200).json({ ok: true, ...data });
    }

    if (req.method === 'POST') {
      if (!verifyIngestToken(req.headers.authorization)) {
        return res.status(401).json({ ok: false, error: 'Invalid or missing Bearer token' });
      }
      const body = typeof req.body === 'string' ? JSON.parse(req.body || '{}') : (req.body || {});
      const action = String(body.action || '').toLowerCase();

      if (action === 'finish') {
        if (!Number.isFinite(Number(body.id))) {
          return res.status(400).json({ ok: false, error: 'Missing alert id' });
        }
        const updated = await finishCloudAlert(body.id, body.status, body.message_id || null);
        return res.status(200).json({ ok: true, ...updated });
      }

      if (action === 'test') {
        const result = await sendTestAlert({
          device_id: body.device_id || 'sonometri-esp32s3-01',
          message: body.message || ''
        });
        return res.status(200).json({ ok: true, ...result });
      }

      return res.status(400).json({ ok: false, error: 'Unsupported action (use finish or test)' });
    }

    return res.status(405).json({ ok: false, error: 'Method not allowed' });
  } catch (err) {
    return res.status(500).json({ ok: false, error: String(err?.message || err) });
  }
}
