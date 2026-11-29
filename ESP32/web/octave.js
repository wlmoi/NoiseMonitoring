'use strict';

(function (S) {
  const cfg = {
    weighting: 'Z',
    window: '1s',
    showPeakHold: false,
    showRawOverlay: false,
    frozen: false,
    viewStart: 0,
    viewCount: 31,
    hoverIdx: -1,
    dragStartX: null,
    dragStartView: 0,
    yMin: 20,
    yMax: 120
  };

  let latestBands = null;
  let latestRaw = null;
  let latestPeak = null;
  let validMask = null;

  function isBandValidated(idx) {
    if (Array.isArray(validMask) && typeof validMask[idx] === 'boolean') return validMask[idx];
    return idx >= S.OCTAVE_VALID_MIN_IDX && idx <= S.OCTAVE_VALID_MAX_IDX;
  }

  function barPalette(weight, validated) {
    if (!validated) {
      return { top: 'rgba(245, 158, 11, 0.62)', bot: 'rgba(100, 116, 139, 0.16)', cap: '#F59E0B' };
    }
    if (weight === 'A') {
      return { top: 'rgba(56, 189, 248, 0.92)', bot: 'rgba(14, 116, 144, 0.22)', cap: '#7DD3FC' };
    }
    if (weight === 'C') {
      return { top: 'rgba(196, 181, 253, 0.92)', bot: 'rgba(109, 40, 217, 0.22)', cap: '#DDD6FE' };
    }
    return { top: 'rgba(74, 222, 128, 0.92)', bot: 'rgba(21, 128, 61, 0.22)', cap: '#86EFAC' };
  }

  function updateFromMetrics(m) {
    if (cfg.frozen || !m || !m.octave_31) return;
    const o = m.octave_31;
    const key = cfg.weighting.toLowerCase();
    const arr = Array.isArray(o[key]) ? o[key] : (Array.isArray(o.z) ? o.z : null);
    if (arr && arr.length === 31) latestBands = arr.slice();
    if (Array.isArray(o.raw) && o.raw.length === 31) latestRaw = o.raw.slice();
    if (Array.isArray(o.peak_hold) && o.peak_hold.length === 31) {
      latestPeak = o.peak_hold.slice();
    } else if (latestBands) {
      if (!latestPeak) latestPeak = new Array(31).fill(null);
      for (let i = 0; i < 31; i++) {
        const v = latestBands[i];
        if (S.isFiniteNum(v) && (!S.isFiniteNum(latestPeak[i]) || v > latestPeak[i])) {
          latestPeak[i] = v;
        }
      }
    }
    if (Array.isArray(o.valid_mask) && o.valid_mask.length === 31) validMask = o.valid_mask.slice();
    draw();
  }

  function updateFromFastFrame(frame) {
    if (cfg.frozen || !frame || !frame.values || frame.values.length !== 31) return;
    const arr = new Array(31);
    for (let i = 0; i < 31; i++) {
      const v = frame.values[i];
      arr[i] = Number.isFinite(v) ? v : null;
    }
    latestBands = arr;
    if (cfg.showPeakHold) {
      if (!latestPeak) latestPeak = new Array(31).fill(null);
      for (let i = 0; i < 31; i++) {
        if (S.isFiniteNum(arr[i]) && (!S.isFiniteNum(latestPeak[i]) || arr[i] > latestPeak[i])) {
          latestPeak[i] = arr[i];
        }
      }
    }
    draw();
  }

  function draw() {
    const canvas = document.getElementById('canvas-octave');
    const prep = S.prepCanvas(canvas);
    if (!prep) return;
    const { ctx, w, h } = prep;
    const padL = 44, padR = 14, padT = 22, padB = 28;
    const pw = w - padL - padR;
    const ph = h - padT - padB;

    // Plot backdrop gradient
    const bgGrad = ctx.createLinearGradient(0, padT, 0, padT + ph);
    bgGrad.addColorStop(0, '#070C14');
    bgGrad.addColorStop(1, '#0B1320');
    ctx.fillStyle = bgGrad;
    ctx.fillRect(0, 0, w, h);

    const startIdx = Math.max(0, Math.min(30, Math.floor(cfg.viewStart)));
    const count = Math.max(6, Math.min(31 - startIdx, Math.round(cfg.viewCount)));
    const endIdx = startIdx + count;
    const slotW = pw / count;

    // Unvalidated edge zones shading (20-50Hz and 10-20kHz)
    for (let i = startIdx; i < endIdx; i++) {
      if (!isBandValidated(i)) {
        const x = padL + (i - startIdx) * slotW;
        ctx.fillStyle = 'rgba(245, 158, 11, 0.055)';
        ctx.fillRect(x, padT, slotW, ph);
      }
    }

    // Subtle dashed horizontal dB gridlines
    ctx.save();
    ctx.font = '10px ui-monospace, Consolas, monospace';
    ctx.textAlign = 'right';
    ctx.textBaseline = 'middle';
    for (let db = cfg.yMin; db <= cfg.yMax; db += 10) {
      const y = Math.round(padT + ph - ((db - cfg.yMin) / (cfg.yMax - cfg.yMin)) * ph) + 0.5;
      const major = db % 20 === 0;
      ctx.strokeStyle = major ? 'rgba(51, 72, 99, 0.72)' : 'rgba(38, 53, 72, 0.38)';
      ctx.setLineDash(major ? [3, 3] : [1, 4]);
      ctx.lineWidth = 1;
      ctx.beginPath();
      ctx.moveTo(padL, y);
      ctx.lineTo(padL + pw, y);
      ctx.stroke();
      if (major) {
        ctx.fillStyle = '#94A3B8';
        ctx.fillText(String(db), padL - 6, y);
      }
    }
    ctx.restore();

    // Plot frame baseline & left axis
    ctx.strokeStyle = '#263548';
    ctx.lineWidth = 1;
    ctx.beginPath();
    ctx.moveTo(padL + 0.5, padT);
    ctx.lineTo(padL + 0.5, padT + ph + 0.5);
    ctx.lineTo(padL + pw, padT + ph + 0.5);
    ctx.stroke();

    // Validated zone vertical dashed boundaries
    [S.OCTAVE_VALID_MIN_IDX, S.OCTAVE_VALID_MAX_IDX + 1].forEach((bIdx) => {
      if (bIdx > startIdx && bIdx < endIdx) {
        const bx = Math.round(padL + (bIdx - startIdx) * slotW) + 0.5;
        ctx.save();
        ctx.strokeStyle = 'rgba(245, 158, 11, 0.55)';
        ctx.setLineDash([4, 4]);
        ctx.beginPath();
        ctx.moveTo(bx, padT);
        ctx.lineTo(bx, padT + ph);
        ctx.stroke();
        ctx.restore();
      }
    });

    const dbToY = (v) => padT + ph - (Math.max(cfg.yMin, Math.min(cfg.yMax, v)) - cfg.yMin) / (cfg.yMax - cfg.yMin) * ph;

    // Bars with smooth vertical gradient fills
    for (let i = startIdx; i < endIdx; i++) {
      const x = padL + (i - startIdx) * slotW;
      const barPad = Math.max(2, slotW * 0.16);
      const bw = Math.max(3, slotW - barPad * 2);
      const valid = isBandValidated(i);

      if (i === cfg.hoverIdx) {
        ctx.fillStyle = 'rgba(56, 189, 248, 0.13)';
        ctx.fillRect(x, padT, slotW, ph);
      }

      const val = latestBands ? latestBands[i] : null;
      if (S.isFiniteNum(val)) {
        const y = dbToY(val);
        const bh = Math.max(2, padT + ph - y);
        const pal = barPalette(cfg.weighting, valid);
        const grad = ctx.createLinearGradient(0, y, 0, padT + ph);
        grad.addColorStop(0, pal.top);
        grad.addColorStop(1, pal.bot);
        ctx.fillStyle = grad;
        ctx.fillRect(x + barPad, y, bw, bh);

        // Crisp bright 2px top cap
        ctx.fillStyle = pal.cap;
        ctx.fillRect(x + barPad, y, bw, Math.min(2, bh));
      }

      // Raw overlay marker
      if (cfg.showRawOverlay && latestRaw && S.isFiniteNum(latestRaw[i])) {
        const ry = dbToY(latestRaw[i]);
        ctx.strokeStyle = '#F8FAFC';
        ctx.lineWidth = 1.5;
        ctx.beginPath();
        ctx.moveTo(x + barPad - 1, ry);
        ctx.lineTo(x + barPad + bw + 1, ry);
        ctx.stroke();
      }

      // Peak hold indicator
      if (cfg.showPeakHold && latestPeak && S.isFiniteNum(latestPeak[i])) {
        const py = dbToY(latestPeak[i]);
        ctx.fillStyle = '#F87171';
        ctx.fillRect(x + barPad, py - 2, bw, 2.2);
      }

      // Frequency tick labels
      const showLbl = count <= 20 || i % 2 === 0 || i === 5 || i === 17 || i === 26 || i === 30;
      if (showLbl) {
        ctx.fillStyle = i === cfg.hoverIdx ? '#F8FAFC' : (valid ? '#94A3B8' : '#F59E0B');
        ctx.font = i === cfg.hoverIdx ? '700 10px ui-monospace, Consolas, monospace' : '10px ui-monospace, Consolas, monospace';
        ctx.textAlign = 'center';
        ctx.textBaseline = 'top';
        ctx.fillText(S.OCTAVE_LABELS[i], x + slotW / 2, padT + ph + 6);
      }
    }

    // Top-left scale tag
    ctx.fillStyle = '#94A3B8';
    ctx.font = '600 10px ui-monospace, Consolas, monospace';
    ctx.textAlign = 'left';
    ctx.textBaseline = 'top';
    ctx.fillText(`dB(${cfg.weighting}) · ${cfg.window.toUpperCase()}${cfg.frozen ? ' · FROZEN' : ''}`, padL + 6, 5);

    // Disconnected / awaiting banner
    if (!S.state.connected && !latestBands) {
      const bw = Math.min(390, pw * 0.72);
      const bx = padL + (pw - bw) / 2;
      const by = padT + ph * 0.36;
      ctx.fillStyle = 'rgba(11, 17, 26, 0.88)';
      ctx.fillRect(bx, by, bw, 32);
      ctx.strokeStyle = '#334863';
      ctx.strokeRect(bx, by, bw, 32);
      ctx.fillStyle = '#94A3B8';
      ctx.textAlign = 'center';
      ctx.textBaseline = 'middle';
      ctx.font = '600 11px ui-monospace, Consolas, monospace';
      ctx.fillText('DISCONNECTED — AWAITING ESP32 31-BAND SPECTRUM', padL + pw / 2, by + 16);
    }

    updateCursorHud();
  }

  function updateCursorHud() {
    const hud = document.getElementById('oct-cursor');
    if (!hud) return;
    if (cfg.hoverIdx < 0 || cfg.hoverIdx >= 31) {
      hud.textContent = 'Cursor: --';
      return;
    }
    const i = cfg.hoverIdx;
    const f = S.OCTAVE_NOMINAL_HZ[i];
    const v = latestBands ? S.fmtDb(latestBands[i]) : '--.-';
    const pk = (cfg.showPeakHold && latestPeak) ? ' | Pk ' + S.fmtDb(latestPeak[i]) : '';
    const rw = (cfg.showRawOverlay && latestRaw) ? ' | Raw ' + S.fmtDb(latestRaw[i]) : '';
    const st = isBandValidated(i) ? 'VALIDATED' : 'UNVALIDATED';
    hud.textContent = `${f} Hz: ${v} dB(${cfg.weighting})${pk}${rw} [${st}]`;
  }

  function sendConfig() {
    S.apiFetch('/api/metrics/config', {
      method: 'POST',
      body: { octave_weighting: cfg.weighting, octave_window: cfg.window }
    }).catch(() => {});
  }

  function exportCsv() {
    const rows = ['band_index,nominal_hz,level_db,raw_db,peak_hold_db,weighting,window,validated'];
    for (let i = 0; i < 31; i++) {
      const lv = latestBands && S.isFiniteNum(latestBands[i]) ? latestBands[i].toFixed(3) : '';
      const rw = latestRaw && S.isFiniteNum(latestRaw[i]) ? latestRaw[i].toFixed(3) : '';
      const pk = latestPeak && S.isFiniteNum(latestPeak[i]) ? latestPeak[i].toFixed(3) : '';
      rows.push(`${i},${S.OCTAVE_NOMINAL_HZ[i]},${lv},${rw},${pk},${cfg.weighting},${cfg.window},${isBandValidated(i)}`);
    }
    S.downloadText(`suara_octave31_${cfg.weighting}_${cfg.window}.csv`, rows.join('\n'), 'text/csv');
  }

  function bindControls() {
    const canvas = document.getElementById('canvas-octave');
    const elW = document.getElementById('oct-weight');
    const elWin = document.getElementById('oct-win');
    const btnPeak = document.getElementById('oct-peak-btn');
    const btnRaw = document.getElementById('oct-raw-btn');
    const btnFrz = document.getElementById('oct-freeze-btn');
    const btnZoom = document.getElementById('oct-zoom-reset');
    const btnCsv = document.getElementById('oct-csv-btn');
    const btnPng = document.getElementById('oct-png-btn');
    const btnFs = document.getElementById('oct-fs-btn');

    if (elW) elW.addEventListener('change', () => { cfg.weighting = elW.value; sendConfig(); if (S.state.metrics) updateFromMetrics(S.state.metrics); else draw(); });
    if (elWin) elWin.addEventListener('change', () => { cfg.window = elWin.value; sendConfig(); draw(); });
    if (btnPeak) btnPeak.addEventListener('click', () => {
      cfg.showPeakHold = !cfg.showPeakHold;
      btnPeak.classList.toggle('active', cfg.showPeakHold);
      if (!cfg.showPeakHold) latestPeak = null;
      draw();
    });
    if (btnRaw) btnRaw.addEventListener('click', () => {
      cfg.showRawOverlay = !cfg.showRawOverlay;
      btnRaw.classList.toggle('active', cfg.showRawOverlay);
      draw();
    });
    if (btnFrz) btnFrz.addEventListener('click', () => {
      cfg.frozen = !cfg.frozen;
      btnFrz.classList.toggle('active', cfg.frozen);
      draw();
    });
    if (btnZoom) btnZoom.addEventListener('click', () => {
      cfg.viewStart = 0; cfg.viewCount = 31; draw();
    });
    if (btnCsv) btnCsv.addEventListener('click', exportCsv);
    if (btnPng) btnPng.addEventListener('click', () => S.exportCanvasPng(canvas, 'suara_octave31.png'));
    if (btnFs) btnFs.addEventListener('click', () => {
      const p = document.getElementById('panel-octave');
      if (p) { p.classList.toggle('is-fullscreen'); setTimeout(draw, 50); }
    });

    if (canvas) {
      canvas.addEventListener('mousemove', (e) => {
        const rect = canvas.getBoundingClientRect();
        const padL = 44, padR = 14;
        const pw = rect.width - padL - padR;
        const x = e.clientX - rect.left - padL;
        if (cfg.dragStartX !== null) {
          const dx = e.clientX - cfg.dragStartX;
          const shift = Math.round((-dx / Math.max(1, pw)) * cfg.viewCount);
          cfg.viewStart = Math.max(0, Math.min(31 - cfg.viewCount, cfg.dragStartView + shift));
          draw();
          return;
        }
        if (x >= 0 && x <= pw) {
          const rel = Math.floor((x / pw) * cfg.viewCount);
          cfg.hoverIdx = Math.max(0, Math.min(30, cfg.viewStart + rel));
        } else {
          cfg.hoverIdx = -1;
        }
        draw();
      });
      canvas.addEventListener('mouseleave', () => { cfg.hoverIdx = -1; cfg.dragStartX = null; draw(); });
      canvas.addEventListener('mousedown', (e) => { cfg.dragStartX = e.clientX; cfg.dragStartView = cfg.viewStart; });
      window.addEventListener('mouseup', () => { cfg.dragStartX = null; });
      canvas.addEventListener('wheel', (e) => {
        e.preventDefault();
        const dir = e.deltaY > 0 ? 3 : -3;
        const nextCount = Math.max(6, Math.min(31, cfg.viewCount + dir));
        const center = cfg.hoverIdx >= 0 ? cfg.hoverIdx : (cfg.viewStart + cfg.viewCount / 2);
        cfg.viewCount = nextCount;
        cfg.viewStart = Math.max(0, Math.min(31 - nextCount, Math.round(center - nextCount / 2)));
        draw();
      }, { passive: false });
    }
  }

  S.on('init', () => { bindControls(); draw(); });
  S.on('metrics', updateFromMetrics);
  S.on('ws:octave_fast', updateFromFastFrame);
  S.on('connection', () => draw());
  S.on('page:enter', (p) => { if (p === 'analyzer') setTimeout(draw, 30); });
  window.addEventListener('resize', () => { if (S.state.activePage === 'analyzer') draw(); });

  S.octavePlot = { draw, exportCsv };
})(window.SUARA);
