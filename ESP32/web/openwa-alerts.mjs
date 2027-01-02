import { DatabaseSync } from 'node:sqlite';
import { accessSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { setTimeout as delay } from 'node:timers/promises';

const MAX_READING_AGE_MS = 120_000;
const ALERT_LIFETIME_MS = 300_000;
const SEND_TIMEOUT_MS = 10_000;
const TICK_MS = 2000;

function readConfig(env) {
  const cloudAlertsUrl = (env.CLOUD_ALERTS_URL || '').trim();
  const ingestApiKey = (env.SONOMETRI_ALERT_KEY || env.ALERT_ADMIN_KEY || env.INGEST_API_KEY || '').trim();
  const apiKey = env.OPENWA_API_KEY?.trim();
  const chatIds = String(env.OPENWA_CHAT_ID || '').split(/[,;\n]+/).map(s => s.trim()).filter(Boolean);
  if (!apiKey || chatIds.length === 0 || !chatIds.every(id => /^\d+(?:-\d+)?@(?:c\.us|g\.us|lid)$/.test(id))) {
    throw new Error('Isi OPENWA_API_KEY dan OPENWA_CHAT_ID dengan satu atau lebih ID chat (pisah koma).');
  }
  const chatId = chatIds[0];
  const baseUrl = new URL(env.OPENWA_URL || 'http://127.0.0.1:8080');
  if (!['http:', 'https:'].includes(baseUrl.protocol) || baseUrl.username || baseUrl.password ||
      baseUrl.pathname !== '/' || baseUrl.search || baseUrl.hash) {
    throw new Error('OPENWA_URL harus berupa origin HTTP(S), misalnya http://127.0.0.1:8080.');
  }

  // Dual-Mode: Cloud Pull (Neon/Vercel /api/alerts) vs Local SQLite (PR #3)
  if (cloudAlertsUrl) {
    return {
      mode: 'cloud',
      cloudAlertsUrl: cloudAlertsUrl.replace(/\/$/, ''),
      ingestApiKey,
      apiKey,
      chatId,
      chatIds,
      baseUrl,
      deviceId: env.OPENWA_DEVICE_ID?.trim() || 'all'
    };
  }

  const threshold = Number(env.OPENWA_ALERT_THRESHOLD_DBA);
  const hysteresis = Number(env.OPENWA_ALERT_HYSTERESIS_DBA ?? 3);
  if (!env.OPENWA_ALERT_THRESHOLD_DBA?.trim() || !Number.isFinite(threshold) || threshold < 0 || threshold > 150) {
    throw new Error('Isi OPENWA_ALERT_THRESHOLD_DBA dengan angka 0-150.');
  }
  if (!Number.isFinite(hysteresis) || hysteresis <= 0 || hysteresis > 20) {
    throw new Error('OPENWA_ALERT_HYSTERESIS_DBA harus lebih dari 0 dan paling tinggi 20.');
  }
  return {
    mode: 'sqlite',
    threshold,
    hysteresis,
    apiKey,
    chatId,
    chatIds,
    baseUrl,
    deviceId: env.OPENWA_DEVICE_ID?.trim() || 'sonometri-esp32s3-01',
    dbPath: env.SUARA_DB || fileURLToPath(new URL('./suara_7d.sqlite', import.meta.url))
  };
}

function createQueue(db, { threshold, hysteresis, deviceId }) {
  db.exec(`
    PRAGMA busy_timeout = 5000;
    CREATE TABLE IF NOT EXISTS suara_openwa_cursor (
      device_id TEXT PRIMARY KEY,
      last_id INTEGER NOT NULL,
      last_ts_ms INTEGER NOT NULL DEFAULT 0,
      above_threshold INTEGER NOT NULL DEFAULT 0
    );
    CREATE TABLE IF NOT EXISTS suara_openwa_alerts (
      reading_id INTEGER PRIMARY KEY,
      device_id TEXT NOT NULL,
      ts_ms INTEGER NOT NULL,
      laeq_db REAL NOT NULL,
      threshold_db REAL NOT NULL,
      status TEXT NOT NULL DEFAULT 'pending',
      try_after_ms INTEGER NOT NULL DEFAULT 0,
      claimed_at_ms INTEGER,
      message_id TEXT
    );
    CREATE INDEX IF NOT EXISTS idx_openwa_pending
      ON suara_openwa_alerts (device_id, status, reading_id);
  `);
  db.prepare(`
    INSERT OR IGNORE INTO suara_openwa_cursor (device_id, last_id)
    SELECT ?, COALESCE(MAX(id), 0) FROM suara_readings
  `).run(deviceId);

  const cursor = db.prepare('SELECT * FROM suara_openwa_cursor WHERE device_id = ?');
  const updateCursor = db.prepare(`
    UPDATE suara_openwa_cursor SET last_id = ?, last_ts_ms = ?, above_threshold = ? WHERE device_id = ?
  `);
  const readings = db.prepare(`
    SELECT id, device_id, ts_ms, laeq_db FROM suara_readings WHERE id > ? ORDER BY id LIMIT 250
  `);
  const enqueue = db.prepare(`
    INSERT INTO suara_openwa_alerts (reading_id, device_id, ts_ms, laeq_db, threshold_db) VALUES (?, ?, ?, ?, ?)
  `);
  const expire = db.prepare(`
    UPDATE suara_openwa_alerts SET status = 'expired' WHERE device_id = ? AND status = 'pending' AND ts_ms < ?
  `);
  const recover = db.prepare(`
    UPDATE suara_openwa_alerts SET status = 'unknown' WHERE device_id = ? AND status = 'sending' AND claimed_at_ms < ?
  `);
  const pending = db.prepare(`
    SELECT 1 FROM suara_openwa_alerts WHERE device_id = ? AND status = 'pending' AND try_after_ms <= ? LIMIT 1
  `);
  const claim = db.prepare(`
    UPDATE suara_openwa_alerts SET status = 'sending', claimed_at_ms = ?
    WHERE reading_id = (
      SELECT reading_id FROM suara_openwa_alerts
      WHERE device_id = ? AND status = 'pending' AND try_after_ms <= ? AND ts_ms >= ?
      ORDER BY reading_id LIMIT 1
    ) RETURNING *
  `);
  const finish = db.prepare(`
    UPDATE suara_openwa_alerts SET status = ?, try_after_ms = ?, message_id = ?
    WHERE reading_id = ? AND status = 'sending'
  `);

  return {
    scan() {
      db.exec('BEGIN IMMEDIATE');
      try {
        const state = cursor.get(deviceId);
        const batch = readings.all(state.last_id);
        const now = Date.now();
        let lastTs = state.last_ts_ms;
        let above = Boolean(state.above_threshold);
        for (const row of batch) {
          if (row.device_id !== deviceId || row.ts_ms <= lastTs || row.ts_ms < now - MAX_READING_AGE_MS ||
              row.ts_ms > now || !Number.isFinite(row.laeq_db) || row.laeq_db <= -90) continue;
          lastTs = row.ts_ms;
          if (!above && row.laeq_db >= threshold) {
            enqueue.run(row.id, deviceId, row.ts_ms, row.laeq_db, threshold);
            above = true;
          } else if (above && row.laeq_db <= threshold - hysteresis) {
            above = false;
          }
        }
        if (batch.length) updateCursor.run(batch.at(-1).id, lastTs, Number(above), deviceId);
        expire.run(deviceId, now - ALERT_LIFETIME_MS);
        recover.run(deviceId, now - 3 * SEND_TIMEOUT_MS);
        db.exec('COMMIT');
      } catch (error) {
        db.exec('ROLLBACK');
        throw error;
      }
    },
    pending: now => pending.get(deviceId, now),
    claim: now => claim.get(now, deviceId, now, now - ALERT_LIFETIME_MS),
    finish: (id, status, messageId) => finish.run(status, Date.now() + 10_000, messageId ?? null, id)
  };
}

async function isReady(baseUrl) {
  try {
    const response = await fetch(new URL('/health', baseUrl), {
      signal: AbortSignal.timeout(3000), redirect: 'error'
    });
    if (!response.ok) return false;
    const health = await response.json();
    return health?.connected === true && health?.session?.ready === true;
  } catch {
    return false;
  }
}

async function sendAlert({ baseUrl, apiKey, chatId, chatIds }, alert) {
  let content = alert.message_text;
  if (!content) {
    const time = new Intl.DateTimeFormat('id-ID', {
      dateStyle: 'medium', timeStyle: 'medium', timeZone: 'Asia/Jakarta'
    }).format(alert.ts_ms);
    content = `SONOMETRI | Peringatan kebisingan\nPerangkat: ${alert.device_id}\n` +
      `LAeq: ${alert.laeq_db.toFixed(1)} dBA (ambang ${alert.threshold_db} dBA)\nWaktu: ${time} WIB`;
  }

  const targets = (Array.isArray(chatIds) && chatIds.length > 0) ? chatIds : [chatId];
  const acceptedIds = [];
  let lastStatus = 'unknown';

  for (const target of targets) {
    try {
      const response = await fetch(new URL('/api/messages/sendText', baseUrl), {
        method: 'POST',
        headers: { 'X-API-Key': apiKey, 'Content-Type': 'application/json' },
        body: JSON.stringify({ to: target, content }),
        signal: AbortSignal.timeout(SEND_TIMEOUT_MS),
        redirect: 'error'
      });
      const result = await response.json().catch(() => null);
      if (response.ok && result?.success === true && typeof result.data === 'string' && result.data) {
        acceptedIds.push(result.data);
        continue;
      }
      if (result?.outcome === 'unknown') { lastStatus = 'unknown'; continue; }
      if (response.status === 429 || (response.status === 503 && (result?.outcome === 'not_sent' ||
          result?.error === 'API not available until the session is truly ready'))) { lastStatus = 'pending'; continue; }
      if (result?.outcome === 'not_sent' || [400, 401, 403, 404, 405, 422].includes(response.status)) {
        lastStatus = 'failed';
        continue;
      }
    } catch {
      lastStatus = 'unknown';
    }
  }
  if (acceptedIds.length > 0) {
    return { status: 'accepted', messageId: acceptedIds.join(',') };
  }
  return { status: lastStatus };
}

async function runCloudLoop(config) {
  console.log(`[OpenWA] Mode Cloud Pull aktif: ${config.cloudAlertsUrl} (device=${config.deviceId}).`);
  const authHeaders = config.ingestApiKey ? { Authorization: `Bearer ${config.ingestApiKey}` } : {};

  while (true) {
    try {
      if (await isReady(config.baseUrl)) {
        const claimUrl = `${config.cloudAlertsUrl}?action=claim&device_id=${encodeURIComponent(config.deviceId)}`;
        const claimRes = await fetch(claimUrl, { headers: authHeaders, signal: AbortSignal.timeout(5000) });
        if (claimRes.ok) {
          const data = await claimRes.json();
          const alert = data?.alert;
          if (alert && alert.id != null) {
            const { status, messageId } = await sendAlert(config, alert);
            await fetch(config.cloudAlertsUrl, {
              method: 'POST',
              headers: { 'Content-Type': 'application/json', ...authHeaders },
              body: JSON.stringify({ action: 'finish', id: alert.id, status, message_id: messageId ?? null }),
              signal: AbortSignal.timeout(5000)
            });
            console.log(`[OpenWA] Cloud alert #${alert.id} (${alert.alert_type}): ${status}.`);
          }
        }
      }
    } catch (error) {
      console.error(`[OpenWA] Gagal memproses antrean cloud: ${error.message}`);
    }
    await delay(TICK_MS);
  }
}

async function main() {
  const config = readConfig(process.env);
  if (config.mode === 'cloud') {
    await runCloudLoop(config);
    return;
  }

  accessSync(config.dbPath);
  const db = new DatabaseSync(config.dbPath);
  db.prepare('SELECT id FROM suara_readings LIMIT 0');
  const queue = createQueue(db, config);
  console.log(`[OpenWA] Memantau ${config.deviceId} dengan ambang ${config.threshold} dBA.`);

  while (true) {
    try {
      queue.scan();
      if (queue.pending(Date.now()) && await isReady(config.baseUrl)) {
        const alert = queue.claim(Date.now());
        if (alert) {
          const { status, messageId } = await sendAlert(config, alert);
          queue.finish(alert.reading_id, status, messageId);
          console.log(`[OpenWA] Peringatan ${alert.reading_id}: ${status}.`);
        }
      }
    } catch (error) {
      console.error(`[OpenWA] Gagal memproses antrean: ${error.message}`);
    }
    await delay(TICK_MS);
  }
}

main().catch(error => {
  console.error(`[OpenWA] ${error.message} Jalankan dashboard lokal atau atur CLOUD_ALERTS_URL.`);
  process.exitCode = 1;
});
