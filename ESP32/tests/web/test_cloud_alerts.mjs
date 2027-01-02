import assert from 'node:assert/strict';
import { createServer } from 'node:http';
import { once } from 'node:events';
import { mkdtempSync, rmSync, rmdirSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import test from 'node:test';

// Force pure local SQLite mode for deterministic offline testing
process.env.DATABASE_URL = '';
process.env.POSTGRES_URL = '';
process.env.TIMESCALE_URL = '';
process.env.POSTGRES_PRISMA_URL = '';

const { initLocalSqlite, insertReadings, saveGpsCalibrationAnchor, getDbHandles } = await import('../../web/lib/store.js');
const {
  evaluateAndDispatchAlerts,
  claimPendingCloudAlert,
  finishCloudAlert,
  listAlertsStatus,
  verifyAlertAdminToken,
  formatSonometriNodeLabel
} = await import('../../web/lib/alerts.js');

test('Unified Cloud Alert Engine: Noise Hysteresis + Anti-Theft + CallMeBot/Telegram/ntfy + OpenWA Claim', async t => {
  const dir = mkdtempSync(join(tmpdir(), 'sonometri-alerts-'));
  const dbPath = join(dir, 'alerts_test.sqlite');
  const delivered = [];

  const mock = createServer(async (req, res) => {
    const u = new URL(req.url, 'http://127.0.0.1');
    let body = '';
    for await (const c of req) body += c;
    if (u.pathname === '/whatsapp.php') {
      delivered.push({ channel: 'callmebot', phone: u.searchParams.get('phone'), text: u.searchParams.get('text'), key: u.searchParams.get('apikey') });
      return res.end('Message queued');
    }
    if (u.pathname === '/botTEST_TOKEN/sendMessage') {
      const parsed = JSON.parse(body);
      delivered.push({ channel: 'telegram', chatId: parsed.chat_id, text: parsed.text });
      return res.end(JSON.stringify({ ok: true, result: { message_id: 777 } }));
    }
    if (u.pathname === '/sonometri-alerts') {
      delivered.push({ channel: 'ntfy', title: req.headers.title, click: req.headers.click, text: body });
      return res.end(JSON.stringify({ id: 'ntfy-1' }));
    }
    res.writeHead(404).end();
  });

  t.after(async () => {
    mock.close();
    try { const { sqliteDb } = await getDbHandles(); sqliteDb?.close(); } catch {}
    for (const s of ['', '-wal', '-shm']) try { rmSync(dbPath + s, { force: true }); } catch {}
    try { rmdirSync(dir); } catch {}
  });

  mock.listen(0, '127.0.0.1');
  await once(mock, 'listening');
  const base = `http://127.0.0.1:${mock.address().port}`;

  await initLocalSqlite(dbPath);
  const envCloud = {
    ALERT_NOISE_THRESHOLD_DBA: '75',
    ALERT_NOISE_HYSTERESIS_DBA: '3',
    CALLMEBOT_RECIPIENTS: '081000000001:cmb-key-1,6281000000002:cmb-key-2',
    CALLMEBOT_URL: `${base}/whatsapp.php`,
    TELEGRAM_BOT_TOKEN: 'TEST_TOKEN',
    TELEGRAM_CHAT_ID: '123456,789012',
    TELEGRAM_API_BASE: base,
    NTFY_TOPIC: 'sonometri-alerts',
    NTFY_URL: base
  };

  const t0 = Date.now() - 5000;
  // 1) Cross threshold (>= 75) -> fires once across 2 CallMeBot phones + 2 Telegram chats + 1 ntfy topic = 5 deliveries
  const r1 = await evaluateAndDispatchAlerts([{ device_id: 'sonometri-esp32s3-01', laeq_db: 78.4, ts_ms: t0, geo_city: 'Labtek VIII ITB' }], envCloud);
  assert.equal(r1.length, 1);
  assert.equal(r1[0].status, 'accepted');
  const cmbPhones = delivered.filter(d => d.channel === 'callmebot').map(d => d.phone).sort();
  assert.deepEqual(cmbPhones, ['6281000000001', '6281000000002']);
  assert.equal(delivered.filter(d => d.channel === 'telegram').length, 2);
  assert.equal(delivered.length, 5);

  // 2) Stays at 74.0 (> 72 re-arm) then spikes to 81.0 -> must NOT re-trigger!
  const r2 = await evaluateAndDispatchAlerts([
    { device_id: 'sonometri-esp32s3-01', laeq_db: 74.0, ts_ms: t0 + 1000 },
    { device_id: 'sonometri-esp32s3-01', laeq_db: 81.0, ts_ms: t0 + 2000 }
  ], envCloud);
  assert.equal(r2.length, 0);

  // 3) Drops to 70.0 (<= 72 re-arm), then spikes to 76.5 with NO cloud channels -> stays pending for OpenWA Pull!
  const envOpenWaOnly = { ALERT_NOISE_THRESHOLD_DBA: '75', ALERT_NOISE_HYSTERESIS_DBA: '3' };
  const r3 = await evaluateAndDispatchAlerts([
    { device_id: 'sonometri-esp32s3-01', laeq_db: 70.0, ts_ms: t0 + 3000 },
    { device_id: 'sonometri-esp32s3-01', laeq_db: 76.5, ts_ms: t0 + 4000 }
  ], envOpenWaOnly);
  assert.equal(r3.length, 1);
  assert.equal(r3[0].status, 'pending');

  const claimed = await claimPendingCloudAlert('all');
  assert.ok(claimed && claimed.id === r3[0].id);
  await finishCloudAlert(claimed.id, 'accepted', 'openwa-msg-99');

  // 4) Anti-Theft Geofence Breach -> Anchor at Labtek VIII, live GPS reading 5 km away -> fires THEFT_MOVED!
  await saveGpsCalibrationAnchor({
    device_id: 'sonometri-esp32s3-01',
    lat: -6.89056, lon: 107.61083, accuracy_m: 250, label: 'Labtek VIII ITB', mode: 'manual'
  });
  await insertReadings([{
    device_id: 'sonometri-esp32s3-01',
    laeq_db: 52.0,
    ts_ms: Date.now() - 500,
    recorded_at: new Date(Date.now() - 500).toISOString(),
    geo_lat: -6.93500,
    geo_lon: 107.61083,
    geo_source: 'GPS u-blox Hardware',
    geo_accuracy_m: 10
  }]);
  const r4 = await evaluateAndDispatchAlerts([{ device_id: 'sonometri-esp32s3-01', laeq_db: 52.0, ts_ms: Date.now() }], envCloud);
  assert.equal(r4.length, 1);
  assert.equal(r4[0].alert_type, 'THEFT_MOVED');
  assert.equal(r4[0].status, 'accepted');

  const summary = await listAlertsStatus(10, envCloud);
  assert.equal(summary.recent_alerts.length, 3);
  assert.deepEqual(summary.configured_channels, ['callmebot_whatsapp(2)', 'telegram_bot(2)', 'ntfy_push']);

  // 5) Verify SONOMETRI node branding, ntfy Click URL, and admin Bearer token guard
  const ntfyMsg = delivered.find(d => d.channel === 'ntfy');
  assert.equal(ntfyMsg.click, 'https://sonometri.vercel.app/');
  assert.match(ntfyMsg.text, /SONOMETRI Node-1 \(sonometri-esp32s3-01\)/);
  assert.equal(formatSonometriNodeLabel('sonometri-rpi4-01'), 'SONOMETRI Node-2 (sonometri-esp32s3-02)');
  assert.equal(verifyAlertAdminToken('Bearer secret-sonometri-key', { SONOMETRI_ALERT_KEY: 'secret-sonometri-key' }), true);
  assert.equal(verifyAlertAdminToken('Bearer wrong-key', { SONOMETRI_ALERT_KEY: 'secret-sonometri-key' }), false);
  assert.equal(verifyAlertAdminToken('', { SONOMETRI_ALERT_KEY: 'secret-sonometri-key' }), false);
});
