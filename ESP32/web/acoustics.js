'use strict';

(function (S) {
  let scData = null;

  // Editable documented regulatory reference profiles (SNI 8427:2017 / KEP-48/MENLH/11/1996)
  // User must verify current local regulatory text before official use.
  const PROFILES = [
    { id: 'housing', name: 'Perumahan & Pemukiman (Housing)', limit_dba: 55, ref: 'KEP-48/MENLH/11/1996 (verify local reg)' },
    { id: 'hospital_school', name: 'Rumah Sakit / Sekolah (Hospital / School)', limit_dba: 55, ref: 'KEP-48/MENLH/11/1996 (verify local reg)' },
    { id: 'office', name: 'Perkantoran & Perdagangan (Office)', limit_dba: 65, ref: 'KEP-48/MENLH/11/1996 (verify local reg)' },
    { id: 'commercial', name: 'Perdagangan & Jasa (Commercial)', limit_dba: 70, ref: 'KEP-48/MENLH/11/1996 (verify local reg)' },
    { id: 'industry', name: 'Industri (Industrial)', limit_dba: 70, ref: 'KEP-48/MENLH/11/1996 (verify local reg)' }
  ];

  function buildPage() {
    const root = document.getElementById('page-soundscape');
    if (!root || root.dataset.built) return;
    root.dataset.built = '1';

    const opts = PROFILES.map((p) => `<option value="${p.id}">${p.name} (${p.limit_dba} dBA)</option>`).join('');
    root.innerHTML = `
      <div class="stack">
        <div class="alert alert-warn">
          <strong>Assessment &amp; Protocol Guardrail:</strong> Indonesian Environmental Noise Assessment (SNI 8427:2017 / KEP-48/MENLH/11/1996) requires verified calibration, complete temporal sampling (Lsm / Ls / Lm), environmental metadata (wind/rain/temperature), and GUM uncertainty guard-band evaluation. SUARA <b>never issues a legal compliance verdict</b> when protocol prerequisites are incomplete.
        </div>

        <div class="grid-2">
          <article class="panel">
            <div class="panel-hdr">
              <div class="ph-title"><span class="dot dot-lzeq"></span><h2>Local Spatial Soundscape Cells (GPS-Gated)</h2></div>
              <div class="ph-tools">
                <span id="sc-gps-badge" class="badge badge-warn">GPS: NO FIX</span>
                <button type="button" class="btn btn-xs" id="sc-refresh-btn">Refresh</button>
              </div>
            </div>
            <div class="canvas-wrap" style="height:220px;"><canvas id="canvas-soundscape" width="600" height="220"></canvas></div>
            <div class="card-body scroll-y-sm">
              <table class="tbl mono" id="sc-cells-tbl">
                <thead><tr><th>Cell ID</th><th>Lat, Lon</th><th>Samples</th><th>Energy LAeq</th><th>Status</th></tr></thead>
                <tbody><tr><td colspan="5" class="muted">No GPS-verified spatial cells available</td></tr></tbody>
              </table>
            </div>
          </article>

          <article class="panel">
            <div class="panel-hdr">
              <div class="ph-title"><span class="dot dot-laeq"></span><h2>Indonesian Environmental Noise Assessment (SNI 8427 / KEP-48)</h2></div>
              <span id="as-verdict-badge" class="badge badge-warn">INCOMPLETE_PROTOCOL</span>
            </div>
            <div class="card-body stack">
              <div class="form-grid">
                <div class="field"><label for="as-profile">Zone Designation Profile</label><select id="as-profile">${opts}</select></div>
                <div class="field"><label for="as-limit">Editable Regulatory Limit (dBA)</label><input id="as-limit" type="number" step="0.5" value="55.0"></div>
                <div class="field"><label for="as-wind">Wind / Weather Condition</label>
                  <select id="as-wind">
                    <option value="unverified">Unverified / Not Recorded</option>
                    <option value="calm_dry">Calm (&lt; 5 m/s), Dry, Windscreen Fitted</option>
                    <option value="windy_rain">Windy / Rain (Invalid per ISO 1996-2)</option>
                  </select>
                </div>
                <div class="field"><label for="as-height">Mic Height &amp; Facade Distance</label><input id="as-height" type="text" placeholder="e.g. 1.5 m, free-field > 3.5 m"></div>
              </div>

              <div class="panel card-body mono small">
                <div style="font-weight:700;margin-bottom:4px;">Protocol-Completeness &amp; Guard-Band Checklist</div>
                <div class="kv-grid" id="as-checklist">
                  <span>Individually Calibrated (Mode B/C/D):</span><b id="as-chk-cal">NO</b>
                  <span>Zero Sample Loss / Valid Coverage:</span><b id="as-chk-cov">NO</b>
                  <span>Required Duration Met (SNI 8427):</span><b id="as-chk-dur">NO</b>
                  <span>Weather / Windscreen Verified:</span><b id="as-chk-wx">NO</b>
                  <span>Measured LAeq ± U (k=2):</span><b id="as-chk-meas">--.- ± -- dBA</b>
                  <span>Guard-Band Outcome:</span><b id="as-chk-out">INCOMPLETE_PROTOCOL</b>
                </div>
              </div>

              <div class="ph-tools">
                <button type="button" class="btn btn-primary" id="as-save-btn">Save Assessment Metadata to ESP32</button>
              </div>
            </div>
          </article>
        </div>
      </div>`;

    document.getElementById('as-profile').addEventListener('change', (e) => {
      const p = PROFILES.find((x) => x.id === e.target.value);
      if (p) document.getElementById('as-limit').value = p.limit_dba.toFixed(1);
      evaluateGuardrails();
    });
    ['as-limit', 'as-wind', 'as-height'].forEach((id) => {
      document.getElementById(id).addEventListener('change', evaluateGuardrails);
    });
    document.getElementById('sc-refresh-btn').addEventListener('click', refresh);
    document.getElementById('as-save-btn').addEventListener('click', () => {
      S.apiFetch('/api/soundscape/assessment', {
        method: 'POST',
        body: {
          profile_id: document.getElementById('as-profile').value,
          limit_dba: Number(document.getElementById('as-limit').value),
          weather_status: document.getElementById('as-wind').value,
          mic_setup_note: document.getElementById('as-height').value
        }
      }).then(() => S.toast('Assessment profile saved')).catch((e) => S.toast('Save failed: ' + e.message, 'err'));
    });

    evaluateGuardrails();
  }

  function evaluateGuardrails() {
    const st = S.state.status || {};
    const m = S.state.metrics || {};
    const limit = Number(document.getElementById('as-limit')?.value);
    const wx = document.getElementById('as-wind')?.value || 'unverified';

    const calOk = Boolean(st.cal_mode && st.cal_mode !== 'MODE_A_FACTORY_ESTIMATE' && st.cal_mode !== 'UNCALIBRATED');
    const covOk = Boolean(S.isFiniteNum(m.coverage_pct) && m.coverage_pct >= 99.0 && (m.samples_lost || 0) === 0);
    const durOk = Boolean(S.isFiniteNum(m.duration_s) && m.duration_s >= 600); // SNI 8427 10-min block minimum
    const wxOk = wx === 'calm_dry';

    const set = (id, v) => { const e = document.getElementById(id); if (e) e.textContent = v; };
    set('as-chk-cal', calOk ? 'PASS' : 'INCOMPLETE (Factory/Uncalibrated)');
    set('as-chk-cov', covOk ? 'PASS' : 'INCOMPLETE / DISCONNECTED');
    set('as-chk-dur', durOk ? 'PASS (>= 600s)' : `INCOMPLETE (${S.fmtDuration(m.duration_s)} / 10:00)`);
    set('as-chk-wx', wxOk ? 'PASS' : 'UNVERIFIED / ADVERSE');
    set('as-chk-meas', `${S.fmtDb(m.laeq)} ± ${S.isFiniteNum(m.uncertainty_db) ? m.uncertainty_db.toFixed(1) : '--'} dBA`);

    let outcome = 'INCOMPLETE_PROTOCOL — NO LEGAL COMPLIANCE ISSUED';
    let cls = 'badge-warn';
    if (calOk && covOk && durOk && wxOk && S.isFiniteNum(m.laeq) && S.isFiniteNum(m.uncertainty_db) && S.isFiniteNum(limit)) {
      if (m.laeq + m.uncertainty_db <= limit) {
        outcome = 'BELOW LIMIT (WITH GUARD BAND)';
        cls = 'badge-ok';
      } else if (m.laeq - m.uncertainty_db > limit) {
        outcome = 'EXCEEDS LIMIT (WITH GUARD BAND)';
        cls = 'badge-err';
      } else {
        outcome = 'INDETERMINATE (INSIDE UNCERTAINTY GUARD BAND)';
        cls = 'badge-warn';
      }
    }
    set('as-chk-out', outcome);
    const badge = document.getElementById('as-verdict-badge');
    if (badge) { badge.textContent = outcome.split(' ')[0]; badge.className = 'badge ' + cls; }
  }

  function drawCells() {
    const prep = S.prepCanvas(document.getElementById('canvas-soundscape'));
    if (!prep) return;
    const { ctx, w, h } = prep;
    ctx.fillStyle = '#080D15';
    ctx.fillRect(0, 0, w, h);

    const cells = (scData && Array.isArray(scData.cells)) ? scData.cells : [];
    const gpsOk = Boolean(scData && scData.gps_valid);
    const badge = document.getElementById('sc-gps-badge');
    if (badge) {
      badge.textContent = gpsOk ? 'GPS: FIX VALID' : 'GPS: NO FIX';
      badge.className = 'badge ' + (gpsOk ? 'badge-ok' : 'badge-warn');
    }

    if (!cells.length) {
      ctx.fillStyle = '#94A3B8';
      ctx.font = '11px ui-monospace, Consolas, monospace';
      ctx.textAlign = 'center';
      ctx.textBaseline = 'middle';
      ctx.fillText(gpsOk ? 'GPS fixed — awaiting spatial cell aggregation' : 'GPS FIX UNAVAILABLE — NO FABRICATED COORDINATES', w / 2, h / 2);
      return;
    }

    const lats = cells.map((c) => c.lat), lons = cells.map((c) => c.lon);
    const minLat = Math.min(...lats), maxLat = Math.max(...lats) + 1e-5;
    const minLon = Math.min(...lons), maxLon = Math.max(...lons) + 1e-5;
    cells.forEach((c) => {
      const x = 30 + ((c.lon - minLon) / (maxLon - minLon)) * (w - 60);
      const y = h - 24 - ((c.lat - minLat) / (maxLat - minLat)) * (h - 48);
      ctx.fillStyle = c.laeq > 70 ? '#F87171' : (c.laeq > 55 ? '#F59E0B' : '#4ADE80');
      ctx.beginPath(); ctx.arc(x, y, 8, 0, Math.PI * 2); ctx.fill();
      ctx.fillStyle = '#E2E8F0';
      ctx.font = '9.5px ui-monospace, Consolas, monospace';
      ctx.textAlign = 'center';
      ctx.fillText(S.fmtDb(c.laeq), x, y - 11);
    });
  }

  async function refresh() {
    try { scData = await S.apiFetch('/api/soundscape'); } catch (_) {}
    const tb = document.querySelector('#sc-cells-tbl tbody');
    if (tb) {
      const cells = (scData && Array.isArray(scData.cells)) ? scData.cells : [];
      tb.innerHTML = cells.length
        ? cells.map((c) => `<tr><td>${S.escHtml(c.id)}</td><td>${S.fmtNum(c.lat, 5)}, ${S.fmtNum(c.lon, 5)}</td><td>${c.samples ?? '--'}</td><td>${S.fmtDb(c.laeq)} dBA</td><td>${S.escHtml(c.status || 'VALID')}</td></tr>`).join('')
        : '<tr><td colspan="5" class="muted">No GPS-verified spatial cells available</td></tr>';
    }
    drawCells();
    evaluateGuardrails();
  }

  S.on('init', buildPage);
  S.on('metrics', () => { if (S.state.activePage === 'soundscape') evaluateGuardrails(); });
  S.on('page:enter', (p) => { if (p === 'soundscape') refresh(); });
})(window.SUARA);
