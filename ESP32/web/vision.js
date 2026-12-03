'use strict';

(function (S) {
  let visData = null;
  let camTimer = null;
  let lastFrameImg = null;
  let roi = { x: 0.1, y: 0.2, w: 0.8, h: 0.7 };
  let countLine = { x1: 0.15, y1: 0.62, x2: 0.85, y2: 0.62 };
  let editMode = 'none'; // 'none' | 'roi' | 'line'
  let dragStart = null;
  let geometryDirty = false;
  let previewPending = false;

  function drawOverlayOnCanvas(canvas, v) {
    const prep = S.prepCanvas(canvas);
    if (!prep) return;
    const { ctx, w, h } = prep;
    ctx.fillStyle = '#06090F';
    ctx.fillRect(0, 0, w, h);

    if (lastFrameImg && lastFrameImg.complete && lastFrameImg.naturalWidth > 0) {
      ctx.drawImage(lastFrameImg, 0, 0, w, h);
    }

    const r = !geometryDirty && v?.roi ? v.roi : roi;
    const ln = !geometryDirty && v?.counting_line ? v.counting_line : countLine;

    // ROI rectangle
    ctx.strokeStyle = '#38BDF8';
    ctx.lineWidth = 1.5;
    ctx.setLineDash([5, 3]);
    ctx.strokeRect(r.x * w, r.y * h, r.w * w, r.h * h);
    ctx.setLineDash([]);

    // Virtual counting line
    ctx.strokeStyle = '#F59E0B';
    ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.moveTo(ln.x1 * w, ln.y1 * h);
    ctx.lineTo(ln.x2 * w, ln.y2 * h);
    ctx.stroke();

    // Bounding boxes & track IDs
    const tracks = (v && Array.isArray(v.tracks)) ? v.tracks : [];
    ctx.font = '10px ui-monospace, Consolas, monospace';
    tracks.forEach((tr) => {
      if (!tr.bbox) return;
      const bx = tr.bbox.x * w, by = tr.bbox.y * h, bw = tr.bbox.w * w, bh = tr.bbox.h * h;
      ctx.strokeStyle = '#4ADE80';
      ctx.lineWidth = 1.5;
      ctx.strokeRect(bx, by, bw, bh);
      ctx.fillStyle = 'rgba(11,17,26,0.8)';
      const lbl = `#${tr.id} ${tr.label || 'veh'}`;
      ctx.fillRect(bx, Math.max(0, by - 13), ctx.measureText(lbl).width + 6, 13);
      ctx.fillStyle = '#4ADE80';
      ctx.fillText(lbl, bx + 3, Math.max(10, by - 3));
    });
  }

  function buildPage() {
    const root = document.getElementById('page-vision');
    if (!root || root.dataset.built) return;
    root.dataset.built = '1';
    root.innerHTML = `
      <div class="stack">
        <div class="alert alert-info">
          <strong>Multimodal Association Guardrail:</strong> Acoustic-visual associations are reported strictly as <code>TEMPORAL_CORRELATION_ONLY</code> (single microphone cannot spatially localize). Uncalibrated camera geometry does not report measured vehicle speeds.
        </div>

        <div class="grid-2">
          <article class="panel">
            <div class="panel-hdr">
              <div class="ph-title"><span class="dot dot-fft"></span><h2>OV5640 Live Preview &amp; ROI / Counting Line Editor</h2></div>
              <div class="ph-tools">
                <span id="vp-cam-badge" class="badge badge-warn">CAMERA_UNAVAILABLE</span>
                <button type="button" class="btn btn-xs toggle" id="vp-edit-roi">Draw ROI</button>
                <button type="button" class="btn btn-xs toggle" id="vp-edit-line">Draw Line</button>
                <button type="button" class="btn btn-xs btn-primary" id="vp-save-geom">Save Geometry</button>
              </div>
            </div>
            <div class="canvas-wrap" style="height:280px;">
              <canvas id="canvas-vision-main" width="480" height="280"></canvas>
              <div id="vp-cam-overlay" class="cam-overlay-msg">CAMERA_UNAVAILABLE — AWAITING OV5640 FRAME</div>
            </div>
            <div class="card-body form-grid">
              <div class="field"><label>Processing resolution</label><span>160 × 120 grayscale</span></div>
              <div class="field"><label for="vp-exp">Auto-exposure offset</label><input id="vp-exp" type="number" min="-2" max="2" step="1" value="0"></div>
              <div class="field"><label for="vp-fps">Target Vision FPS</label><input id="vp-fps" type="number" min="1" max="10" value="5"></div>
              <div class="field" style="justify-content:flex-end;">
                <div class="ph-tools">
                  <button type="button" class="btn btn-xs btn-primary" id="vp-apply-cam">Apply Cam</button>
                  <button type="button" class="btn btn-xs btn-danger" id="vp-reset-cnt">Reset Counts</button>
                </div>
              </div>
            </div>
          </article>

          <div class="stack">
            <article class="panel">
              <div class="panel-hdr">
                <div class="ph-title"><h3>Vehicle Crossing Counts (4-Class Target)</h3></div>
                <span id="vp-model-badge" class="badge badge-neutral">--</span>
              </div>
              <div class="card-body grid-4 mono">
                <div class="panel card-body"><div class="muted small">Motorcycle</div><div style="font-size:22px;color:#38BDF8" id="vp-c-moto">--</div></div>
                <div class="panel card-body"><div class="muted small">Car</div><div style="font-size:22px;color:#4ADE80" id="vp-c-car">--</div></div>
                <div class="panel card-body"><div class="muted small">Van</div><div style="font-size:22px;color:#C4B5FD" id="vp-c-van">--</div></div>
                <div class="panel card-body"><div class="muted small">Heavy Veh</div><div style="font-size:22px;color:#F59E0B" id="vp-c-heavy">--</div></div>
              </div>
            </article>

            <article class="panel">
              <div class="panel-hdr"><div class="ph-title"><h3>Active Vehicle Tracks</h3></div></div>
              <div class="card-body scroll-y-sm">
                <table class="tbl mono" id="vp-tracks-tbl">
                  <thead><tr><th>Track ID</th><th>Class</th><th>Conf</th><th>BBox (norm)</th><th>State</th></tr></thead>
                  <tbody><tr><td colspan="5" class="muted">No active tracks</td></tr></tbody>
                </table>
              </div>
            </article>
          </div>
        </div>

        <article class="panel">
          <div class="panel-hdr"><div class="ph-title"><h3>Multimodal Acoustic-Visual Correlation Events</h3></div></div>
          <div class="card-body scroll-y-md">
            <table class="tbl mono" id="vp-fusion-tbl">
              <thead><tr><th>Timestamp</th><th>LAeq</th><th>LCpeak</th><th>Acoustic Class</th><th>Visual Detections</th><th>Association Type</th><th>Overlap Flag</th></tr></thead>
              <tbody><tr><td colspan="7" class="muted">No multimodal events recorded</td></tr></tbody>
            </table>
          </div>
        </article>
      </div>`;

    const canvas = document.getElementById('canvas-vision-main');
    const btnRoi = document.getElementById('vp-edit-roi');
    const btnLine = document.getElementById('vp-edit-line');

    btnRoi.addEventListener('click', () => {
      editMode = editMode === 'roi' ? 'none' : 'roi';
      btnRoi.classList.toggle('active', editMode === 'roi');
      btnLine.classList.remove('active');
    });
    btnLine.addEventListener('click', () => {
      editMode = editMode === 'line' ? 'none' : 'line';
      btnLine.classList.toggle('active', editMode === 'line');
      btnRoi.classList.remove('active');
    });

    canvas.addEventListener('mousedown', (e) => {
      if (editMode === 'none') return;
      const r = canvas.getBoundingClientRect();
      dragStart = { x: (e.clientX - r.left) / r.width, y: (e.clientY - r.top) / r.height };
    });
    canvas.addEventListener('mousemove', (e) => {
      if (!dragStart || editMode === 'none') return;
      const r = canvas.getBoundingClientRect();
      const nx = Math.max(0, Math.min(1, (e.clientX - r.left) / r.width));
      const ny = Math.max(0, Math.min(1, (e.clientY - r.top) / r.height));
      geometryDirty = true;
      if (editMode === 'roi') {
        roi = { x: Math.min(dragStart.x, nx), y: Math.min(dragStart.y, ny), w: Math.abs(nx - dragStart.x), h: Math.abs(ny - dragStart.y) };
      } else if (editMode === 'line') {
        countLine = { x1: dragStart.x, y1: dragStart.y, x2: nx, y2: ny };
      }
      drawOverlayOnCanvas(canvas, Object.assign({}, visData || {}, { roi, counting_line: countLine }));
    });
    window.addEventListener('mouseup', () => { dragStart = null; });

    document.getElementById('vp-save-geom').addEventListener('click', () => {
      S.apiFetch('/api/vision/config', { method: 'POST', body: { roi, counting_line: countLine } })
        .then(() => { geometryDirty = false; S.toast('ROI and counting line applied for this session'); refresh(); })
        .catch((e) => S.toast('Save failed: ' + e.message, 'err'));
    });
    document.getElementById('vp-apply-cam').addEventListener('click', () => {
      S.apiFetch('/api/vision/config', {
        method: 'POST',
        body: {
          exposure: Number(document.getElementById('vp-exp').value),
          target_fps: Number(document.getElementById('vp-fps').value)
        }
      }).then(() => { S.toast('Camera settings updated'); refresh(); }).catch((e) => S.toast('Camera update failed: ' + e.message, 'err'));
    });
    document.getElementById('vp-reset-cnt').addEventListener('click', () => {
      S.apiFetch('/api/vision/config', { method: 'POST', body: { reset_counts: true } })
        .then(() => { S.toast('Vehicle counters reset'); refresh(); })
        .catch((e) => S.toast('Reset failed: ' + e.message, 'err'));
    });
  }

  function fetchCameraFrame() {
    if (!S.state.connected || previewPending) return;
    previewPending = true;
    const img = new Image();
    img.onload = () => {
      previewPending = false;
      lastFrameImg = img;
      const ov = document.getElementById('vp-cam-overlay');
      if (ov) ov.classList.add('hidden');
      const mc = document.getElementById('canvas-vision-main');
      if (mc && S.state.activePage === 'vision') drawOverlayOnCanvas(mc, visData);
      const mini = document.getElementById('canvas-cam-mini');
      if (mini && S.state.activePage === 'analyzer') drawOverlayOnCanvas(mini, visData);
    };
    img.onerror = () => {
      previewPending = false;
      lastFrameImg = null;
      renderPage();
      const ov = document.getElementById('vp-cam-overlay');
      if (ov) ov.classList.remove('hidden');
    };
    img.src = '/api/camera/frame?t=' + Date.now();
  }

  async function refresh() {
    try {
      visData = await S.apiFetch('/api/vision/status');
      if (!geometryDirty && visData?.roi) roi = visData.roi;
      if (!geometryDirty && visData?.counting_line) countLine = visData.counting_line;
    } catch (_) { visData = null; lastFrameImg = null; }
    renderPage();
  }

  function renderPage() {
    const v = visData || {};
    const badge = document.getElementById('vp-cam-badge');
    const ov = document.getElementById('vp-cam-overlay');
    if (badge) {
      badge.textContent = v.running ? `OV5640 ${S.fmtNum(v.fps, 1)} FPS` : !v.available ? 'CAMERA UNAVAILABLE'
        : !v.capture_allowed ? 'VISION PAUSED BY MODE / GOVERNOR' : v.camera_status === 'CAPTURE_ERROR' ? 'CAMERA RETRYING' : 'WAITING FOR FRAME';
      badge.className = 'badge ' + (v.running ? 'badge-ok' : 'badge-warn');
    }
    if (ov) {
      ov.classList.toggle('hidden', Boolean(v.running && lastFrameImg));
      ov.textContent = badge?.textContent || 'WAITING FOR FRAME';
    }
    const mb = document.getElementById('vp-model-badge');
    if (mb) mb.textContent = v.model_status === 'SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED'
      ? 'SYNTHETIC PROTOTYPE' : (v.model_status || '--');

    const c = v.counts || {};
    const set = (id, val) => { const e = document.getElementById(id); if (e) e.textContent = val; };
    set('vp-c-moto', c.motorcycle != null ? String(c.motorcycle) : '--');
    set('vp-c-car', c.car != null ? String(c.car) : '--');
    set('vp-c-van', c.van != null ? String(c.van) : '--');
    set('vp-c-heavy', c.heavy_vehicle != null ? String(c.heavy_vehicle) : '--');

    const ttb = document.querySelector('#vp-tracks-tbl tbody');
    if (ttb) {
      const trs = Array.isArray(v.tracks) ? v.tracks : [];
      ttb.innerHTML = trs.length
        ? trs.map((t) => `<tr><td>#${t.id}</td><td>${S.escHtml(t.label || '--')}</td><td>${S.isFiniteNum(t.confidence) ? (t.confidence * 100).toFixed(0) + '%' : '--'}</td><td>${t.bbox ? `${t.bbox.x.toFixed(2)},${t.bbox.y.toFixed(2)}` : '--'}</td><td>${S.escHtml(t.state || 'TRACKED')}</td></tr>`).join('')
        : '<tr><td colspan="5" class="muted">No active tracks</td></tr>';
    }

    const ftb = document.querySelector('#vp-fusion-tbl tbody');
    if (ftb) {
      const evs = Array.isArray(v.fusion_events) ? v.fusion_events : [];
      ftb.innerHTML = evs.length
        ? evs.map((e) => `<tr>
            <td>${S.escHtml(e.timestamp || '--')}</td>
            <td>${S.fmtDb(e.laeq)}</td>
            <td>${S.fmtDb(e.lcpeak)}</td>
            <td>${S.escHtml(e.acoustic_class || '--')}</td>
            <td>${S.escHtml(e.visual_summary || '--')}</td>
            <td><span class="badge badge-info">${S.escHtml(e.association_type || 'TEMPORAL_CORRELATION_ONLY')}</span></td>
            <td>${e.overlapping_sources ? '<span class="badge badge-warn">UNRESOLVED_OVERLAPPING_SOURCES</span>' : 'Single'}</td>
          </tr>`).join('')
        : '<tr><td colspan="7" class="muted">No multimodal correlation events</td></tr>';
    }

    const mc = document.getElementById('canvas-vision-main');
    if (mc) drawOverlayOnCanvas(mc, v);
  }

  S.on('init', buildPage);
  S.on('connection', (connected) => {
    if (!connected) { visData = null; lastFrameImg = null; renderPage(); }
  });
  S.on('page:enter', (p) => {
    if (camTimer) { clearInterval(camTimer); camTimer = null; }
    if (p === 'vision') {
      refresh().then(() => {
        const fps = document.getElementById('vp-fps');
        const exposure = document.getElementById('vp-exp');
        if (fps && Number.isInteger(visData?.target_fps)) fps.value = visData.target_fps;
        if (exposure && Number.isInteger(visData?.exposure)) exposure.value = visData.exposure;
        fetchCameraFrame();
      });
      camTimer = setInterval(() => { refresh(); fetchCameraFrame(); }, 1200);
    }
  });

  S.vision = { drawOverlayOnCanvas, refresh };
})(window.SUARA);
