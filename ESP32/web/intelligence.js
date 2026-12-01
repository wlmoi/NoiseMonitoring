'use strict';

(function (S) {
  const MAX_PTS = 120;
  const trends = [];      // {ts, laeq, lzeq, lceq, laf, las, lcpeak}
  const waterfall = [];   // Array of Float32Array/Array(31)
  const classTimeline = [];
  const eventTimeline = [];
  let histBins = null;    // {min_db, bin_width, counts[]}
  let percentiles = { l10: null, l50: null, l90: null, l95: null };

  function pushLiveSample(m) {
    if (!m) return;
    trends.push({
      ts: m.timestamp || new Date().toTimeString().slice(0, 8),
      laeq: m.laeq, lzeq: m.lzeq, lceq: m.lceq,
      laf: m.laf, las: m.las, lcpeak: m.lcpeak
    });
    if (trends.length > MAX_PTS) trends.shift();

    if (m.octave_31 && Array.isArray(m.octave_31.z) && m.octave_31.z.length === 31) {
      waterfall.push(m.octave_31.z.slice());
      if (waterfall.length > 80) waterfall.shift();
    }
    if (m.audio_class && m.audio_class.label) {
      classTimeline.unshift({
        ts: m.timestamp || new Date().toTimeString().slice(0, 8),
        label: m.audio_class.label,
        confidence: m.audio_class.confidence,
        ambiguous: m.audio_class.ambiguous,
        status: m.audio_class.status
      });
      if (classTimeline.length > 50) classTimeline.pop();
    }
    percentiles = { l10: m.l10, l50: m.l50, l90: m.l90, l95: m.l95 };

    if (S.state.activePage === 'intelligence') renderAll(m);
  }

  function buildPage() {
    const root = document.getElementById('page-intelligence');
    if (!root || root.dataset.built) return;
    root.dataset.built = '1';
    root.innerHTML = `
      <div class="stack">
        <div class="grid-4">
          <div class="metric-hero metric-laeq">
            <div class="mh-top"><span class="mh-label">Tonal Prominence</span><span class="mh-std">ESP32 Delta</span></div>
            <div class="mh-val-row"><span class="mh-val mono" id="int-tonal">--.-</span><span class="mh-unit">dB</span></div>
            <div class="mh-foot"><span class="mh-unc" id="int-tonal-st">Awaiting data</span></div>
          </div>
          <div class="metric-hero metric-lceq">
            <div class="mh-top"><span class="mh-label">Low-Freq Indicator</span><span class="mh-std">LCeq − LAeq</span></div>
            <div class="mh-val-row"><span class="mh-val mono" id="int-lf">--.-</span><span class="mh-unit">dB</span></div>
            <div class="mh-foot"><span class="mh-unc" id="int-lf-st">LF dominant if &gt; 15 dB</span></div>
          </div>
          <div class="metric-hero metric-lzeq">
            <div class="mh-top"><span class="mh-label">L10 / L50</span><span class="mh-std">Exceedance</span></div>
            <div class="mh-val-row"><span class="mh-val mono" style="font-size:22px;" id="int-l10-50">--.- / --.-</span><span class="mh-unit">dBA</span></div>
            <div class="mh-foot"><span class="mh-unc">ESP32 Histogram</span></div>
          </div>
          <div class="metric-hero">
            <div class="mh-top"><span class="mh-label" style="color:#E2E8F0">L90 / L95</span><span class="mh-std">Background</span></div>
            <div class="mh-val-row"><span class="mh-val mono" style="font-size:22px;color:#E2E8F0" id="int-l90-95">--.- / --.-</span><span class="mh-unit">dBA</span></div>
            <div class="mh-foot"><span class="mh-unc">ESP32 Histogram</span></div>
          </div>
        </div>

        <div class="grid-2">
          <article class="panel">
            <div class="panel-hdr">
              <div class="ph-title"><span class="dot dot-laeq"></span><h2>Acoustic Level Time Trends (LAeq / LZeq / LCeq / LAF / LAS / LCpeak)</h2></div>
              <button type="button" class="btn btn-xs" id="int-refresh-btn">Refresh</button>
            </div>
            <div class="canvas-wrap" style="height:210px;"><canvas id="canvas-int-trends" width="620" height="210"></canvas></div>
          </article>

          <article class="panel">
            <div class="panel-hdr">
              <div class="ph-title"><span class="dot dot-lzeq"></span><h2>Statistical Level Histogram (L10 / L50 / L90 / L95)</h2></div>
            </div>
            <div class="canvas-wrap" style="height:210px;"><canvas id="canvas-int-hist" width="620" height="210"></canvas></div>
          </article>
        </div>

        <article class="panel">
          <div class="panel-hdr">
            <div class="ph-title"><span class="dot dot-fft"></span><h2>1/3-Octave Waterfall &amp; Spectrogram (20 Hz – 20 kHz)</h2></div>
            <span class="ph-legend">Color map: 30 dB (dark) &rarr; 70 dB (cyan) &rarr; 100+ dB (amber/red)</span>
          </div>
          <div class="canvas-wrap" style="height:190px;"><canvas id="canvas-int-waterfall" width="1240" height="190"></canvas></div>
        </article>

        <div class="grid-2">
          <article class="panel">
            <div class="panel-hdr"><div class="ph-title"><h3>Acoustic Event Timeline</h3></div></div>
            <div class="card-body scroll-y-sm">
              <table class="tbl mono" id="int-evt-tbl">
                <thead><tr><th>Time</th><th>Type</th><th>LAeq</th><th>LCpeak</th><th>Notes</th></tr></thead>
                <tbody><tr><td colspan="5" class="muted">No events</td></tr></tbody>
              </table>
            </div>
          </article>

          <article class="panel">
            <div class="panel-hdr"><div class="ph-title"><h3>Classification Timeline (Advisory)</h3></div></div>
            <div class="card-body scroll-y-sm">
              <table class="tbl mono" id="int-cls-tbl">
                <thead><tr><th>Time</th><th>Class</th><th>Conf</th><th>Status</th></tr></thead>
                <tbody><tr><td colspan="4" class="muted">No classifications</td></tr></tbody>
              </table>
            </div>
          </article>
        </div>
      </div>`;

    document.getElementById('int-refresh-btn').addEventListener('click', refresh);
  }

  async function refresh() {
    try {
      const d = await S.apiFetch('/api/intelligence');
      if (d) {
        if (Array.isArray(d.trends)) { trends.length = 0; d.trends.slice(-MAX_PTS).forEach((t) => trends.push(t)); }
        if (Array.isArray(d.waterfall)) { waterfall.length = 0; d.waterfall.slice(-80).forEach((w) => waterfall.push(w)); }
        if (d.histogram) histBins = d.histogram;
        if (d.percentiles) percentiles = d.percentiles;
        if (Array.isArray(d.events)) { eventTimeline.length = 0; d.events.forEach((e) => eventTimeline.push(e)); }
        if (Array.isArray(d.classifications)) { classTimeline.length = 0; d.classifications.forEach((c) => classTimeline.push(c)); }
      }
    } catch (_) {}
    renderAll(S.state.metrics);
  }

  function heatColor(db) {
    if (!S.isFiniteNum(db)) return '#0B111A';
    const t = Math.max(0, Math.min(1, (db - 30) / 75));
    const r = Math.round(t > 0.6 ? 255 * ((t - 0.6) / 0.4) : 15);
    const g = Math.round(t < 0.7 ? 210 * t : 210 * (1 - (t - 0.7) / 0.3));
    const b = Math.round(t < 0.5 ? 60 + 190 * (t * 2) : 250 * (1 - (t - 0.5) * 2));
    return `rgb(${r},${g},${b})`;
  }

  function drawTrends() {
    const prep = S.prepCanvas(document.getElementById('canvas-int-trends'));
    if (!prep) return;
    const { ctx, w, h } = prep;
    const padL = 38, padR = 12, padT = 18, padB = 20;
    const pw = w - padL - padR, ph = h - padT - padB;
    ctx.fillStyle = '#080D15';
    ctx.fillRect(0, 0, w, h);

    ctx.strokeStyle = 'rgba(38,53,72,0.7)';
    ctx.fillStyle = '#94A3B8';
    ctx.font = '10px ui-monospace, Consolas, monospace';
    ctx.textAlign = 'right';
    ctx.textBaseline = 'middle';
    for (let db = 20; db <= 120; db += 20) {
      const y = padT + ph - ((db - 20) / 100) * ph;
      ctx.beginPath(); ctx.moveTo(padL, y); ctx.lineTo(padL + pw, y); ctx.stroke();
      ctx.fillText(String(db), padL - 4, y);
    }

    if (trends.length < 2) {
      ctx.textAlign = 'center';
      ctx.fillText('Awaiting ESP32 acoustic time-trend samples', padL + pw / 2, padT + ph / 2);
      return;
    }

    const series = [
      { k: 'laeq', c: '#38BDF8' },
      { k: 'lzeq', c: '#4ADE80' },
      { k: 'lceq', c: '#C4B5FD' },
      { k: 'laf', c: '#22D3EE' },
      { k: 'lcpeak', c: '#F59E0B' }
    ];
    series.forEach((s) => {
      ctx.strokeStyle = s.c;
      ctx.lineWidth = 1.4;
      ctx.beginPath();
      let started = false;
      trends.forEach((pt, idx) => {
        const v = pt[s.k];
        if (!S.isFiniteNum(v)) return;
        const x = padL + (idx / Math.max(1, trends.length - 1)) * pw;
        const y = padT + ph - ((Math.max(20, Math.min(120, v)) - 20) / 100) * ph;
        if (!started) { ctx.moveTo(x, y); started = true; } else ctx.lineTo(x, y);
      });
      ctx.stroke();
    });
    ctx.fillStyle = '#94A3B8';
    ctx.textAlign = 'left';
    ctx.textBaseline = 'top';
    ctx.fillText('LAeq(Blue) LZeq(Green) LCeq(Purple) LAF(Cyan) LCpeak(Amber)', padL + 4, 3);
  }

  function drawHistogram() {
    const prep = S.prepCanvas(document.getElementById('canvas-int-hist'));
    if (!prep) return;
    const { ctx, w, h } = prep;
    const padL = 36, padR = 12, padT = 18, padB = 22;
    const pw = w - padL - padR, ph = h - padT - padB;
    ctx.fillStyle = '#080D15';
    ctx.fillRect(0, 0, w, h);

    if (!histBins || !Array.isArray(histBins.counts) || !histBins.counts.length) {
      ctx.fillStyle = '#94A3B8';
      ctx.font = '10.5px ui-monospace, Consolas, monospace';
      ctx.textAlign = 'center';
      ctx.textBaseline = 'middle';
      ctx.fillText('Awaiting ESP32 statistical level histogram (/api/intelligence)', padL + pw / 2, padT + ph / 2);
      return;
    }

    const maxC = Math.max(1, ...histBins.counts);
    const bw = pw / histBins.counts.length;
    ctx.fillStyle = 'rgba(74, 222, 128, 0.72)';
    histBins.counts.forEach((c, i) => {
      const bh = (c / maxC) * ph;
      ctx.fillRect(padL + i * bw, padT + ph - bh, Math.max(1, bw - 1), bh);
    });

    const minDb = histBins.min_db ?? 20;
    const width = histBins.bin_width ?? 1;
    const span = histBins.counts.length * width;
    [
      { lbl: 'L90', v: percentiles.l90, c: '#38BDF8' },
      { lbl: 'L50', v: percentiles.l50, c: '#C4B5FD' },
      { lbl: 'L10', v: percentiles.l10, c: '#F59E0B' }
    ].forEach((p) => {
      if (!S.isFiniteNum(p.v)) return;
      const x = padL + Math.max(0, Math.min(1, (p.v - minDb) / span)) * pw;
      ctx.strokeStyle = p.c;
      ctx.beginPath(); ctx.moveTo(x, padT); ctx.lineTo(x, padT + ph); ctx.stroke();
      ctx.fillStyle = p.c;
      ctx.font = '10px ui-monospace, Consolas, monospace';
      ctx.textAlign = 'center';
      ctx.fillText(`${p.lbl}:${p.v.toFixed(0)}`, x, padT + 10);
    });
  }

  function drawWaterfall() {
    const prep = S.prepCanvas(document.getElementById('canvas-int-waterfall'));
    if (!prep) return;
    const { ctx, w, h } = prep;
    const padL = 40, padR = 12, padT = 8, padB = 22;
    const pw = w - padL - padR, ph = h - padT - padB;
    ctx.fillStyle = '#080D15';
    ctx.fillRect(0, 0, w, h);

    if (!waterfall.length) {
      ctx.fillStyle = '#94A3B8';
      ctx.font = '10.5px ui-monospace, Consolas, monospace';
      ctx.textAlign = 'center';
      ctx.textBaseline = 'middle';
      ctx.fillText('Awaiting ESP32 1/3-octave frames for waterfall display', padL + pw / 2, padT + ph / 2);
      return;
    }

    const colW = pw / 31;
    const rowH = ph / Math.max(1, waterfall.length);
    for (let r = 0; r < waterfall.length; r++) {
      const slice = waterfall[waterfall.length - 1 - r];
      for (let c = 0; c < 31; c++) {
        ctx.fillStyle = heatColor(slice[c]);
        ctx.fillRect(padL + c * colW, padT + r * rowH, Math.ceil(colW), Math.ceil(rowH));
      }
    }
    ctx.fillStyle = '#94A3B8';
    ctx.font = '9.5px ui-monospace, Consolas, monospace';
    ctx.textAlign = 'center';
    ctx.textBaseline = 'top';
    for (let c = 0; c < 31; c += 3) {
      ctx.fillText(S.OCTAVE_LABELS[c], padL + (c + 0.5) * colW, padT + ph + 4);
    }
  }

  function renderAll(m) {
    const set = (id, v) => { const e = document.getElementById(id); if (e) e.textContent = v; };
    set('int-tonal', m ? S.fmtDb(m.tonal_prominence_db) : '--.-');
    set('int-tonal-st', m && S.isFiniteNum(m.tonal_prominence_db) ? (m.tonal_prominence_db >= 8 ? 'TONAL COMPONENT DETECTED' : 'Broadband / non-tonal') : 'Awaiting data');
    set('int-lf', m ? S.fmtDb(m.lc_minus_la) : '--.-');
    set('int-lf-st', m && S.isFiniteNum(m.lc_minus_la) ? (m.lc_minus_la > 15 ? 'HIGH LOW-FREQ CONTENT' : 'Normal spectral balance') : 'LF dominant if > 15 dB');
    set('int-l10-50', `${S.fmtDb(percentiles.l10)} / ${S.fmtDb(percentiles.l50)}`);
    set('int-l90-95', `${S.fmtDb(percentiles.l90)} / ${S.fmtDb(percentiles.l95)}`);

    const etb = document.querySelector('#int-evt-tbl tbody');
    if (etb) {
      etb.innerHTML = eventTimeline.length
        ? eventTimeline.slice(0, 30).map((e) => `<tr><td>${S.escHtml(e.timestamp || '--')}</td><td>${S.escHtml(e.type || '--')}</td><td>${S.fmtDb(e.laeq)}</td><td>${S.fmtDb(e.lcpeak)}</td><td>${S.escHtml(e.note || '')}</td></tr>`).join('')
        : '<tr><td colspan="5" class="muted">No acoustic events logged</td></tr>';
    }
    const ctb = document.querySelector('#int-cls-tbl tbody');
    if (ctb) {
      ctb.innerHTML = classTimeline.length
        ? classTimeline.slice(0, 30).map((c) => `<tr><td>${S.escHtml(c.ts)}</td><td>${S.escHtml(c.label)}</td><td>${S.isFiniteNum(c.confidence) ? (c.confidence * 100).toFixed(0) + '%' : '--'}</td><td>${S.escHtml(c.ambiguous ? 'AMBIGUOUS' : (c.status || 'OK'))}</td></tr>`).join('')
        : '<tr><td colspan="4" class="muted">No classification entries</td></tr>';
    }
    drawTrends();
    drawHistogram();
    drawWaterfall();
  }

  S.on('init', buildPage);
  S.on('metrics', pushLiveSample);
  S.on('page:enter', (p) => { if (p === 'intelligence') { refresh(); setTimeout(() => renderAll(S.state.metrics), 30); } });
})(window.SUARA);
