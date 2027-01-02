import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { once } from 'node:events';
import { mkdtempSync, rmSync, rmdirSync } from 'node:fs';
import { createServer } from 'node:http';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { DatabaseSync } from 'node:sqlite';
import test from 'node:test';
import { setTimeout as delay } from 'node:timers/promises';
import { fileURLToPath } from 'node:url';

async function waitFor(check, description) {
  const deadline = Date.now() + 12_000;
  while (Date.now() < deadline) {
    const result = check();
    if (result) return result;
    await delay(50);
  }
  assert.fail(`Timed out waiting for ${description}`);
}

async function stop(child) {
  if (child.exitCode !== null || child.signalCode !== null) return;
  const exited = once(child, 'exit');
  child.kill();
  await exited;
}

async function verifyAlerts(t, lanApi) {
  const directory = mkdtempSync(join(tmpdir(), 'suara-openwa-'));
  const dbPath = join(directory, 'telemetry.sqlite');
  const children = [];
  const requests = [];
  let liveLevel;
  let measurementValid = false;
  let metricPolls = 0;
  let ready = false;
  let fail = false;

  const mock = createServer(async (req, res) => {
    res.setHeader('Content-Type', 'application/json');
    if (req.url === '/api/live') return res.end(JSON.stringify({ laeq: liveLevel }));
    if (req.url === '/api/metrics') {
      metricPolls++;
      return res.end(JSON.stringify({
        laeq: liveLevel ?? 86, measurement_valid: measurementValid, partial: false, seq: 1, timestamp_us: 1000
      }));
    }
    if (req.url === '/api/status') return res.end('{}');
    if (req.url === '/health') return res.end(JSON.stringify({ connected: ready, session: { ready } }));
    if (req.method === 'POST' && req.url === '/api/messages/sendText') {
      let body = '';
      for await (const chunk of req) body += chunk;
      requests.push({ ...JSON.parse(body), key: req.headers['x-api-key'] });
      if (fail) return res.writeHead(500).end('{"outcome":"unknown"}');
      return res.end('{"success":true,"data":"mock-message-id"}');
    }
    res.writeHead(404).end();
  });
  let db;
  t.after(async () => {
    await Promise.all(children.map(stop));
    mock.close();
    db?.close();
    for (const suffix of ['', '-wal', '-shm']) rmSync(dbPath + suffix, { force: true });
    rmdirSync(directory);
  });

  mock.listen(0, '127.0.0.1');
  await once(mock, 'listening');
  const mockUrl = `http://127.0.0.1:${mock.address().port}`;
  function start(script) {
    const path = fileURLToPath(new URL(`../../web/${script}`, import.meta.url));
    const child = spawn(process.execPath, [path], {
      env: {
        ...process.env,
        PORT: '0', ESP32_URL: mockUrl, VERCEL_PUSH_URL: '', SUARA_DB: dbPath,
        ESP32_LAN_API: lanApi,
        DATABASE_URL: '', TIMESCALE_URL: '', POSTGRES_URL: '', POSTGRES_PRISMA_URL: '',
        UPSTASH_REDIS_REST_URL: '', INGEST_API_KEY: 'mock-ingest-key', OPENWA_URL: mockUrl,
        OPENWA_API_KEY: 'mock-wa-key', OPENWA_CHAT_ID: '628100000000@c.us',
        OPENWA_ALERT_THRESHOLD_DBA: '75', OPENWA_ALERT_HYSTERESIS_DBA: '3',
        OPENWA_DEVICE_ID: 'sonometri-esp32s3-01', CLOUD_ALERTS_URL: ''
      },
      stdio: ['ignore', 'pipe', 'pipe'], windowsHide: true
    });
    children.push(child);
    child.logs = '';
    child.stdout.on('data', chunk => { child.logs += chunk; });
    child.stderr.on('data', chunk => { child.logs += chunk; });
    child.on('error', error => { child.logs += error.message; });
    return child;
  }

  const server = start('local-server.mjs');
  const port = await waitFor(() => server.logs.match(/Live Web Dashboard -> http:\/\/localhost:(\d+)/)?.[1],
    'the local dashboard');
  async function ingest(records) {
    const response = await fetch(`http://127.0.0.1:${port}/api/ingest`, {
      method: 'POST',
      headers: { Authorization: 'Bearer mock-ingest-key', 'Content-Type': 'application/json' },
      body: JSON.stringify({ records })
    });
    assert.equal(response.status, 200);
    assert.equal((await response.json()).inserted, records.length);
  }

  db = new DatabaseSync(dbPath, { readOnly: true });
  if (lanApi === 'metrics') {
    await waitFor(() => metricPolls > 0, 'polling of the invalid ESP-IDF measurement');
    assert.equal(db.prepare('SELECT COUNT(*) AS n FROM suara_readings').get().n, 0);
  }
  await ingest([{ laeq_db: 85 }]);
  const firstWorker = start('openwa-alerts.mjs');
  await waitFor(() => firstWorker.logs.includes('Memantau'), 'the SQLite cursor');
  const alerts = db.prepare('SELECT laeq_db, status, message_id FROM suara_openwa_alerts ORDER BY reading_id');
  assert.equal(alerts.all().length, 0);
  liveLevel = 82;
  measurementValid = true;
  await waitFor(() => alerts.all()[0]?.status === 'pending', 'an alert queued from ESP32 polling');
  if (lanApi === 'live') liveLevel = undefined;
  assert.equal(requests.length, 0);

  await stop(firstWorker);
  ready = true;
  start('openwa-alerts.mjs');
  await waitFor(() => alerts.all()[0]?.status === 'accepted', 'acceptance after restarting the worker');
  assert.deepEqual({ to: requests[0].to, key: requests[0].key }, { to: '628100000000@c.us', key: 'mock-wa-key' });
  assert.match(requests[0].content, /LAeq: 82\.0 dBA \(ambang 75 dBA\)/);
  assert.equal(alerts.all()[0].message_id, 'mock-message-id');

  fail = true;
  const now = Date.now();
  await ingest([
    { laeq_db: 71, ts_ms: now - 180_000 },
    { laeq_db: 90, ts_ms: now - 4 },
    { laeq_db: 73, ts_ms: now - 3 },
    { laeq_db: 88, ts_ms: now - 2 },
    { laeq_db: 72, ts_ms: now - 1 },
    { laeq_db: 79, ts_ms: now }
  ]);
  await waitFor(() => alerts.all()[1]?.status === 'unknown', 'the ambiguous send result');
  await delay(2300);
  assert.deepEqual(alerts.all().map(row => [row.laeq_db, row.status]), [[82, 'accepted'], [79, 'unknown']]);
  assert.equal(requests.length, 2);
  assert.equal(db.prepare('SELECT COUNT(*) AS n FROM suara_readings WHERE laeq_db = 82').get().n, 1);
}

test('Arduino V7 polling queues fresh alerts and persists sending state', { timeout: 45_000 },
  t => verifyAlerts(t, 'live'));
test('ESP-IDF polling skips invalid and repeated measurements', { timeout: 45_000 },
  t => verifyAlerts(t, 'metrics'));
