'use strict';

(function (S) {
  let stdData = null;
  let reqData = null;
  let selectedBandIdx = 17; // 1 kHz default

  const EVIDENCE_BADGE_MAP = {
    NOT_IMPLEMENTED: 'badge-neutral',
    IMPLEMENTED_UNVERIFIED: 'badge-warn',
    UNIT_TESTED: 'badge-info',
    NUMERICALLY_VERIFIED: 'badge-info',
    HARDWARE_BENCH_TESTED: 'badge-purple',
    FIELD_EVALUATED: 'badge-purple',
    CALIBRATED_REFERENCE: 'badge-ok',
    EXTERNAL_LAB_VERIFIED: 'badge-ok',
    NON_COMPLIANT_GAP: 'badge-err',
    NOT_APPLICABLE: 'badge-neutral'
  };

  const DEFAULT_PANELS = [
    { code: 'IEC 61672-1/2/3', scope: 'Sound Level Meter Design Target (A/C/Z weighting, Fast/Slow, Leq, LCpeak, Self-Test)', state: 'IMPLEMENTED_UNVERIFIED', notes: 'Digital weighting & integration implemented; physical acoustic lab conformity pending.' },
    { code: 'IEC 61260-1/2/3', scope: '31-Band One-Third-Octave Filter Bank (20 Hz – 20 kHz, 63 Hz – 8 kHz validated target)', state: 'IMPLEMENTED_UNVERIFIED', notes: 'Cascaded multirate SOS bank; INMP441 limits edge bands 20–50 Hz & 10–20 kHz.' },
    { code: 'IEC 60942', scope: 'Acoustic Calibrator Reference Interface (94/114 dB @ 1 kHz)', state: 'NOT_APPLICABLE', notes: 'External physical calibrator required; Mode B wizard supports Class 1/2 calibrators.' },
    { code: 'ISO 1996-1/2 / SNI 8427', scope: 'Environmental Noise Measurement Protocol & Guard-Band Uncertainty', state: 'IMPLEMENTED_UNVERIFIED', notes: 'Requires complete measurement protocol & uncertainty budget before assessment.' }
  ];

  function buildPage() {
    const root = document.getElementById('page-standards');
    if (!root || root.dataset.built) return;
    root.dataset.built = '1';

    const stateLegend = S.EVIDENCE_STATES.map((st) =>
      `<span class="badge ${EVIDENCE_BADGE_MAP[st] || 'badge-neutral'}">${st}</span>`
    ).join(' ');

    const bandOpts = S.OCTAVE_NOMINAL_HZ.map((f, idx) =>
      `<option value="${idx}"${idx === selectedBandIdx ? ' selected' : ''}>Band ${idx + 1}: ${f} Hz (${idx >= 5 && idx <= 26 ? 'Validated' : 'Unvalidated'})</option>`
    ).join('');

    root.innerHTML = `
      <div class="stack">
        <div class="alert alert-info">
          <strong>IEC 61672 Class 1 Design Target:</strong> This center reports actual device verification evidence across all 10 explicit evidence states. SUARA never claims accredited Class 1 certification without external laboratory testing.
        </div>

        <article class="panel">
          <div class="panel-hdr">
            <div class="ph-title"><span class="dot dot-laeq"></span><h2>Standards Evidence State Taxonomy &amp; Core Standards Panels</h2></div>
            <div class="ph-tools">
              <button type="button" class="btn btn-xs" id="std-refresh-btn">Refresh from ESP32</button>
              <button type="button" class="btn btn-xs" id="std-export-json">Export JSON</button>
              <button type="button" class="btn btn-xs btn-primary" id="std-export-rep">Engineering Verification Report</button>
            </div>
          </div>
          <div class="card-body stack">
            <div style="display:flex;flex-wrap:wrap;gap:4px;">${stateLegend}</div>
            <div class="grid-4" id="std-core-cards"></div>
          </div>
        </article>

        <div class="grid-2">
          <article class="panel">
            <div class="panel-hdr">
              <div class="ph-title"><span class="dot dot-lzeq"></span><h2>31-Band Individual Filter Response</h2></div>
              <div class="ph-tools">
                <select id="std-band-sel">${bandOpts}</select>
              </div>
            </div>
            <div class="canvas-wrap" style="height:210px;">
              <canvas id="canvas-std-band" width="600" height="210"></canvas>
            </div>
          </article>

          <article class="panel">
            <div class="panel-hdr">
              <div class="ph-title"><span class="dot dot-lceq"></span><h2>Separated Instrument Curves (Digital Weighting vs Mic Comp vs Total)</h2></div>
              <div class="ph-tools">
                <label class="inline-lbl"><input type="checkbox" id="std-chk-dig" checked> Digital Wtd</label>
                <label class="inline-lbl"><input type="checkbox" id="std-chk-mic" checked> Mic SOS Comp</label>
                <label class="inline-lbl"><input type="checkbox" id="std-chk-tot" checked> Complete Inst</label>
              </div>
            </div>
            <div class="canvas-wrap" style="height:210px;">
              <canvas id="canvas-std-curves" width="600" height="210"></canvas>
            </div>
          </article>
        </div>

        <article class="panel">
          <div class="panel-hdr"><div class="ph-title"><h3>31-Band One-Third-Octave Verification Table (IEC 61260-1)</h3></div></div>
          <div class="card-body scroll-y-md">
            <table class="tbl mono" id="std-31-table">
              <thead><tr><th>#</th><th>Nominal Hz</th><th>Zone</th><th>Center Err (dB)</th><th>Stopband (dB)</th><th>Evidence State</th></tr></thead>
              <tbody></tbody>
            </table>
          </div>
        </article>

        <article class="panel">
          <div class="panel-hdr"><div class="ph-title"><h3>Embedded Requirements Traceability Status</h3></div></div>
          <div class="card-body scroll-y-md">
            <table class="tbl mono" id="std-req-table">
              <thead><tr><th>Req ID</th><th>Domain</th><th>Description</th><th>State</th></tr></thead>
              <tbody><tr><td colspan="4" class="muted">Awaiting /api/requirements from ESP32</td></tr></tbody>
            </table>
          </div>
        </article>
      </div>`;

    document.getElementById('std-refresh-btn').addEventListener('click', refresh);
    document.getElementById('std-export-json').addEventListener('click', () => {
      S.downloadText('suara_standards_verification.json', JSON.stringify({ standards: stdData, requirements: reqData }, null, 2), 'application/json');
    });
    document.getElementById('std-export-rep').addEventListener('click', () => {
      if (S.report) S.report.generateAndOpen();
    });
    document.getElementById('std-band-sel').addEventListener('change', (e) => {
      selectedBandIdx = Number(e.target.value);
      drawBandCurve();
    });
    ['std-chk-dig', 'std-chk-mic', 'std-chk-tot'].forEach((id) => {
      document.getElementById(id).addEventListener('change', drawSeparatedCurves);
    });

    renderAll();
  }

  async function refresh() {
    try { stdData = await S.apiFetch('/api/standards'); } catch (_) {}
    try { reqData = await S.apiFetch('/api/requirements'); } catch (_) {}
    renderAll();
  }

  function renderAll() {
    const cardsRoot = document.getElementById('std-core-cards');
    if (cardsRoot) {
      const panels = (stdData && Array.isArray(stdData.standards) && stdData.standards.length)
        ? stdData.standards : DEFAULT_PANELS;
      cardsRoot.innerHTML = panels.map((p) => {
        const st = p.state || 'IMPLEMENTED_UNVERIFIED';
        return `<div class="panel">
          <div class="panel-hdr"><div class="ph-title"><h3>${S.escHtml(p.code || p.id || p.name)}</h3></div></div>
          <div class="card-body stack" style="gap:5px;">
            <div><span class="badge ${EVIDENCE_BADGE_MAP[st] || 'badge-neutral'}">${S.escHtml(st)}</span></div>
            <div class="small">${S.escHtml(p.scope || p.title || '')}</div>
            <div class="note-xs">${S.escHtml(p.notes || p.note || '')}</div>
          </div>
        </div>`;
      }).join('');
    }

    const tb31 = document.querySelector('#std-31-table tbody');
    if (tb31) {
      const bands = (stdData && Array.isArray(stdData.octave_31)) ? stdData.octave_31 : [];
      tb31.innerHTML = S.OCTAVE_NOMINAL_HZ.map((hz, i) => {
        const b = bands[i] || {};
        const validated = i >= S.OCTAVE_VALID_MIN_IDX && i <= S.OCTAVE_VALID_MAX_IDX;
        const st = b.state || (validated ? 'NUMERICALLY_VERIFIED' : 'NON_COMPLIANT_GAP');
        return `<tr>
          <td>${i + 1}</td>
          <td>${hz} Hz</td>
          <td><span class="badge ${validated ? 'badge-ok' : 'badge-warn'}">${validated ? 'VALIDATED (63-8k)' : 'UNVALIDATED EDGE'}</span></td>
          <td>${S.fmtDbRaw(b.center_error_db, 2)}</td>
          <td>${S.fmtDbRaw(b.stopband_att_db, 1)}</td>
          <td><span class="badge ${EVIDENCE_BADGE_MAP[st] || 'badge-neutral'}">${S.escHtml(st)}</span></td>
        </tr>`;
      }).join('');
    }

    const tbreq = document.querySelector('#std-req-table tbody');
    if (tbreq) {
      const items = (reqData && Array.isArray(reqData.requirements)) ? reqData.requirements
        : ((reqData && Array.isArray(reqData.items)) ? reqData.items : (Array.isArray(reqData) ? reqData : []));
      if (!items.length) {
        tbreq.innerHTML = '<tr><td colspan="4" class="muted">No requirements registry payload received from ESP32 (disconnected)</td></tr>';
      } else {
        tbreq.innerHTML = items.map((r) => {
          const st = r.state || 'IMPLEMENTED_UNVERIFIED';
          return `<tr>
            <td>${S.escHtml(r.id)}</td>
            <td>${S.escHtml(r.domain || '--')}</td>
            <td>${S.escHtml(r.summary || r.title || '--')}</td>
            <td><span class="badge ${EVIDENCE_BADGE_MAP[st] || 'badge-neutral'}">${S.escHtml(st)}</span></td>
          </tr>`;
        }).join('');
      }
    }

    drawBandCurve();
    drawSeparatedCurves();
  }

  function drawBandCurve() {
    const canvas = document.getElementById('canvas-std-band');
    const prep = S.prepCanvas(canvas);
    if (!prep) return;
    const { ctx, w, h } = prep;
    const padL = 42, padR = 14, padT = 18, padB = 24;
    const pw = w - padL - padR, ph = h - padT - padB;
    ctx.fillStyle = '#070C14';
    ctx.fillRect(0, 0, w, h);

    ctx.strokeStyle = 'rgba(38, 53, 72, 0.7)';
    ctx.fillStyle = '#94A3B8';
    ctx.font = '10px ui-monospace, Consolas, monospace';
    ctx.textAlign = 'right';
    ctx.textBaseline = 'middle';
    for (let db = -80; db <= 10; db += 15) {
      const y = padT + ph - ((db + 80) / 90) * ph;
      ctx.beginPath(); ctx.moveTo(padL, y); ctx.lineTo(padL + pw, y); ctx.stroke();
      ctx.fillText(String(db), padL - 4, y);
    }

    const fc = S.OCTAVE_NOMINAL_HZ[selectedBandIdx];
    const bands = (stdData && Array.isArray(stdData.octave_31)) ? stdData.octave_31 : [];
    const b = bands[selectedBandIdx];
    if (b && Array.isArray(b.response_pts) && b.response_pts.length > 1) {
      ctx.strokeStyle = '#4ADE80';
      ctx.lineWidth = 1.6;
      ctx.beginPath();
      b.response_pts.forEach((pt, idx) => {
        const x = padL + (idx / (b.response_pts.length - 1)) * pw;
        const y = padT + ph - ((Math.max(-80, Math.min(10, pt.db)) + 80) / 90) * ph;
        if (idx === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y);
      });
      ctx.stroke();
    } else {
      ctx.fillStyle = '#94A3B8';
      ctx.textAlign = 'center';
      ctx.textBaseline = 'middle';
      ctx.fillText(`Band ${fc} Hz: awaiting ESP32 /api/standards filter sweep data`, padL + pw / 2, padT + ph / 2);
    }

    ctx.fillStyle = '#E2E8F0';
    ctx.textAlign = 'left';
    ctx.textBaseline = 'top';
    ctx.fillText(`Selected 1/3-Octave Band: ${fc} Hz (${selectedBandIdx >= 5 && selectedBandIdx <= 26 ? 'Validated 63Hz-8kHz' : 'Unvalidated Edge'})`, padL + 4, 3);
  }

  function drawSeparatedCurves() {
    const canvas = document.getElementById('canvas-std-curves');
    const prep = S.prepCanvas(canvas);
    if (!prep) return;
    const { ctx, w, h } = prep;
    const padL = 42, padR = 14, padT = 18, padB = 24;
    const pw = w - padL - padR, ph = h - padT - padB;
    ctx.fillStyle = '#070C14';
    ctx.fillRect(0, 0, w, h);

    ctx.strokeStyle = 'rgba(38, 53, 72, 0.7)';
    ctx.fillStyle = '#94A3B8';
    ctx.font = '10px ui-monospace, Consolas, monospace';
    ctx.textAlign = 'right';
    ctx.textBaseline = 'middle';
    for (let db = -50; db <= 10; db += 10) {
      const y = padT + ph - ((db + 50) / 60) * ph;
      ctx.beginPath(); ctx.moveTo(padL, y); ctx.lineTo(padL + pw, y); ctx.stroke();
      ctx.fillText(String(db), padL - 4, y);
    }

    const curves = stdData && stdData.curves;
    const plotLine = (arr, color) => {
      if (!Array.isArray(arr) || arr.length < 2) return false;
      ctx.strokeStyle = color;
      ctx.lineWidth = 1.6;
      ctx.beginPath();
      let ok = false;
      arr.forEach((v, i) => {
        if (!S.isFiniteNum(v)) return;
        const x = padL + (i / (arr.length - 1)) * pw;
        const y = padT + ph - ((Math.max(-50, Math.min(10, v)) + 50) / 60) * ph;
        if (!ok) { ctx.moveTo(x, y); ok = true; } else ctx.lineTo(x, y);
      });
      ctx.stroke();
      return ok;
    };

    let drawn = false;
    if (curves) {
      if (document.getElementById('std-chk-dig').checked) drawn = plotLine(curves.digital_weighting_a, '#38BDF8') || drawn;
      if (document.getElementById('std-chk-mic').checked) drawn = plotLine(curves.mic_compensation_sos, '#F59E0B') || drawn;
      if (document.getElementById('std-chk-tot').checked) drawn = plotLine(curves.complete_instrument, '#4ADE80') || drawn;
    }
    if (!drawn) {
      ctx.fillStyle = '#94A3B8';
      ctx.textAlign = 'center';
      ctx.textBaseline = 'middle';
      ctx.fillText('Awaiting ESP32 /api/standards separated response curves', padL + pw / 2, padT + ph / 2);
    }

    ctx.fillStyle = '#94A3B8';
    ctx.textAlign = 'left';
    ctx.textBaseline = 'top';
    ctx.fillText('Blue: Digital Wtd | Amber: Mic SOS Comp | Green: Complete Instrument', padL + 4, 3);
  }

  S.on('init', buildPage);
  S.on('page:enter', (p) => { if (p === 'standards') { refresh(); setTimeout(() => { drawBandCurve(); drawSeparatedCurves(); }, 30); } });
})(window.SUARA);
