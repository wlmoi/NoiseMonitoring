'use strict';

(function (S) {
  const cfg = {
    fftSize: 4096,
    axis: 'log',
    unit: 'dbspl',
    showPeaks: true,
    showHold: false,
    frozen: false,
    hoverBin: -1
  };

  let bins = null;
  let holdBins = null;
  let sampleRateHz = 48000;
  let metaFftSize = 4096;

  function freqForBin(k, nBins) {
    return (k / Math.max(1, nBins - 1)) * (sampleRateHz / 2);
  }

  function yRange() {
    if (cfg.unit === 'dbfs') return { min: -120, max: 0, label: 'dBFS' };
    if (cfg.unit === 'psd') return { min: -40, max: 100, label: 'dB/Hz' };
    return { min: 0, max: 120, label: 'dB SPL' };
  }

  function findVisualPeaks(arr, nBins) {
    // Visual local-maxima annotations on ESP32-computed FFT bins (no DSP calculation)
    const peaks = [];
    for (let i = 2; i < nBins - 2; i++) {
      const v = arr[i];
      if (!Number.isFinite(v)) continue;
      if (v > arr[i - 1] && v >= arr[i + 1] && v > arr[i - 2] && v > arr[i + 2]) {
        peaks.push({ bin: i, val: v, freq: freqForBin(i, nBins) });
      }
    }
    peaks.sort((a, b) => b.val - a.val);
    return peaks.slice(0, 5);
  }

  function onFftFrame(frame) {
    if (cfg.frozen || !frame || !frame.values) return;
    bins = frame.values;
    sampleRateHz = frame.sampleRateHz || 48000;
    metaFftSize = frame.meta || cfg.fftSize;
    if (cfg.showHold) {
      if (!holdBins || holdBins.length !== bins.length) {
        holdBins = new Float32Array(bins);
      } else {
        for (let i = 0; i < bins.length; i++) {
          if (Number.isFinite(bins[i]) && (!Number.isFinite(holdBins[i]) || bins[i] > holdBins[i])) {
            holdBins[i] = bins[i];
          }
        }
      }
    }
    draw();
  }

  function freqToX(f, padL, pw) {
    const fMin = 20;
    const fMax = sampleRateHz / 2;
    if (cfg.axis === 'log') {
      const clamped = Math.max(fMin, Math.min(fMax, f));
      const t = (Math.log10(clamped) - Math.log10(fMin)) / (Math.log10(fMax) - Math.log10(fMin));
      return padL + t * pw;
    }
    return padL + (Math.max(0, Math.min(fMax, f)) / fMax) * pw;
  }

  function xToFreq(px, padL, pw) {
    const fMin = 20;
    const fMax = sampleRateHz / 2;
    const t = Math.max(0, Math.min(1, (px - padL) / Math.max(1, pw)));
    if (cfg.axis === 'log') {
      return Math.pow(10, Math.log10(fMin) + t * (Math.log10(fMax) - Math.log10(fMin)));
    }
    return t * fMax;
  }

  function draw() {
    const canvas = document.getElementById('canvas-fft');
    const prep = S.prepCanvas(canvas);
    if (!prep) return;
    const { ctx, w, h } = prep;
    const padL = 42, padR = 12, padT = 20, padB = 24;
    const pw = w - padL - padR;
    const ph = h - padT - padB;
    const yr = yRange();

    const bgGrad = ctx.createLinearGradient(0, padT, 0, padT + ph);
    bgGrad.addColorStop(0, '#070C14');
    bgGrad.addColorStop(1, '#0B1320');
    ctx.fillStyle = bgGrad;
    ctx.fillRect(0, 0, w, h);

    // Dashed horizontal & vertical gridlines
    ctx.save();
    ctx.strokeStyle = 'rgba(51, 72, 99, 0.52)';
    ctx.setLineDash([3, 3]);
    ctx.lineWidth = 1;
    ctx.fillStyle = '#94A3B8';
    ctx.font = '10px ui-monospace, Consolas, monospace';
    ctx.textAlign = 'right';
    ctx.textBaseline = 'middle';
    for (let yv = yr.min; yv <= yr.max; yv += 20) {
      const y = Math.round(padT + ph - ((yv - yr.min) / (yr.max - yr.min)) * ph) + 0.5;
      ctx.beginPath(); ctx.moveTo(padL, y); ctx.lineTo(padL + pw, y); ctx.stroke();
      ctx.fillText(String(yv), padL - 5, y);
    }

    const ticks = cfg.axis === 'log'
      ? [20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000]
      : [0, 4000, 8000, 12000, 16000, 20000, 24000];
    ctx.textAlign = 'center';
    ctx.textBaseline = 'top';
    ticks.forEach((f) => {
      if (f > sampleRateHz / 2) return;
      const x = Math.round(freqToX(f, padL, pw)) + 0.5;
      ctx.beginPath(); ctx.moveTo(x, padT); ctx.lineTo(x, padT + ph); ctx.stroke();
      const lbl = f >= 1000 ? (f / 1000) + 'k' : String(f);
      ctx.fillText(lbl, x, padT + ph + 5);
    });
    ctx.restore();

    // Axis frame
    ctx.strokeStyle = '#263548';
    ctx.lineWidth = 1;
    ctx.beginPath();
    ctx.moveTo(padL + 0.5, padT);
    ctx.lineTo(padL + 0.5, padT + ph + 0.5);
    ctx.lineTo(padL + pw, padT + ph + 0.5);
    ctx.stroke();

    const valToY = (v) => padT + ph - (Math.max(yr.min, Math.min(yr.max, v)) - yr.min) / (yr.max - yr.min) * ph;

    // Peak-hold curve
    if (cfg.showHold && holdBins && holdBins.length > 2) {
      ctx.strokeStyle = 'rgba(248, 113, 113, 0.7)';
      ctx.lineWidth = 1.1;
      ctx.beginPath();
      let started = false;
      for (let i = 1; i < holdBins.length; i++) {
        const v = holdBins[i];
        if (!Number.isFinite(v)) continue;
        const x = freqToX(freqForBin(i, holdBins.length), padL, pw);
        const y = valToY(v);
        if (!started) { ctx.moveTo(x, y); started = true; } else ctx.lineTo(x, y);
      }
      ctx.stroke();
    }

    // Main glowing FFT trace + translucent area gradient
    if (bins && bins.length > 2) {
      const pts = [];
      for (let i = 1; i < bins.length; i++) {
        const v = bins[i];
        if (!Number.isFinite(v)) continue;
        pts.push([freqToX(freqForBin(i, bins.length), padL, pw), valToY(v)]);
      }
      if (pts.length > 1) {
        const areaGrad = ctx.createLinearGradient(0, padT, 0, padT + ph);
        areaGrad.addColorStop(0, 'rgba(34, 211, 238, 0.24)');
        areaGrad.addColorStop(1, 'rgba(34, 211, 238, 0.01)');
        ctx.fillStyle = areaGrad;
        ctx.beginPath();
        ctx.moveTo(pts[0][0], padT + ph);
        for (let i = 0; i < pts.length; i++) ctx.lineTo(pts[i][0], pts[i][1]);
        ctx.lineTo(pts[pts.length - 1][0], padT + ph);
        ctx.closePath();
        ctx.fill();

        ctx.save();
        ctx.strokeStyle = '#22D3EE';
        ctx.lineWidth = 1.5;
        ctx.shadowColor = 'rgba(34, 211, 238, 0.55)';
        ctx.shadowBlur = 5;
        ctx.beginPath();
        ctx.moveTo(pts[0][0], pts[0][1]);
        for (let i = 1; i < pts.length; i++) ctx.lineTo(pts[i][0], pts[i][1]);
        ctx.stroke();
        ctx.restore();
      }

      // Peak markers & harmonics
      if (cfg.showPeaks) {
        const peaks = findVisualPeaks(bins, bins.length);
        if (peaks.length > 0) {
          const f0 = peaks[0].freq;
          ctx.save();
          ctx.strokeStyle = 'rgba(196, 181, 253, 0.42)';
          ctx.setLineDash([3, 3]);
          for (let hIdx = 2; hIdx <= 4; hIdx++) {
            const hf = f0 * hIdx;
            if (hf < sampleRateHz / 2) {
              const hx = freqToX(hf, padL, pw);
              ctx.beginPath(); ctx.moveTo(hx, padT); ctx.lineTo(hx, padT + ph); ctx.stroke();
            }
          }
          ctx.restore();

          peaks.forEach((pk, idx) => {
            const px = freqToX(pk.freq, padL, pw);
            const py = valToY(pk.val);
            ctx.fillStyle = idx === 0 ? '#F59E0B' : '#38BDF8';
            ctx.beginPath(); ctx.arc(px, py, 3.2, 0, Math.PI * 2); ctx.fill();
            if (idx < 3) {
              const fl = pk.freq >= 1000 ? (pk.freq / 1000).toFixed(2) + 'k' : pk.freq.toFixed(0);
              const tag = `${fl}Hz`;
              ctx.font = '600 9.5px ui-monospace, Consolas, monospace';
              const tw = ctx.measureText(tag).width + 6;
              const ty = Math.max(padT + 12, py - 6);
              ctx.fillStyle = 'rgba(11, 17, 26, 0.85)';
              ctx.fillRect(px - tw / 2, ty - 11, tw, 12);
              ctx.fillStyle = idx === 0 ? '#FCD34D' : '#E2E8F0';
              ctx.textAlign = 'center';
              ctx.textBaseline = 'bottom';
              ctx.fillText(tag, px, ty);
            }
          });
        }
      }

      // Interactive cursor crosshair
      if (cfg.hoverBin >= 0 && cfg.hoverBin < bins.length) {
        const hf = freqForBin(cfg.hoverBin, bins.length);
        const hx = freqToX(hf, padL, pw);
        const hv = bins[cfg.hoverBin];
        ctx.strokeStyle = 'rgba(226, 232, 240, 0.35)';
        ctx.beginPath(); ctx.moveTo(hx, padT); ctx.lineTo(hx, padT + ph); ctx.stroke();
        if (Number.isFinite(hv)) {
          const hy = valToY(hv);
          ctx.fillStyle = '#F8FAFC';
          ctx.beginPath(); ctx.arc(hx, hy, 3, 0, Math.PI * 2); ctx.fill();
        }
      }
    } else {
      const bw = Math.min(280, pw * 0.78);
      const bx = padL + (pw - bw) / 2;
      const by = padT + ph * 0.36;
      ctx.fillStyle = 'rgba(11, 17, 26, 0.88)';
      ctx.fillRect(bx, by, bw, 30);
      ctx.strokeStyle = '#334863';
      ctx.strokeRect(bx, by, bw, 30);
      ctx.fillStyle = '#94A3B8';
      ctx.textAlign = 'center';
      ctx.textBaseline = 'middle';
      ctx.font = '600 10.5px ui-monospace, Consolas, monospace';
      ctx.fillText('AWAITING ESP32 BINARY FFT FRAMES', padL + pw / 2, by + 15);
    }

    ctx.fillStyle = '#94A3B8';
    ctx.font = '600 10px ui-monospace, Consolas, monospace';
    ctx.textAlign = 'left';
    ctx.textBaseline = 'top';
    ctx.fillText(`${metaFftSize}-pt · ${yr.label}${cfg.frozen ? ' · FROZEN' : ''}`, padL + 6, 4);
    updateCursorHud();
  }

  function updateCursorHud() {
    const hud = document.getElementById('fft-cursor');
    if (!hud) return;
    if (!bins || cfg.hoverBin < 0 || cfg.hoverBin >= bins.length) {
      hud.textContent = 'Cursor: --';
      return;
    }
    const f = freqForBin(cfg.hoverBin, bins.length);
    const v = bins[cfg.hoverBin];
    hud.textContent = `${f.toFixed(1)} Hz : ${S.fmtDb(v)} ${yRange().label}`;
  }

  function sendConfig() {
    S.apiFetch('/api/metrics/config', {
      method: 'POST',
      body: { fft_size: cfg.fftSize, fft_unit: cfg.unit }
    }).catch(() => {});
  }

  function exportCsv() {
    const rows = [`bin,freq_hz,magnitude_${cfg.unit}`];
    if (bins) {
      for (let i = 0; i < bins.length; i++) {
        rows.push(`${i},${freqForBin(i, bins.length).toFixed(2)},${Number.isFinite(bins[i]) ? bins[i].toFixed(3) : ''}`);
      }
    }
    S.downloadText(`suara_fft_${metaFftSize}_${cfg.unit}.csv`, rows.join('\n'), 'text/csv');
  }

  function bindControls() {
    const canvas = document.getElementById('canvas-fft');
    const elSize = document.getElementById('fft-size');
    const elAxis = document.getElementById('fft-axis');
    const elUnit = document.getElementById('fft-unit');
    const btnPeaks = document.getElementById('fft-peaks-btn');
    const btnHold = document.getElementById('fft-hold-btn');
    const btnFrz = document.getElementById('fft-freeze-btn');
    const btnCsv = document.getElementById('fft-csv-btn');
    const btnPng = document.getElementById('fft-png-btn');

    if (elSize) elSize.addEventListener('change', () => { cfg.fftSize = Number(elSize.value); holdBins = null; sendConfig(); draw(); });
    if (elAxis) elAxis.addEventListener('change', () => { cfg.axis = elAxis.value; draw(); });
    if (elUnit) elUnit.addEventListener('change', () => { cfg.unit = elUnit.value; holdBins = null; sendConfig(); draw(); });
    if (btnPeaks) btnPeaks.addEventListener('click', () => { cfg.showPeaks = !cfg.showPeaks; btnPeaks.classList.toggle('active', cfg.showPeaks); draw(); });
    if (btnHold) btnHold.addEventListener('click', () => { cfg.showHold = !cfg.showHold; if (!cfg.showHold) holdBins = null; btnHold.classList.toggle('active', cfg.showHold); draw(); });
    if (btnFrz) btnFrz.addEventListener('click', () => { cfg.frozen = !cfg.frozen; btnFrz.classList.toggle('active', cfg.frozen); draw(); });
    if (btnCsv) btnCsv.addEventListener('click', exportCsv);
    if (btnPng) btnPng.addEventListener('click', () => S.exportCanvasPng(canvas, 'suara_fft.png'));

    if (canvas) {
      canvas.addEventListener('mousemove', (e) => {
        if (!bins) return;
        const rect = canvas.getBoundingClientRect();
        const padL = 42, padR = 12;
        const pw = rect.width - padL - padR;
        const f = xToFreq(e.clientX - rect.left, padL, pw);
        const bin = Math.round((f / (sampleRateHz / 2)) * (bins.length - 1));
        cfg.hoverBin = Math.max(0, Math.min(bins.length - 1, bin));
        draw();
      });
      canvas.addEventListener('mouseleave', () => { cfg.hoverBin = -1; draw(); });
    }
  }

  S.on('init', () => { bindControls(); draw(); });
  S.on('ws:fft', onFftFrame);
  S.on('connection', () => draw());
  S.on('page:enter', (p) => { if (p === 'analyzer') setTimeout(draw, 30); });
  window.addEventListener('resize', () => { if (S.state.activePage === 'analyzer') draw(); });

  S.fftPlot = { draw, exportCsv };
})(window.SUARA);
