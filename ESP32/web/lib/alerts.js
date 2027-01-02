import { timingSafeEqual, createHash } from 'node:crypto';
import { getDbHandles, getLatestLocationFull, normalizeDeviceIdPublic } from './store.js';

const MAX_READING_AGE_MS = 120_000;
const ALERT_LIFETIME_MS = 300_000;
const SEND_TIMEOUT_MS = 8_000;
const THEFT_COOLDOWN_MS = 15 * 60_000;
const DASHBOARD_URL = 'https://sonometri.vercel.app/';

function sha256Buf(str) {
  return createHash('sha256').update(String(str || '')).digest();
}

export function verifyAlertAdminToken(authHeader, env = process.env) {
  const expected = String(env.SONOMETRI_ALERT_KEY || env.ALERT_ADMIN_KEY || env.INGEST_API_KEY || '').trim();
  if (!expected) return true;
  const raw = String(authHeader || '');
  const token = raw.startsWith('Bearer ') ? raw.slice(7).trim() : raw.trim();
  if (!token) return false;
  return timingSafeEqual(sha256Buf(token), sha256Buf(expected));
}

export function formatSonometriNodeLabel(deviceId) {
  const norm = normalizeDeviceIdPublic(deviceId || 'sonometri-esp32s3-01');
  if (norm === 'sonometri-esp32s3-01') return 'SONOMETRI Node-1 (sonometri-esp32s3-01)';
  if (norm === 'sonometri-rpi4-01' || norm === 'sonometri-esp32s3-02') return 'SONOMETRI Node-2 (sonometri-esp32s3-02)';
  if (norm === 'sonometri-esp32s3-03') return 'SONOMETRI Node-3 (sonometri-esp32s3-03)';
  return `SONOMETRI (${norm})`;
}

export function getAlertConfig(env = process.env) {
  const thresholdRaw = Number(env.ALERT_NOISE_THRESHOLD_DBA ?? env.OPENWA_ALERT_THRESHOLD_DBA ?? 75);
  const hysteresisRaw = Number(env.ALERT_NOISE_HYSTERESIS_DBA ?? env.OPENWA_ALERT_HYSTERESIS_DBA ?? 3);
  const threshold = Number.isFinite(thresholdRaw) && thresholdRaw >= 0 && thresholdRaw <= 150 ? thresholdRaw : 75;
  const hysteresis = Number.isFinite(hysteresisRaw) && hysteresisRaw > 0 && hysteresisRaw <= 20 ? hysteresisRaw : 3;

  // Multi-recipient CallMeBot: CALLMEBOT_RECIPIENTS="62822...:key1,62812...:key2" (plus legacy single CALLMEBOT_PHONE + CALLMEBOT_APIKEY)
  const callmebotBase = String(env.CALLMEBOT_URL || 'https://api.callmebot.com/whatsapp.php').trim();
  const callmebotList = [];
  const multiCmb = String(env.CALLMEBOT_RECIPIENTS || '').trim();
  if (multiCmb) {
    for (const entry of multiCmb.split(/[,;\n]+/)) {
      const [rawP, rawK] = entry.split(':').map(s => (s || '').trim());
      const p = normalizeIdPhone(rawP);
      if (p && rawK) callmebotList.push({ phone: p, apikey: rawK, baseUrl: callmebotBase });
    }
  }
  const singlePhone = normalizeIdPhone(env.CALLMEBOT_PHONE || env.ALERT_WA_PHONE || '');
  const singleKey = String(env.CALLMEBOT_APIKEY || '').trim();
  if (singlePhone && singleKey && !callmebotList.some(x => x.phone === singlePhone)) {
    callmebotList.push({ phone: singlePhone, apikey: singleKey, baseUrl: callmebotBase });
  }

  // Multi-recipient Telegram: TELEGRAM_CHAT_ID="12345,67890" or single Group ID "-100..."
  const telegramToken = String(env.TELEGRAM_BOT_TOKEN || '').trim();
  const telegramChatIds = String(env.TELEGRAM_CHAT_ID || '').split(/[,;\n]+/).map(s => s.trim()).filter(Boolean);
  const telegramBase = String(env.TELEGRAM_API_BASE || 'https://api.telegram.org').trim().replace(/\/$/, '');

  // ntfy.sh natively broadcasts to unlimited subscribers on the same private SONOMETRI topic
  const ntfyTopic = String(env.SONOMETRI_NTFY_TOPIC || env.NTFY_TOPIC || '').trim();
  const ntfyBase = String(env.SONOMETRI_NTFY_URL || env.NTFY_URL || 'https://ntfy.sh').trim().replace(/\/$/, '');
  const ntfyToken = String(env.SONOMETRI_NTFY_TOKEN || env.NTFY_TOKEN || '').trim();

  // Multi-recipient generic HTTP WA Gateway: ALERT_WA_TO="62822...,62812..."
  const waGatewayUrl = String(env.WA_GATEWAY_URL || '').trim();
  const waGatewayToken = String(env.WA_GATEWAY_TOKEN || '').trim();
  const waGatewayTargets = String(env.ALERT_WA_TO || env.OPENWA_CHAT_ID || singlePhone || '')
    .split(/[,;\n]+/).map(s => s.trim()).filter(Boolean);

  return {
    enabled: String(env.ALERTS_ENABLED ?? 'true').toLowerCase() !== 'false',
    threshold,
    hysteresis,
    callmebotList,
    callmebot: callmebotList[0] || null,
    telegram: (telegramToken && telegramChatIds.length > 0)
      ? { token: telegramToken, chatIds: telegramChatIds, baseUrl: telegramBase }
      : null,
    ntfy: ntfyTopic
      ? { topic: ntfyTopic, baseUrl: ntfyBase, token: ntfyToken }
      : null,
    waGateway: (waGatewayUrl && waGatewayTargets.length > 0)
      ? { url: waGatewayUrl, token: waGatewayToken, targets: waGatewayTargets }
      : null
  };
}

export function normalizeIdPhone(raw) {
  let digits = String(raw || '').replace(/@c\.us$|@g\.us$|@lid$/i, '').replace(/\D+/g, '');
  if (!digits) return '';
  if (digits.startsWith('0')) digits = '62' + digits.slice(1);
  return digits;
}

export function getConfiguredChannelNames(cfg = getAlertConfig()) {
  const names = [];
  if (cfg.callmebotList && cfg.callmebotList.length > 0) {
    names.push(cfg.callmebotList.length > 1 ? `callmebot_whatsapp(${cfg.callmebotList.length})` : 'callmebot_whatsapp');
  }
  if (cfg.telegram) {
    names.push(cfg.telegram.chatIds.length > 1 ? `telegram_bot(${cfg.telegram.chatIds.length})` : 'telegram_bot');
  }
  if (cfg.ntfy) names.push('ntfy_push');
  if (cfg.waGateway) {
    names.push(cfg.waGateway.targets.length > 1 ? `wa_http_gateway(${cfg.waGateway.targets.length})` : 'wa_http_gateway');
  }
  return names;
}

function formatWibTime(tsMs) {
  return new Intl.DateTimeFormat('id-ID', {
    dateStyle: 'medium',
    timeStyle: 'medium',
    timeZone: 'Asia/Jakarta'
  }).format(Number(tsMs) || Date.now());
}

function buildNoiseAlertText(deviceId, laeqDb, thresholdDb, tsMs, city) {
  const locLine = city ? `\nLokasi: ${city}` : '';
  return `SONOMETRI | Peringatan Kebisingan\nNode: ${formatSonometriNodeLabel(deviceId)}\nLAeq: ${Number(laeqDb).toFixed(1)} dBA (ambang ${thresholdDb} dBA)${locLine}\nWaktu: ${formatWibTime(tsMs)} WIB\nDashboard: ${DASHBOARD_URL}`;
}

function buildTheftAlertText(deviceId, sec, loc, tsMs) {
  const label = sec.status === 'ALERT_TAMPER' ? 'Guncangan & Offline (Indikasi Tamper)' : 'Perangkat Berpindah Keluar Geofence';
  const liveCoord = loc?.live ? `${Number(loc.live.lat).toFixed(5)}, ${Number(loc.live.lon).toFixed(5)}` : `${Number(loc?.lat || 0).toFixed(5)}, ${Number(loc?.lon || 0).toFixed(5)}`;
  const anchorCity = loc?.anchor?.city || loc?.city || 'Anchor';
  return `SONOMETRI | ALERT ANTI-THEFT\nNode: ${formatSonometriNodeLabel(deviceId)}\nStatus: ${label}\nDetail: ${sec.note || sec.status}\nAnchor: ${anchorCity}\nPosisi Live: ${liveCoord}\nWaktu: ${formatWibTime(tsMs)} WIB\nDashboard: ${DASHBOARD_URL}`;
}

async function readCursor(deviceId) {
  const { pg, sqliteDb } = await getDbHandles();
  if (pg) {
    await pg.query(
      `INSERT INTO suara_alert_cursor (device_id) VALUES ($1) ON CONFLICT (device_id) DO NOTHING`,
      [deviceId]
    );
    const r = await pg.query(
      `SELECT device_id, above_noise, last_ts_ms, last_security_status, last_theft_alert_ms
         FROM suara_alert_cursor WHERE device_id = $1`,
      [deviceId]
    );
    const row = r.rows[0];
    return {
      above_noise: Boolean(row?.above_noise),
      last_ts_ms: Number(row?.last_ts_ms || 0),
      last_security_status: String(row?.last_security_status || 'UNARMED'),
      last_theft_alert_ms: Number(row?.last_theft_alert_ms || 0)
    };
  }
  if (sqliteDb) {
    sqliteDb.prepare(`INSERT OR IGNORE INTO suara_alert_cursor (device_id) VALUES (?)`).run(deviceId);
    const row = sqliteDb.prepare(
      `SELECT device_id, above_noise, last_ts_ms, last_security_status, last_theft_alert_ms
         FROM suara_alert_cursor WHERE device_id = ?`
    ).get(deviceId);
    return {
      above_noise: Boolean(row?.above_noise),
      last_ts_ms: Number(row?.last_ts_ms || 0),
      last_security_status: String(row?.last_security_status || 'UNARMED'),
      last_theft_alert_ms: Number(row?.last_theft_alert_ms || 0)
    };
  }
  return { above_noise: false, last_ts_ms: 0, last_security_status: 'UNARMED', last_theft_alert_ms: 0 };
}

async function writeCursor(deviceId, cur) {
  const { pg, sqliteDb } = await getDbHandles();
  const nowIso = new Date().toISOString();
  if (pg) {
    await pg.query(
      `UPDATE suara_alert_cursor
          SET above_noise = $2, last_ts_ms = $3, last_security_status = $4,
              last_theft_alert_ms = $5, updated_at = NOW()
        WHERE device_id = $1`,
      [deviceId, Boolean(cur.above_noise), cur.last_ts_ms, cur.last_security_status, cur.last_theft_alert_ms]
    );
  } else if (sqliteDb) {
    sqliteDb.prepare(
      `UPDATE suara_alert_cursor
          SET above_noise = ?, last_ts_ms = ?, last_security_status = ?,
              last_theft_alert_ms = ?, updated_at = ?
        WHERE device_id = ?`
    ).run(cur.above_noise ? 1 : 0, cur.last_ts_ms, cur.last_security_status, cur.last_theft_alert_ms, nowIso, deviceId);
  }
}

async function enqueueAlertRow({ device_id, alert_type, ts_ms, laeq_db, threshold_db, message_text }) {
  const { pg, sqliteDb } = await getDbHandles();
  const nowIso = new Date().toISOString();
  if (pg) {
    const res = await pg.query(
      `INSERT INTO suara_alert_queue (device_id, alert_type, ts_ms, laeq_db, threshold_db, message_text, status, try_after_ms)
       VALUES ($1,$2,$3,$4,$5,$6,'pending',0)
       RETURNING id, device_id, alert_type, ts_ms, laeq_db, threshold_db, message_text, status`,
      [device_id, alert_type, ts_ms, laeq_db ?? null, threshold_db ?? null, message_text]
    );
    return res.rows[0];
  }
  if (sqliteDb) {
    const info = sqliteDb.prepare(
      `INSERT INTO suara_alert_queue (device_id, alert_type, ts_ms, laeq_db, threshold_db, message_text, status, try_after_ms, created_at)
       VALUES (?,?,?,?,?,?,'pending',0,?)`
    ).run(device_id, alert_type, ts_ms, laeq_db ?? null, threshold_db ?? null, message_text, nowIso);
    return {
      id: Number(info.lastInsertRowid),
      device_id, alert_type, ts_ms, laeq_db, threshold_db, message_text, status: 'pending'
    };
  }
  return { id: Date.now(), device_id, alert_type, ts_ms, laeq_db, threshold_db, message_text, status: 'pending' };
}

async function updateAlertRowStatus(id, status, messageId = null) {
  const { pg, sqliteDb } = await getDbHandles();
  const tryAfter = Date.now() + 10_000;
  if (pg) {
    await pg.query(
      `UPDATE suara_alert_queue SET status = $2, try_after_ms = $3, message_id = COALESCE($4, message_id) WHERE id = $1`,
      [id, status, tryAfter, messageId]
    );
  } else if (sqliteDb) {
    sqliteDb.prepare(
      `UPDATE suara_alert_queue SET status = ?, try_after_ms = ?, message_id = COALESCE(?, message_id) WHERE id = ?`
    ).run(status, tryAfter, messageId, id);
  }
}

export async function dispatchToCloudChannels(alert, cfg = getAlertConfig()) {
  const channels = getConfiguredChannelNames(cfg);
  if (channels.length === 0) {
    return { attempted: false, status: 'pending', results: [] };
  }

  const jobs = [];

  for (const cmb of (cfg.callmebotList || [])) {
    jobs.push((async () => {
      try {
        const u = new URL(cmb.baseUrl);
        u.searchParams.set('phone', cmb.phone);
        u.searchParams.set('text', alert.message_text);
        u.searchParams.set('apikey', cmb.apikey);
        const res = await fetch(u, { signal: AbortSignal.timeout(SEND_TIMEOUT_MS) });
        const body = await res.text().catch(() => '');
        const ok = res.ok && !/invalid|error|expired/i.test(body);
        return { channel: 'callmebot_whatsapp', ok, code: res.status, id: ok ? `cmb:${cmb.phone.slice(-4)}:${res.status}` : null };
      } catch (err) {
        return { channel: 'callmebot_whatsapp', ok: false, error: String(err?.message || err) };
      }
    })());
  }

  if (cfg.telegram) {
    for (const chatId of cfg.telegram.chatIds) {
      jobs.push((async () => {
        try {
          const res = await fetch(`${cfg.telegram.baseUrl}/bot${cfg.telegram.token}/sendMessage`, {
            method: 'POST',
            headers: { 'Content-Type': 'application/json' },
            body: JSON.stringify({ chat_id: chatId, text: alert.message_text }),
            signal: AbortSignal.timeout(SEND_TIMEOUT_MS)
          });
          const j = await res.json().catch(() => null);
          const ok = res.ok && j?.ok === true;
          return { channel: 'telegram_bot', ok, code: res.status, id: ok ? `tg:${j.result?.message_id}` : null };
        } catch (err) {
          return { channel: 'telegram_bot', ok: false, error: String(err?.message || err) };
        }
      })());
    }
  }

  if (cfg.ntfy) {
    jobs.push((async () => {
      try {
        const isNoise = alert.alert_type === 'NOISE_HIGH';
        const isTest = alert.alert_type === 'TEST';
        const headers = {
          'Title': isTest
            ? 'SONOMETRI | Test Koneksi Alert'
            : (isNoise ? 'SONOMETRI | Peringatan Kebisingan' : 'SONOMETRI | ALERT ANTI-THEFT'),
          'Priority': isTest ? '3' : (isNoise ? '4' : '5'),
          'Tags': isTest ? 'white_check_mark,loudspeaker' : (isNoise ? 'loud_sound,warning' : 'rotating_light,shield'),
          'Click': DASHBOARD_URL
        };
        if (cfg.ntfy.token) headers['Authorization'] = `Bearer ${cfg.ntfy.token}`;
        const res = await fetch(`${cfg.ntfy.baseUrl}/${encodeURIComponent(cfg.ntfy.topic)}`, {
          method: 'POST',
          headers,
          body: alert.message_text,
          signal: AbortSignal.timeout(SEND_TIMEOUT_MS)
        });
        const j = await res.json().catch(() => null);
        return { channel: 'ntfy_push', ok: res.ok, code: res.status, id: res.ok ? `ntfy:${j?.id || res.status}` : null };
      } catch (err) {
        return { channel: 'ntfy_push', ok: false, error: String(err?.message || err) };
      }
    })());
  }

  if (cfg.waGateway) {
    for (const target of cfg.waGateway.targets) {
      jobs.push((async () => {
        try {
          const headers = { 'Content-Type': 'application/json' };
          if (cfg.waGateway.token) {
            headers['Authorization'] = `Bearer ${cfg.waGateway.token}`;
            headers['X-API-Key'] = cfg.waGateway.token;
          }
          const res = await fetch(cfg.waGateway.url, {
            method: 'POST',
            headers,
            body: JSON.stringify({ to: target, target, content: alert.message_text, message: alert.message_text }),
            signal: AbortSignal.timeout(SEND_TIMEOUT_MS)
          });
          const j = await res.json().catch(() => null);
          const ok = res.ok && j?.success !== false && j?.status !== false;
          return { channel: 'wa_http_gateway', ok, code: res.status, id: ok ? `gw:${j?.data || j?.id || res.status}` : null };
        } catch (err) {
          return { channel: 'wa_http_gateway', ok: false, error: String(err?.message || err) };
        }
      })());
    }
  }

  const results = await Promise.all(jobs);
  const okList = results.filter(r => r.ok);
  if (okList.length > 0) {
    const msgId = okList.map(r => r.id || r.channel).join(',');
    await updateAlertRowStatus(alert.id, 'accepted', msgId);
    return { attempted: true, status: 'accepted', messageId: msgId, results };
  }
  // Keep status 'pending' so OpenWA worker or retry can still deliver it!
  await updateAlertRowStatus(alert.id, 'pending', null);
  return { attempted: true, status: 'pending', results };
}

export async function evaluateAndDispatchAlerts(readings, env = process.env) {
  const cfg = getAlertConfig(env);
  if (!cfg.enabled) return [];
  const list = Array.isArray(readings) ? readings : [readings];
  const now = Date.now();
  const emitted = [];

  for (const raw of list) {
    if (!raw || typeof raw !== 'object') continue;
    const deviceId = normalizeDeviceIdPublic(raw.device_id || 'sonometri-esp32s3-01');
    const laeq = Number(raw.laeq_db);
    const tsMs = raw.ts_ms ? Number(raw.ts_ms) : (raw.recorded_at ? Date.parse(raw.recorded_at) : now);
    if (!Number.isFinite(tsMs) || tsMs < now - MAX_READING_AGE_MS || tsMs > now + 60_000) continue;

    const cur = await readCursor(deviceId);
    let dirty = false;

    // 1. Noise Threshold Alert with Hysteresis (exact PR #3 state machine)
    if (Number.isFinite(laeq) && laeq > -90 && tsMs > cur.last_ts_ms) {
      cur.last_ts_ms = tsMs;
      dirty = true;
      if (!cur.above_noise && laeq >= cfg.threshold) {
        cur.above_noise = true;
        const text = buildNoiseAlertText(deviceId, laeq, cfg.threshold, tsMs, raw.geo_city || '');
        const row = await enqueueAlertRow({
          device_id: deviceId,
          alert_type: 'NOISE_HIGH',
          ts_ms: tsMs,
          laeq_db: laeq,
          threshold_db: cfg.threshold,
          message_text: text
        });
        const delivery = await dispatchToCloudChannels(row, cfg);
        emitted.push({ ...row, status: delivery.status, delivery });
      } else if (cur.above_noise && laeq <= (cfg.threshold - cfg.hysteresis)) {
        cur.above_noise = false;
      }
    }

    // 2. Anti-Theft Geofence / Tamper Alert (fires once per breach transition or after cooldown)
    try {
      const loc = await getLatestLocationFull(deviceId);
      const sec = loc?.security;
      if (sec && sec.armed) {
        const isTheftNow = (sec.status === 'ALERT_MOVED' || sec.status === 'ALERT_TAMPER');
        const wasTheft = (cur.last_security_status === 'ALERT_MOVED' || cur.last_security_status === 'ALERT_TAMPER');
        const cooldownElapsed = (now - cur.last_theft_alert_ms) >= THEFT_COOLDOWN_MS;
        if (isTheftNow && (!wasTheft || cooldownElapsed)) {
          cur.last_security_status = sec.status;
          cur.last_theft_alert_ms = now;
          dirty = true;
          const text = buildTheftAlertText(deviceId, sec, loc, tsMs);
          const row = await enqueueAlertRow({
            device_id: deviceId,
            alert_type: sec.status === 'ALERT_TAMPER' ? 'THEFT_TAMPER' : 'THEFT_MOVED',
            ts_ms: tsMs,
            laeq_db: Number.isFinite(laeq) ? laeq : null,
            threshold_db: sec.radius_m || 250,
            message_text: text
          });
          const delivery = await dispatchToCloudChannels(row, cfg);
          emitted.push({ ...row, status: delivery.status, delivery });
        } else if (!isTheftNow && cur.last_security_status !== sec.status) {
          cur.last_security_status = sec.status;
          dirty = true;
        }
      }
    } catch {}

    if (dirty) {
      await writeCursor(deviceId, cur);
    }
  }

  return emitted;
}

export async function claimPendingCloudAlert(deviceId = 'all') {
  const { pg, sqliteDb } = await getDbHandles();
  const now = Date.now();
  const minTs = now - ALERT_LIFETIME_MS;
  const staleSendingMs = now - 3 * SEND_TIMEOUT_MS;
  const filterAll = !deviceId || String(deviceId).toLowerCase() === 'all';
  const normDev = filterAll ? null : normalizeDeviceIdPublic(deviceId);

  if (pg) {
    await pg.query(`UPDATE suara_alert_queue SET status = 'expired' WHERE status = 'pending' AND ts_ms < $1`, [minTs]);
    await pg.query(`UPDATE suara_alert_queue SET status = 'unknown' WHERE status = 'sending' AND claimed_at_ms < $1`, [staleSendingMs]);
    const res = normDev
      ? await pg.query(
          `UPDATE suara_alert_queue
              SET status = 'sending', claimed_at_ms = $1
            WHERE id = (
              SELECT id FROM suara_alert_queue
               WHERE device_id = $2 AND status = 'pending' AND try_after_ms <= $1 AND ts_ms >= $3
               ORDER BY id ASC LIMIT 1
            )
            RETURNING id, device_id, alert_type, ts_ms, laeq_db, threshold_db, message_text, status`,
          [now, normDev, minTs]
        )
      : await pg.query(
          `UPDATE suara_alert_queue
              SET status = 'sending', claimed_at_ms = $1
            WHERE id = (
              SELECT id FROM suara_alert_queue
               WHERE status = 'pending' AND try_after_ms <= $1 AND ts_ms >= $2
               ORDER BY id ASC LIMIT 1
            )
            RETURNING id, device_id, alert_type, ts_ms, laeq_db, threshold_db, message_text, status`,
          [now, minTs]
        );
    return res.rows[0] || null;
  }

  if (sqliteDb) {
    sqliteDb.prepare(`UPDATE suara_alert_queue SET status = 'expired' WHERE status = 'pending' AND ts_ms < ?`).run(minTs);
    sqliteDb.prepare(`UPDATE suara_alert_queue SET status = 'unknown' WHERE status = 'sending' AND claimed_at_ms < ?`).run(staleSendingMs);
    const row = normDev
      ? sqliteDb.prepare(
          `UPDATE suara_alert_queue SET status = 'sending', claimed_at_ms = ?
            WHERE id = (
              SELECT id FROM suara_alert_queue
               WHERE device_id = ? AND status = 'pending' AND try_after_ms <= ? AND ts_ms >= ?
               ORDER BY id ASC LIMIT 1
            ) RETURNING id, device_id, alert_type, ts_ms, laeq_db, threshold_db, message_text, status`
        ).get(now, normDev, now, minTs)
      : sqliteDb.prepare(
          `UPDATE suara_alert_queue SET status = 'sending', claimed_at_ms = ?
            WHERE id = (
              SELECT id FROM suara_alert_queue
               WHERE status = 'pending' AND try_after_ms <= ? AND ts_ms >= ?
               ORDER BY id ASC LIMIT 1
            ) RETURNING id, device_id, alert_type, ts_ms, laeq_db, threshold_db, message_text, status`
        ).get(now, now, minTs);
    return row || null;
  }

  return null;
}

export async function finishCloudAlert(id, status, messageId = null) {
  const allowed = new Set(['accepted', 'pending', 'failed', 'unknown']);
  const safeStatus = allowed.has(status) ? status : 'unknown';
  await updateAlertRowStatus(Number(id), safeStatus, messageId);
  return { id: Number(id), status: safeStatus, message_id: messageId };
}

export async function listAlertsStatus(limit = 20, env = process.env) {
  const cfg = getAlertConfig(env);
  const { pg, sqliteDb } = await getDbHandles();
  const maxRows = Math.min(50, Math.max(1, Number(limit) || 20));
  let recent = [];
  if (pg) {
    const res = await pg.query(
      `SELECT id, device_id, alert_type, ts_ms, laeq_db, threshold_db, status, message_id, created_at
         FROM suara_alert_queue ORDER BY id DESC LIMIT $1`,
      [maxRows]
    );
    recent = res.rows;
  } else if (sqliteDb) {
    recent = sqliteDb.prepare(
      `SELECT id, device_id, alert_type, ts_ms, laeq_db, threshold_db, status, message_id, created_at
         FROM suara_alert_queue ORDER BY id DESC LIMIT ?`
    ).all(maxRows);
  }
  return {
    enabled: cfg.enabled,
    threshold_dba: cfg.threshold,
    hysteresis_dba: cfg.hysteresis,
    configured_channels: getConfiguredChannelNames(cfg),
    openwa_pull_supported: true,
    recent_alerts: recent
  };
}

export async function sendTestAlert({ device_id = 'sonometri-esp32s3-01', message = '' } = {}, env = process.env) {
  const cfg = getAlertConfig(env);
  const dev = normalizeDeviceIdPublic(device_id);
  const now = Date.now();
  const text = String(message || '').trim() ||
    `SONOMETRI | Test Koneksi Alert\nNode: ${formatSonometriNodeLabel(dev)}\nStatus: Backend Alert Queue Aktif (Noise + Anti-Theft Rp 0)\nWaktu: ${formatWibTime(now)} WIB\nDashboard: ${DASHBOARD_URL}`;
  const row = await enqueueAlertRow({
    device_id: dev,
    alert_type: 'TEST',
    ts_ms: now,
    laeq_db: null,
    threshold_db: cfg.threshold,
    message_text: text
  });
  const delivery = await dispatchToCloudChannels(row, cfg);
  return { alert: { ...row, status: delivery.status }, delivery };
}
