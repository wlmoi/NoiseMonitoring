import { createHash, timingSafeEqual } from 'node:crypto';
import { createServer } from 'node:http';
import { readFileSync } from 'node:fs';
import { isIPv4 } from 'node:net';
import { DatabaseSync } from 'node:sqlite';
import mqtt from 'mqtt';

const device = process.env.SUARA_DEVICE || 'dev_001';
const broker = process.env.MQTT_URL;
const username = process.env.MQTT_USERNAME;
const password = process.env.MQTT_PASSWORD;
const viewer = process.env.DASHBOARD_PASSWORD;
const localTest = process.env.SUARA_LOCAL_TEST === '1';
const lanOrigin = process.env.SUARA_LAN_URL;
const listenHost = process.env.SUARA_LAN_BIND || '127.0.0.1';
function privateIpv4(host) {
  if (!isIPv4(host)) return false;
  const [a, b] = host.split('.').map(Number);
  return a === 10 || (a === 192 && b === 168) || (a === 172 && b >= 16 && b <= 31);
}
if (!/^[a-zA-Z0-9_-]{1,48}$/.test(device) || !viewer || viewer.length < 16) {
  throw new Error('Set a valid SUARA_DEVICE and DASHBOARD_PASSWORD (minimum 16 characters).');
}
if (listenHost !== '127.0.0.1' && !(lanOrigin && privateIpv4(listenHost))) {
  throw new Error('SUARA_LAN_BIND must be a private IPv4 address and needs LAN mode.');
}
let metricsUrl;
if (lanOrigin) {
  if (broker) throw new Error('Set either SUARA_LAN_URL or MQTT_URL.');
  const source = new URL(lanOrigin);
  if (source.protocol !== 'http:' || !privateIpv4(source.hostname) || source.username || source.password ||
      source.pathname !== '/' || source.search || source.hash) {
    throw new Error('SUARA_LAN_URL must be the HTTP origin of the ESP32 on a private IPv4 network.');
  }
  metricsUrl = new URL('/api/metrics', source);
} else {
  if (!broker || !username || !password) throw new Error('Set MQTT_URL, MQTT_USERNAME and MQTT_PASSWORD.');
  const brokerUrl = new URL(broker);
  if (brokerUrl.username || brokerUrl.password ||
      (brokerUrl.protocol !== 'mqtts:' && !(localTest && brokerUrl.protocol === 'mqtt:' && brokerUrl.hostname === '127.0.0.1'))) {
    throw new Error('Use mqtts:// and set credentials through environment variables.');
  }
}

const db = new DatabaseSync(process.env.SUARA_DB || 'suara.sqlite');
db.exec(`
  PRAGMA journal_mode = WAL;
  CREATE TABLE IF NOT EXISTS measurements (
    id INTEGER PRIMARY KEY, device TEXT NOT NULL, seq INTEGER NOT NULL,
    device_us INTEGER NOT NULL, received_ms INTEGER NOT NULL, payload TEXT NOT NULL,
    UNIQUE(device, seq, device_us)
  );
  CREATE INDEX IF NOT EXISTS recent_measurements ON measurements(device, id DESC);
`);
const insert = db.prepare('INSERT OR IGNORE INTO measurements(device,seq,device_us,received_ms,payload) VALUES(?,?,?,?,?)');
const history = db.prepare('SELECT received_ms,payload FROM measurements WHERE device=? ORDER BY id DESC LIMIT ?');
const prune = db.prepare('DELETE FROM measurements WHERE received_ms < ?');
const keepMs = 7 * 86400 * 1000;
prune.run(Date.now() - keepMs);
setInterval(() => prune.run(Date.now() - keepMs), 3600000).unref();

let deviceStatus = 'unknown';
let sourceConnected = false;
const finiteOrNull = value => typeof value === 'number' && Number.isFinite(value) ? value : null;
function saveMeasurement(m) {
  if (!m || typeof m !== 'object' || !Number.isSafeInteger(m.seq) || m.seq < 0 ||
      !Number.isSafeInteger(m.timestamp_us) || m.timestamp_us < 0) return false;
  const point = {
    seq: m.seq,
    epoch_ms: finiteOrNull(m.epoch_ms) || null,
    laeq: finiteOrNull(m.laeq), lzeq: finiteOrNull(m.lzeq), lceq: finiteOrNull(m.lceq),
    interval: ['1s','10s','60s','15m','1h','session'].includes(m.interval) ? m.interval : null,
    partial: m.partial !== false,
    flags: Array.isArray(m.quality_flags) ? m.quality_flags.filter(flag => typeof flag === 'string' && /^[A-Z0-9_]{1,64}$/.test(flag)).slice(0, 30) : []
  };
  insert.run(device, m.seq, m.timestamp_us, Date.now(), JSON.stringify(point));
  return true;
}
if (metricsUrl) {
  async function pollLan() {
    try {
      const response = await fetch(metricsUrl, {signal: AbortSignal.timeout(5000), redirect: 'error'});
      if (!response.ok || !saveMeasurement(await response.json())) throw new Error('ESP32 metrics unavailable');
      sourceConnected = true;
      deviceStatus = 'online';
    } catch {
      sourceConnected = false;
      deviceStatus = 'offline';
    } finally {
      setTimeout(pollLan, 2500).unref();
    }
  }
  void pollLan();
} else {
  const prefix = 'suara/' + device + '/';
  const client = mqtt.connect(broker, { username, password, reconnectPeriod: 3000, rejectUnauthorized: true });
  client.on('connect', () => {
    client.subscribe([prefix + 'measurement', prefix + 'status'], { qos: 1 }, (err, grants) => {
      sourceConnected = !err && Boolean(grants?.every(grant => grant.qos < 128));
      if (!sourceConnected) console.error('MQTT subscription rejected; check reader ACL');
    });
  });
  client.on('close', () => { sourceConnected = false; });
  client.on('error', () => console.error('MQTT connection failed; check hostname, TLS certificate and reader credentials'));
  client.on('message', (topic, bytes) => {
    if (bytes.length > 8192) return;
    let m;
    try { m = JSON.parse(bytes.toString()); } catch { return; }
    if (!m || typeof m !== 'object') return;
    if (topic === prefix + 'status') {
      if (m.status === 'online' || m.status === 'offline') deviceStatus = m.status;
    } else if (topic === prefix + 'measurement' && m.schema_version === 2 && m.device_id === device) {
      saveMeasurement(m);
    }
  });
}

const staticFiles = new Map([
  ['/', ['text/html; charset=utf-8', 'index.html']],
  ['/styles.css', ['text/css; charset=utf-8', 'styles.css']],
  ['/app.js', ['text/javascript; charset=utf-8', 'app.js']]
].map(([route, [type, file]]) => [route, { type, body: readFileSync(new URL('./public/' + file, import.meta.url)) }]));
const digest = value => createHash('sha256').update(value).digest();
const expected = digest('Basic ' + Buffer.from('viewer:' + viewer).toString('base64'));
const server = createServer((req, res) => {
  res.setHeader('Cache-Control', 'no-store');
  res.setHeader('X-Content-Type-Options', 'nosniff');
  res.setHeader('Content-Security-Policy', "default-src 'self'; frame-ancestors 'none'; base-uri 'none'");
  if (!timingSafeEqual(digest(req.headers.authorization || ''), expected)) {
    res.writeHead(401, { 'WWW-Authenticate': 'Basic realm="SUARA Monitor", charset="UTF-8"' }).end('Authentication required');
    return;
  }
  if (req.method !== 'GET') { res.writeHead(405, { Allow: 'GET' }).end(); return; }
  const path = (req.url || '').split('?')[0];
  if (path === '/api/measurements') {
    const points = history.all(device, 300).reverse().map(row => ({ ...JSON.parse(row.payload), received_ms: row.received_ms }));
    res.writeHead(200, { 'Content-Type': 'application/json' }).end(JSON.stringify({
      device, source: metricsUrl ? "lan" : "mqtt", source_connected: sourceConnected,
      broker_connected: !metricsUrl && sourceConnected, device_status: deviceStatus, points
    }));
    return;
  }
  const asset = staticFiles.get(path);
  if (!asset) { res.writeHead(404).end(); return; }
  res.writeHead(200, { 'Content-Type': asset.type }).end(asset.body);
});
server.listen(Number(process.env.PORT || 8080), listenHost, () => console.log('SUARA dashboard listening on ' + listenHost));
