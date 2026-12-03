const byId = id => document.getElementById(id);
const canvas = byId('chart');
let points = [];
const displayTime = ms => new Date(ms).toLocaleTimeString('id-ID');
const displayLevel = v => Number.isFinite(v) ? v.toFixed(1) : '—';
const badFlags = new Set(['SAMPLE_LOSS','DIGITAL_CLIPPING','DMA_OVERRUN','INSUFFICIENT_COVERAGE']);
const usable = p => Number.isFinite(p.laeq) && !p.partial && !p.flags.some(flag => badFlags.has(flag));

function draw() {
  const w = canvas.clientWidth, h = canvas.clientHeight;
  const ratio = window.devicePixelRatio || 1;
  canvas.width = w * ratio;
  canvas.height = h * ratio;
  const ctx = canvas.getContext('2d');
  ctx.scale(ratio, ratio);
  ctx.font = '13px system-ui';
  ctx.fillStyle = '#aebed0';
  const valid = points.filter(usable);
  if (!valid.length) {
    const label = points.length ? 'Data masuk, tren menunggu sampel yang lolos pemeriksaan.' : 'Menunggu data ESP32.';
    const words = label.split(' ');
    let line = '', y = 94;
    for (const word of words) {
      if (ctx.measureText(line + word).width > w - 20) { ctx.fillText(line, 6, y); line = ''; y += 21; }
      line += word + ' ';
    }
    ctx.fillText(line, 6, y);
    return;
  }
  const values = valid.map(p => p.laeq);
  const lo = Math.floor((Math.min(...values) - 1) / 5) * 5;
  const hi = Math.ceil((Math.max(...values) + 1) / 5) * 5;
  const top = 18, left = 36, right = w - 12, bottom = h - 30;
  const start = points[0].received_ms, end = points.at(-1).received_ms;
  const x = t => left + (t - start) / Math.max(1, end - start) * (right - left);
  const y = value => bottom - (value - lo) / (hi - lo) * (bottom - top);
  for (let i = 0; i <= 4; i++) {
    const v = lo + i * (hi - lo) / 4;
    const lineY = y(v);
    ctx.strokeStyle = '#334457';
    ctx.beginPath();
    ctx.moveTo(left, lineY);
    ctx.lineTo(right, lineY);
    ctx.stroke();
    ctx.fillText(v.toFixed(0), 0, lineY + 4);
  }
  ctx.fillText(displayTime(start), left, h - 6);
  if (end !== start && right - left > 130) ctx.fillText(displayTime(end), right - 55, h - 6);
  ctx.strokeStyle = ctx.fillStyle = '#70dfcf';
  ctx.lineWidth = 2;
  let previous = null;
  for (const p of points) {
    if (!usable(p)) { previous = null; continue; }
    const px = x(p.received_ms), py = y(p.laeq);
    if (previous && p.received_ms - previous.received_ms < 10000) {
      ctx.beginPath(); ctx.moveTo(x(previous.received_ms), y(previous.laeq)); ctx.lineTo(px, py); ctx.stroke();
    }
    ctx.fillRect(px - 2, py - 2, 4, 4);
    previous = p;
  }
}
async function refresh() {
  try {
    const response = await fetch('/api/measurements');
    if (!response.ok) throw new Error('request failed');
    const payload = await response.json();
    points = payload.points;
    const latest = points.at(-1);
    const fresh = latest && Date.now() - latest.received_ms < 15000;
    const connected = payload.source_connected ?? payload.broker_connected;
    const online = Boolean(connected && fresh && payload.device_status !== 'offline');
    byId('status').textContent = online ? 'Data masuk' : !connected ? (payload.source === 'lan' ? 'ESP32 tidak terjangkau' : 'Broker terputus') : latest ? 'Data terakhir tersimpan' : 'Menunggu ESP32';
    byId('status').dataset.live = online;
    byId('device').textContent = 'Perangkat ' + payload.device;
    for (const id of ['laeq','lzeq','lceq']) byId(id).textContent = displayLevel(latest?.[id]);
    byId('interval').textContent = latest ? 'Interval ' + (latest.interval || 'tidak diketahui') + ' | diterima ' + displayTime(latest.received_ms) : 'Menunggu data perangkat';
    byId('quality').textContent = latest ? [latest.partial ? 'Interval belum lengkap' : '', ...latest.flags].filter(Boolean).map(s => s.replaceAll('_',' ')).join(', ') || 'Tidak ada penanda kualitas' : 'Menunggu data perangkat.';
    byId('chart-info').textContent = points.length + ' paket tersimpan ditampilkan. Grafik melewati interval dengan clipping atau kehilangan sampel.';
    byId('csv').disabled = !points.length;
    draw();
  } catch {
    byId('status').textContent = 'Server tidak dapat dijangkau';
    byId('status').dataset.live = false;
  } finally {
    setTimeout(refresh, 2000);
  }
}
byId('csv').addEventListener('click', () => {
  const rows = ['received_at_utc,seq,laeq_dba,lzeq_dbz,lceq_dbc,interval,partial,quality_flags'];
  for (const p of points) rows.push([new Date(p.received_ms).toISOString(),p.seq,p.laeq,p.lzeq,p.lceq,p.interval,p.partial,p.flags.join('|')].join(','));
  const url = URL.createObjectURL(new Blob([rows.join('\n')], {type:'text/csv'}));
  const link = document.createElement('a');
  link.href = url; link.download = 'suara-telemetri.csv'; link.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
});
window.addEventListener('resize', draw);
refresh();
