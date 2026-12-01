'use strict';

(function (S) {
  const cfg = {
    source: 'cal',
    durationSec: 5,
    livePreview: false
  };

  let isRecording = false;
  let recStartMs = 0;
  let recEndMs = 0;
  let lastFrameArrivedMs = 0;
  let recTimerHandle = null;
  let frameCount = 0;

  // Recorded points captured directly from incoming ESP32 binary WS waveform frames (type 0x02)
  // Each point: { tsMs, elapsedS, idx, minNorm, maxNorm, midNorm, rmsDbfs, laeqDba, clipped, gap }
  let recordedPoints = [];

  // Optional live preview buffer (used only when Live toggle is explicitly enabled)
  let liveMin = null;
  let liveMax = null;
  let clipped = false;
  let gap = false;
  let hoverIdx = -1;

  function latestMetricSnapshot() {
    const m = S.state.metrics || {};
    return {
      rmsDbfs: S.isFiniteNum(m.waveform_rms_dbfs) ? m.waveform_rms_dbfs : null,
      laeqDba: (S.isFiniteNum(m.laeq) && m.laeq >= -10) ? m.laeq : null
    };
  }

  function updateControlsUi() {
    const btnRec = document.getElementById('wf-rec-btn');
    const btnStop = document.getElementById('wf-stop-btn');
    const btnCsv = document.getElementById('wf-csv-btn');
    const btnClr = document.getElementById('wf-clear-btn');
    const badge = document.getElementById('wf-rec-state');

    if (btnRec) {
      btnRec.disabled = isRecording;
      btnRec.classList.toggle('recording', isRecording);
    }
    if (btnStop) btnStop.disabled = !isRecording;
    if (btnCsv) btnCsv.disabled = isRecording || recordedPoints.length === 0;
    if (btnClr) btnClr.disabled = isRecording || recordedPoints.length === 0;

    if (badge) {
      if (isRecording) {
        const el = (Date.now() - recStartMs) / 1000;
        const tgt = cfg.durationSec > 0 ? ` / ${cfg.durationSec.toFixed(0)}s` : ' (Manual)';
        badge.textContent = `● REC ${el.toFixed(1)}s${tgt} · ${recordedPoints.length} pts`;
        badge.className = 'chip chip-err mono';
      } else if (recordedPoints.length > 0) {
        const dur = recordedPoints[recordedPoints.length - 1].elapsedS;
        badge.textContent = `RECORDED · ${dur.toFixed(2)}s · ${recordedPoints.length} pts (${frameCount} frames)`;
        badge.className = 'chip chip-ok mono';
      } else if (cfg.livePreview) {
        badge.textContent = 'LIVE PREVIEW';
        badge.className = 'chip mono';
      } else {
        badge.textContent = 'READY';
        badge.className = 'chip chip-muted mono';
      }
    }
  }

  function startCapture() {
    if (isRecording) return;
    recordedPoints = [];
    frameCount = 0;
    clipped = false;
    gap = false;
    hoverIdx = -1;
    isRecording = true;
    recStartMs = Date.now();
    recEndMs = 0;
    lastFrameArrivedMs = recStartMs;

    if (recTimerHandle) clearInterval(recTimerHandle);
    recTimerHandle = setInterval(() => {
      if (!isRecording) return;
      const elapsedS = (Date.now() - recStartMs) / 1000;
      updateControlsUi();
      if (cfg.durationSec > 0 && elapsedS >= cfg.durationSec) {
        stopCapture(true);
      }
    }, 100);

    updateFlags();
    updateControlsUi();
    draw();
    S.toast(cfg.durationSec > 0
      ? `Capturing Time-Domain waveform (${cfg.durationSec}s)...`
      : 'Capturing Time-Domain waveform (click Stop when done)...');
  }

  function stopCapture(autoStopped) {
    if (!isRecording) return;
    isRecording = false;
    recEndMs = Date.now();
    if (recTimerHandle) { clearInterval(recTimerHandle); recTimerHandle = null; }
    updateControlsUi();
    draw();
    if (recordedPoints.length > 0) {
      const dur = recordedPoints[recordedPoints.length - 1].elapsedS;
      S.toast(`Captured ${recordedPoints.length} waveform points (${dur.toFixed(2)}s) — ready to export CSV`);
    } else if (autoStopped) {
      S.toast('No ESP32 waveform frames received during capture window', 'warn');
    }
  }

  function clearCapture() {
    if (isRecording) return;
    recordedPoints = [];
    frameCount = 0;
    hoverIdx = -1;
    clipped = false;
    gap = false;
    updateFlags();
    updateControlsUi();
    updateCursorHud();
    draw();
  }

  function exportCsv() {
    if (!recordedPoints.length) {
      S.toast('No recorded waveform data to export', 'warn');
      return;
    }
    const header = 'timestamp_ms,elapsed_s,sample_index,min_norm,max_norm,mid_norm,rms_dbfs,laeq_dba';
    const rows = [header];
    for (let i = 0; i < recordedPoints.length; i++) {
      const p = recordedPoints[i];
      rows.push([
        Math.round(p.tsMs),
        p.elapsedS.toFixed(4),
        p.idx,
        p.minNorm.toFixed(6),
        p.maxNorm.toFixed(6),
        p.midNorm.toFixed(6),
        p.rmsDbfs != null ? p.rmsDbfs.toFixed(2) : '',
        p.laeqDba != null ? p.laeqDba.toFixed(2) : ''
      ].join(','));
    }
    const iso = new Date(recStartMs || Date.now()).toISOString().replace(/[:.]/g, '-').slice(0, 19);
    S.downloadText(`suara_waveform_${iso}.csv`, rows.join('\n'), 'text/csv');
    S.toast(`Exported ${recordedPoints.length} points to CSV`);
  }

  function onWaveformFrame(frame) {
    if (!frame || !frame.minVals || !frame.maxVals) return;
    liveMin = frame.minVals;
    liveMax = frame.maxVals;

    if (isRecording) {
      const now = Date.now();
      const spanMs = Math.max(50, now - lastFrameArrivedMs);
      const frameStartMs = Math.max(recStartMs, now - spanMs);
      lastFrameArrivedMs = now;
      frameCount++;

      if (frame.clipped) clipped = true;
      if (frame.gap) gap = true;

      const snap = latestMetricSnapshot();
      const n = frame.minVals.length;
      const baseIdx = recordedPoints.length;
      for (let i = 0; i < n; i++) {
        const frac = n > 1 ? i / (n - 1) : 0;
        const tsMs = frameStartMs + frac * spanMs;
        const elapsedS = Math.max(0, (tsMs - recStartMs) / 1000);
        const minNorm = Math.max(-1, Math.min(1, frame.minVals[i] / 32768));
        const maxNorm = Math.max(-1, Math.min(1, frame.maxVals[i] / 32768));
        recordedPoints.push({
          tsMs,
          elapsedS,
          idx: baseIdx + i,
          minNorm,
          maxNorm,
          midNorm: (minNorm + maxNorm) * 0.5,
          rmsDbfs: snap.rmsDbfs,
          laeqDba: snap.laeqDba,
          clipped: Boolean(frame.clipped),
          gap: Boolean(frame.gap)
        });
      }
      updateFlags();
      updateControlsUi();
      draw();
      return;
    }

    if (cfg.livePreview) {
      clipped = Boolean(frame.clipped);
      gap = Boolean(frame.gap);
      updateFlags();
      draw();
    }
  }

  function updateMetrics(m) {
    const elRms = document.getElementById('wf-rms');
    const elPeak = document.getElementById('wf-peak');
    if (elRms) {
      elRms.textContent = m && S.isFiniteNum(m.waveform_rms_dbfs)
        ? m.waveform_rms_dbfs.toFixed(1) + ' dBFS'
        : '--.-';
    }
    if (elPeak) {
      elPeak.textContent = m && S.isFiniteNum(m.waveform_peak_dbfs)
        ? m.waveform_peak_dbfs.toFixed(1) + ' dBFS'
        : '--.-';
    }
    if (m && Array.isArray(m.quality_flags) && !recordedPoints.length) {
      clipped = m.quality_flags.includes('DIGITAL_CLIPPING') || m.quality_flags.includes('CLIPPED');
      gap = m.quality_flags.includes('SAMPLE_LOSS') || m.quality_flags.includes('DMA_OVERRUN');
      updateFlags();
    }
  }

  function updateFlags() {
    const elClip = document.getElementById('wf-clip-ind');
    const elGap = document.getElementById('wf-gap-ind');
    if (elClip) elClip.className = 'pill ' + (clipped ? 'pill-err' : 'pill-off');
    if (elGap) elGap.className = 'pill ' + (gap ? 'pill-warn' : 'pill-off');
  }

  function updateCursorHud() {
    const hud = document.getElementById('wf-cursor');
    if (!hud) return;
    if (hoverIdx >= 0 && hoverIdx < recordedPoints.length) {
      const p = recordedPoints[hoverIdx];
      const amp = Math.max(Math.abs(p.minNorm), Math.abs(p.maxNorm));
      hud.textContent = `t=${p.elapsedS.toFixed(2)}s [${p.minNorm.toFixed(3)}, ${p.maxNorm.toFixed(3)}] amp=${amp.toFixed(3)}`;
    } else if (recordedPoints.length > 0) {
      hud.textContent = 'Hover wave to inspect';
    } else {
      hud.textContent = 'Hover: --';
    }
  }

  function draw() {
    const canvas = document.getElementById('canvas-waveform');
    const prep = S.prepCanvas(canvas);
    if (!prep) return;
    const { ctx, w, h } = prep;
    const padL = 38, padR = 12, padT = 18, padB = 24;
    const pw = w - padL - padR;
    const ph = h - padT - padB;
    const midY = padT + ph / 2;

    const bgGrad = ctx.createLinearGradient(0, padT, 0, padT + ph);
    bgGrad.addColorStop(0, '#070C14');
    bgGrad.addColorStop(0.5, '#0A1220');
    bgGrad.addColorStop(1, '#070C14');
    ctx.fillStyle = bgGrad;
    ctx.fillRect(0, 0, w, h);

    // Amplitude grid (+1, +0.5, 0, -0.5, -1)
    ctx.save();
    ctx.font = '9.5px ui-monospace, Consolas, monospace';
    ctx.textAlign = 'right';
    ctx.textBaseline = 'middle';
    [1, 0.5, 0, -0.5, -1].forEach((lvl) => {
      const y = Math.round(midY - lvl * (ph / 2)) + 0.5;
      ctx.strokeStyle = lvl === 0 ? 'rgba(148, 163, 184, 0.35)' : 'rgba(51, 72, 99, 0.45)';
      ctx.setLineDash(lvl === 0 ? [] : [3, 3]);
      ctx.lineWidth = 1;
      ctx.beginPath(); ctx.moveTo(padL, y); ctx.lineTo(padL + pw, y); ctx.stroke();
      ctx.fillStyle = '#94A3B8';
      ctx.fillText(lvl === 0 ? '0' : (lvl > 0 ? '+' + lvl : String(lvl)), padL - 5, y);
    });

    const totalSec = recordedPoints.length > 0
      ? Math.max(0.1, recordedPoints[recordedPoints.length - 1].elapsedS)
      : (cfg.durationSec > 0 ? cfg.durationSec : 5);

    ctx.textAlign = 'center';
    ctx.textBaseline = 'top';
    ctx.strokeStyle = 'rgba(51, 72, 99, 0.4)';
    ctx.setLineDash([3, 3]);
    for (let t = 0; t <= 4; t++) {
      const x = Math.round(padL + (t / 4) * pw) + 0.5;
      ctx.beginPath(); ctx.moveTo(x, padT); ctx.lineTo(x, padT + ph); ctx.stroke();
      ctx.fillText(((t / 4) * totalSec).toFixed(2) + 's', x, padT + ph + 5);
    }
    ctx.restore();

    // Render recorded capture (primary mode)
    if (recordedPoints.length > 0 && (!cfg.livePreview || isRecording)) {
      const n = recordedPoints.length;
      const wfGrad = ctx.createLinearGradient(0, padT, 0, padT + ph);
      if (clipped) {
        wfGrad.addColorStop(0, '#FCA5A5');
        wfGrad.addColorStop(0.5, '#F87171');
        wfGrad.addColorStop(1, '#FCA5A5');
      } else {
        wfGrad.addColorStop(0, '#7DD3FC');
        wfGrad.addColorStop(0.5, '#38BDF8');
        wfGrad.addColorStop(1, '#7DD3FC');
      }
      ctx.strokeStyle = wfGrad;
      ctx.lineWidth = Math.max(1.1, Math.min(2.4, pw / n));
      ctx.beginPath();
      for (let i = 0; i < n; i++) {
        const p = recordedPoints[i];
        const x = padL + (i / Math.max(1, n - 1)) * pw;
        const yTop = midY - p.maxNorm * (ph / 2);
        const yBot = midY - p.minNorm * (ph / 2);
        ctx.moveTo(x, yTop);
        ctx.lineTo(x, Math.max(yTop + 1.2, yBot));
      }
      ctx.stroke();

      // Interactive hover crosshair on recorded waveform
      if (hoverIdx >= 0 && hoverIdx < n) {
        const hx = padL + (hoverIdx / Math.max(1, n - 1)) * pw;
        ctx.strokeStyle = 'rgba(248, 250, 252, 0.5)';
        ctx.lineWidth = 1;
        ctx.beginPath(); ctx.moveTo(hx, padT); ctx.lineTo(hx, padT + ph); ctx.stroke();
      }
    } else if (cfg.livePreview && liveMin && liveMax && liveMin.length > 0) {
      // Optional live preview peek
      const n = liveMin.length;
      ctx.strokeStyle = '#22D3EE';
      ctx.lineWidth = Math.max(1.2, pw / n);
      ctx.beginPath();
      for (let i = 0; i < n; i++) {
        const x = padL + (i / Math.max(1, n - 1)) * pw;
        const mn = Math.max(-1, Math.min(1, liveMin[i] / 32768));
        const mx = Math.max(-1, Math.min(1, liveMax[i] / 32768));
        ctx.moveTo(x, midY - mx * (ph / 2));
        ctx.lineTo(x, Math.max(midY - mx * (ph / 2) + 1.2, midY - mn * (ph / 2)));
      }
      ctx.stroke();
    } else {
      // Clean helpful empty state before recording
      const bw = Math.min(440, pw * 0.88);
      const bx = padL + (pw - bw) / 2;
      const by = midY - 24;
      ctx.fillStyle = 'rgba(17, 26, 38, 0.92)';
      ctx.fillRect(bx, by, bw, 48);
      ctx.strokeStyle = '#324763';
      ctx.strokeRect(bx, by, bw, 48);
      ctx.fillStyle = '#E2E8F0';
      ctx.font = '600 11.5px system-ui, -apple-system, sans-serif';
      ctx.textAlign = 'center';
      ctx.textBaseline = 'middle';
      ctx.fillText(
        isRecording
          ? 'Recording — waiting for incoming ESP32-S3 waveform frames...'
          : 'Press Record to capture incoming Time-Domain waveform from ESP32-S3',
        padL + pw / 2,
        by + 17
      );
      ctx.fillStyle = '#8FA3BA';
      ctx.font = '10.5px ui-monospace, Consolas, monospace';
      const micOk = S.state.metrics && S.state.metrics.audio_hw && S.state.metrics.audio_hw.mic_connected;
      const stTxt = S.state.connected
        ? `ESP32 Online · ${micOk ? 'Mic Live' : 'Mic No Signal'} · Ready to record & export CSV`
        : 'ESP32 Disconnected · Reconnecting...';
      ctx.fillText(stTxt, padL + pw / 2, by + 35);
    }

    ctx.fillStyle = '#8FA3BA';
    ctx.font = '600 10px ui-monospace, Consolas, monospace';
    ctx.textAlign = 'left';
    ctx.textBaseline = 'top';
    const modeLbl = isRecording ? 'RECORDING' : (recordedPoints.length > 0 ? 'RECORDED CAPTURE' : (cfg.livePreview ? 'LIVE PREVIEW' : 'CAPTURE READY'));
    ctx.fillText(`${modeLbl} · Path: ${cfg.source.toUpperCase()}`, padL + 6, 4);
  }

  function sendConfig() {
    S.apiFetch('/api/metrics/config', {
      method: 'POST',
      body: { waveform_source: cfg.source }
    }).catch(() => {});
  }

  function bindControls() {
    const canvas = document.getElementById('canvas-waveform');
    const btnRec = document.getElementById('wf-rec-btn');
    const btnStop = document.getElementById('wf-stop-btn');
    const selDur = document.getElementById('wf-rec-dur');
    const btnCsv = document.getElementById('wf-csv-btn');
    const btnClr = document.getElementById('wf-clear-btn');
    const selSrc = document.getElementById('wf-src');
    const btnLive = document.getElementById('wf-live-btn');

    if (btnRec) btnRec.addEventListener('click', startCapture);
    if (btnStop) btnStop.addEventListener('click', () => stopCapture(false));
    if (selDur) selDur.addEventListener('change', () => { cfg.durationSec = Number(selDur.value) || 0; draw(); });
    if (btnCsv) btnCsv.addEventListener('click', exportCsv);
    if (btnClr) btnClr.addEventListener('click', clearCapture);
    if (selSrc) selSrc.addEventListener('change', () => { cfg.source = selSrc.value; sendConfig(); draw(); });
    if (btnLive) btnLive.addEventListener('click', () => {
      cfg.livePreview = !cfg.livePreview;
      btnLive.classList.toggle('active', cfg.livePreview);
      updateControlsUi();
      draw();
    });

    if (canvas) {
      canvas.addEventListener('mousemove', (e) => {
        if (!recordedPoints.length) return;
        const rect = canvas.getBoundingClientRect();
        const padL = 38, padR = 12;
        const pw = Math.max(1, rect.width - padL - padR);
        const x = e.clientX - rect.left - padL;
        if (x >= 0 && x <= pw) {
          hoverIdx = Math.max(0, Math.min(recordedPoints.length - 1, Math.round((x / pw) * (recordedPoints.length - 1))));
        } else {
          hoverIdx = -1;
        }
        updateCursorHud();
        draw();
      });
      canvas.addEventListener('mouseleave', () => { hoverIdx = -1; updateCursorHud(); draw(); });
    }
  }

  S.on('init', () => { bindControls(); updateControlsUi(); draw(); });
  S.on('ws:waveform', onWaveformFrame);
  S.on('metrics', updateMetrics);
  S.on('connection', () => draw());
  S.on('page:enter', (p) => { if (p === 'analyzer') setTimeout(draw, 30); });
  window.addEventListener('resize', () => { if (S.state.activePage === 'analyzer') draw(); });

  S.waveformPlot = { draw, startCapture, stopCapture, clearCapture, exportCsv, getRecordedPoints: () => recordedPoints };
})(window.SUARA);
