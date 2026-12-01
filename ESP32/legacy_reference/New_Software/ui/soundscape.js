/* Offline acoustic survey viewer. Only observed coarse cells are displayed. */
'use strict';
const $ = id => document.getElementById(id);
const labels = ['20', '25', '31.5', '40', '50', '63', '80', '100', '125', '160',
  '200', '250', '315', '400', '500', '630', '800', '1k', '1.25k', '1.6k', '2k',
  '2.5k', '3.15k', '4k', '5k', '6.3k', '8k', '10k', '12.5k', '16k', '20k'];
const statuses = ['profile_applied', 'legacy_unverified', 'profile_bypassed_gain',
  'profile_bypassed_range', 'mixed_unverified'];
const svgNS = 'http://www.w3.org/2000/svg';
const finite = v => typeof v === 'number' && Number.isFinite(v);
const level = v => finite(v) && Math.abs(v) <= 200;
let records = [], cells = [], zoom = 1, selected = null;
let loadGeneration = 0;

function normalise(r) {
  if (!r || !Number.isInteger(r.cell_row) || r.cell_row < -45000 || r.cell_row > 44999 ||
      !Number.isInteger(r.cell_column) || r.cell_column < -90000 || r.cell_column > 89999 ||
      !finite(r.end_unix) || !finite(r.duration_sec) || r.duration_sec <= 0 || r.duration_sec > 60 ||
      !r.levels_db || !['A', 'C', 'Z'].every(k => level(r.levels_db[k])) ||
      !Array.isArray(r.bands_db) || r.bands_db.length !== 31 || !r.bands_db.every(level) ||
      typeof r.device !== 'string' || !/^[A-Za-z0-9_-]{1,64}$/.test(r.device) ||
      typeof r.session !== 'string' || !/^[a-f0-9]{32}$/.test(r.session) ||
      !Number.isInteger(r.sequence) || r.sequence < 0 || !statuses.includes(r.calibration_status)) return null;
  // Whitelist nested fields too; extra location/credential fields never enter exports.
  return {
    cell_row: r.cell_row, cell_column: r.cell_column, end_unix: r.end_unix,
    duration_sec: r.duration_sec, levels_db: {A: r.levels_db.A, C: r.levels_db.C, Z: r.levels_db.Z},
    bands_db: [...r.bands_db], device: r.device, calibration_status: r.calibration_status,
    session: r.session, sequence: r.sequence
  };
}

function aggregate(data) {
  const bins = new Map();
  for (const r of data) {
    const key = r.cell_row + ',' + r.cell_column;
    let c = bins.get(key);
    if (!c) {
      c = {row: r.cell_row, column: r.cell_column, duration: 0, count: 0,
        e: {A: 0, C: 0, Z: 0}, b: Array(31).fill(0), applied: 0};
      bins.set(key, c);
    }
    c.duration += r.duration_sec;
    c.count++;
    if (r.calibration_status === 'profile_applied') c.applied++;
    // dB is logarithmic: sum duration-weighted energies, never arithmetic dB values.
    for (const k of ['A', 'C', 'Z']) c.e[k] += r.duration_sec * 10 ** (r.levels_db[k] / 10);
    r.bands_db.forEach((v, i) => c.b[i] += r.duration_sec * 10 ** (v / 10));
  }
  return [...bins.values()].map(c => ({...c,
    levels: Object.fromEntries(['A', 'C', 'Z'].map(k => [k, 10 * Math.log10(c.e[k] / c.duration)])),
    bands: c.b.map(v => 10 * Math.log10(v / c.duration))
  }));
}

function centre(c) {
  return {latitude: Number(((c.row + .5) * .002).toFixed(3)),
    longitude: Number(((c.column + .5) * .002).toFixed(3))};
}

function load(data, rejected = 0) {
  const seen = new Set();
  records = [];
  for (const item of data) {
    const r = normalise(item);
    if (!r) { rejected++; continue; }
    const key = r.session + '/' + r.device + '/' + r.sequence;
    if (!seen.has(key)) { seen.add(key); records.push(r); }
  }
  $('device').replaceChildren(new Option('All devices', ''));
  for (const dev of [...new Set(records.map(r => r.device))].sort()) $('device').add(new Option(dev, dev));
  $('status').textContent = `${records.length} accepted intervals; ${rejected} invalid records excluded.`;
  zoom = 1;
  selected = null;
  $('detail').replaceChildren();
  const message = document.createElement('p');
  message.textContent = 'Select a measured cell to inspect its coverage and spectrum.';
  message.className = 'small';
  $('detail').append(message);
  refresh();
}

function refresh() {
  const start = $('from').value ? Date.parse($('from').value) / 1000 : -Infinity;
  const end = $('to').value ? Date.parse($('to').value) / 1000 : Infinity;
  const filtered = records.filter(r => (!$('device').value || r.device === $('device').value) &&
    r.end_unix >= start && r.end_unix <= end && (!$('calibrated').checked || r.calibration_status === 'profile_applied'));
  cells = aggregate(filtered);
  $('cells').textContent = cells.length;
  $('intervals').textContent = filtered.length;
  $('duration').textContent = (filtered.reduce((s, r) => s + r.duration_sec, 0) / 60).toFixed(1) + ' min';
  $('export').disabled = !cells.length;
  draw();
  table();
  if (selected) {
    const c = cells.find(c => c.row === selected.row && c.column === selected.column);
    if (c) inspect(c);
    else {
      $('detail').replaceChildren();
      const p = document.createElement('p');
      p.textContent = 'Selected cell is outside the current filters.';
      $('detail').append(p);
    }
  }
}

function node(name, attributes = {}) {
  const n = document.createElementNS(svgNS, name);
  for (const [k, v] of Object.entries(attributes)) n.setAttribute(k, v);
  return n;
}

function colour(v) {
  const t = Math.max(0, Math.min(1, (v - 40) / 60));
  const stops = [[23, 124, 128], [145, 190, 145], [232, 194, 104], [206, 102, 60], [148, 45, 78]];
  const p = t * 4, i = Math.min(3, Math.floor(p)), f = p - i;
  return 'rgb(' + stops[i].map((v, k) => Math.round(v + (stops[i + 1][k] - v) * f)).join(',') + ')';
}

function draw() {
  const map = $('map');
  map.replaceChildren();
  // SVG does not implement HTMLElement.hidden; reflect the attribute explicitly.
  const tooMany = cells.length > 2000;
  const filteredEmpty = !cells.length && records.length > 0;
  map.toggleAttribute('hidden', !cells.length || tooMany);
  $('empty').hidden = !!cells.length && !tooMany;
  $('empty').querySelector('h3').textContent = tooMany ? 'Reduce the displayed survey area'
    : filteredEmpty ? 'No measurements match these filters' : 'Your survey will appear here';
  $('empty').querySelector('p').textContent = tooMany
    ? 'More than 2,000 observed cells match these filters. Narrow the device or time range to draw the map. The summary export still includes all filtered cells.'
    : filteredEmpty ? 'Change the device, time range or profile filter to show recorded measurements.'
    : 'Load recorded measurements to display observed cells. Cells are approximately 222 m north/south; east/west distance varies with latitude.';
  if (!cells.length || tooMany) return;
  const minCol = Math.min(...cells.map(c => c.column)), maxCol = Math.max(...cells.map(c => c.column));
  const minRow = Math.min(...cells.map(c => c.row)), maxRow = Math.max(...cells.map(c => c.row));
  const scale = Math.min(730 / (maxCol - minCol + 2), 340 / (maxRow - minRow + 2)) * zoom;
  const cx = (minCol + maxCol) / 2, cy = (minRow + maxRow) / 2;
  for (let x = 60; x < 810; x += 50) map.append(node('path', {d: `M${x} 25V405`, stroke: '#e5edef'}));
  for (let y = 35; y < 410; y += 50) map.append(node('path', {d: `M45 ${y}H820`, stroke: '#e5edef'}));
  const north = node('text', {x: 20, y: 25, fill: '#536774', 'font-size': 12});
  north.textContent = 'N ↑';
  map.append(north);
  const caption = node('text', {x: 45, y: 429, fill: '#536774', 'font-size': 11});
  caption.textContent = 'Approximate cell grid · no locations beyond observed coverage';
  map.append(caption);
  for (const c of cells) {
    const rect = node('rect', {x: 430 + (c.column - cx) * scale - scale / 2,
      y: 215 - (c.row - cy) * scale - scale / 2, width: Math.max(5, scale), height: Math.max(5, scale),
      fill: colour(c.levels[$('metric').value]), class: 'mapcell', tabindex: 0, role: 'button',
      'aria-label': `Measured cell, ${c.levels[$('metric').value].toFixed(1)} dB, ${c.count} intervals`});
    const title = node('title');
    title.textContent = `${c.levels[$('metric').value].toFixed(1)} dB · ${c.count} intervals`;
    rect.append(title);
    rect.onclick = () => inspect(c);
    rect.onkeydown = e => {
      if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); inspect(c); }
    };
    map.append(rect);
  }
}

function table() {
  const body = $('rows');
  body.replaceChildren();
  for (const c of cells.slice(0, 500)) {
    const pos = centre(c), tr = document.createElement('tr');
    for (const value of [`${pos.latitude.toFixed(3)}, ${pos.longitude.toFixed(3)}`,
      c.levels[$('metric').value].toFixed(1) + ' dB', c.count, (c.duration / 60).toFixed(1) + ' min']) {
      const td = document.createElement('td');
      td.textContent = value;
      tr.append(td);
    }
    body.append(tr);
  }
}

function inspect(c) {
  selected = c;
  const detail = $('detail'), h = document.createElement('h3'), pos = centre(c);
  detail.replaceChildren();
  h.textContent = `Cell near ${pos.latitude.toFixed(3)}, ${pos.longitude.toFixed(3)}`;
  detail.append(h);
  const p = document.createElement('p');
  p.className = 'small';
  p.textContent = `LAeq ${c.levels.A.toFixed(1)} dBA · LZeq ${c.levels.Z.toFixed(1)} dBZ · LCeq ${c.levels.C.toFixed(1)} dBC. ` +
    `${c.count} intervals over ${(c.duration / 60).toFixed(1)} observed minutes. Selected profile applied to ${c.applied}/${c.count} intervals.`;
  detail.append(p);
  const chart = node('svg', {viewBox: '0 0 780 170', class: 'spectrum', role: 'img', 'aria-label': 'Third-octave Z-weighted spectrum'});
  const low = Math.min(20, ...c.bands), high = Math.max(100, ...c.bands);
  c.bands.forEach((v, i) => {
    const height = Math.max(1, (v - low) / (high - low) * 120);
    const bar = node('rect', {x: 10 + i * 24, y: 135 - height, width: 18, height,
      fill: i <= 7 || i >= 28 ? '#a88961' : '#177c80'});
    const title = node('title');
    title.textContent = `${labels[i]} Hz: ${v.toFixed(1)} dBZ`;
    bar.append(title);
    chart.append(bar);
    if (i % 3 === 0) {
      const text = node('text', {x: 10 + i * 24, y: 153, 'font-size': 9, fill: '#536774'});
      text.textContent = labels[i];
      chart.append(text);
    }
  });
  detail.append(chart);
  const note = document.createElement('p');
  note.className = 'small';
  note.textContent = 'Third-octave Z spectrum. Brown bands flag the low/high-frequency regions needing further validation in B500; ' +
    'they are not corrected from the historical chart. Hover a bar for its measured value.';
  detail.append(note);
}

// UI lifecycle: register handlers once, and never request GPS or a network service.
$('file').onchange = async e => {
  const file = e.target.files[0];
  if (!file) return;
  const generation = ++loadGeneration;
  if (file.size > 30 * 1024 * 1024) {
    $('status').textContent = 'File exceeds 30 MB. Split the survey into smaller files.';
    return;
  }
  try {
    const data = [], lines = (await file.text()).split(/\r?\n/);
    let bad = 0;
    for (const line of lines) {
      if (!line.trim()) continue;
      try { data.push(JSON.parse(line)); } catch { bad++; }
      if (data.length > 100000) throw new Error('limit');
    }
    // A slower previous file must not replace a more recent user selection.
    if (generation === loadGeneration) load(data, bad);
  } catch {
    if (generation === loadGeneration) $('status').textContent = 'Survey file could not be read. Use a coarse JSONL recording.';
  }
};
for (const id of ['metric', 'device', 'from', 'to', 'calibrated']) $(id).addEventListener('change', refresh);
$('in').onclick = () => { zoom = Math.min(8, zoom * 1.4); draw(); };
$('out').onclick = () => { zoom = Math.max(.5, zoom / 1.4); draw(); };
$('reset').onclick = () => { zoom = 1; draw(); };
$('export').onclick = () => {
  const summaries = cells.map(c => ({...centre(c), levels_db: c.levels, bands_db: c.bands,
    intervals: c.count, duration_sec: c.duration, profile_applied_intervals: c.applied,
    location_precision: 'coarse_0.002_degree_cell'}));
  const blob = new Blob([JSON.stringify({schema_version: 1, cells: summaries}, null, 2)], {type: 'application/json'});
  const url = URL.createObjectURL(blob), a = document.createElement('a');
  a.href = url;
  a.download = 'soundscape-cell-summary.json';
  a.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
};
try { load(JSON.parse($('initial-records').textContent)); }
catch { $('status').textContent = 'Embedded survey could not be read.'; }
