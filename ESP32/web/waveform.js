
'use strict';

(function (S) {
  const windowSeconds = 10;
  let frame = null;
  let hoverIndex = -1;
  let heldFrame = null;
  let latestFrame = null;
  let lastLoggedFrame = null;
  const recorded = [];
  const maxRecords = 3600;
  let nextRecordAt = 0;
  let nextCaptureAt = 0;
  let capture = null;
  let captureCount = 0;
  let nextCalCheckAt = 0;

  function updateCalibrationCheck() {
    const now = Date.now();
    if (now < nextCalCheckAt) return;
    nextCalCheckAt = now + 10000;
    const m = S.state.metrics || {};
    const flags = m.quality_flags || [];
    let status = 'signal OK; use Calibration with a known reference SPL';
    if (!S.state.connected || !hasSignal()) status = 'no microphone signal';
    else if (flags.includes('DIGITAL_CLIPPING')) status = 'blocked by clipping';
    else if (flags.includes('SAMPLE_LOSS') || flags.includes('INSUFFICIENT_COVERAGE')) status = 'blocked by sample loss';
    document.getElementById('wf-cal-check').textContent =
      'Calibration readiness (every 10 s): ' + status;
  }

  function recordLatest() {
    if (!S.state.connected || !hasSignal() || !latestFrame || latestFrame === lastLoggedFrame) return;
    const timestamp = Date.now();
    if (timestamp < nextRecordAt) return;
    nextRecordAt = timestamp + 1000;
    recorded.push({ timestamp, frame: latestFrame });
    if (recorded.length > maxRecords) recorded.shift();
    lastLoggedFrame = latestFrame;
  }

  function hasSignal() {
    return S.state.metrics?.audio_hw?.mic_connected === true;
  }

  function hasWaveform() {
    return frame !== null;
  }

  function pointAge(index) {
    return (index + 0.5 - frame.count) * frame.meta / frame.sampleRateHz;
  }

  function update() {
    const available = hasWaveform();
    const badge = document.getElementById('wf-rec-state');
    badge.textContent = heldFrame ? 'SNAPSHOT' : !S.state.connected ? 'OFFLINE' : !hasSignal() ? 'NO MIC SIGNAL' : available ? 'LIVE' : 'WAITING';
    badge.className = 'chip mono ' + (S.state.connected && hasSignal() && available && !heldFrame ? 'chip-ok' : 'chip-muted');
    document.getElementById('wf-csv-btn').disabled = !recorded.length;
    document.getElementById('wf-hold-btn').disabled = !capture && !heldFrame;
    document.getElementById('wf-hold-btn').textContent = heldFrame ? 'Resume Live' : 'Review 10 s';
    document.getElementById('wf-capture-status').textContent = capture
      ? '10 s snapshots: ' + captureCount + ' (' + new Date(capture.timestamp).toLocaleTimeString() + ')'
      : 'First snapshot pending';
    document.getElementById('wf-log-status').textContent = recorded.length
      ? 'Logged: ' + recorded.length + ' | ' + new Date(recorded[recorded.length - 1].timestamp).toLocaleTimeString()
      : 'Waiting for first 1 s log';
    document.getElementById('wf-clip-ind').className = 'pill ' + (available && frame.clipped ? 'pill-err' : 'pill-off');
    document.getElementById('wf-gap-ind').className = 'pill ' + (available && frame.gap ? 'pill-warn' : 'pill-off');
    document.getElementById('wf-cursor').textContent = available && hoverIndex >= 0 && hoverIndex < frame.count
      ? pointAge(hoverIndex).toFixed(2) + ' s  [' + (frame.minVals[hoverIndex] / 32768).toFixed(3) + ', ' + (frame.maxVals[hoverIndex] / 32768).toFixed(3) + ']'
      : 'Hover: --';
    if (S.state.activePage === 'analyzer') draw();
  }

  function draw() {
    const prep = S.prepCanvas(document.getElementById('canvas-waveform'));
    if (!prep) return;
    const { ctx, w, h } = prep;
    const left = 38, right = w - 16, top = 18, bottom = h - 24;
    const mid = (top + bottom) / 2;
    const xAt = age => right + (age / windowSeconds) * (right - left);
    const available = hasWaveform();
    let scale = 1;
    if (available) {
      let peak = 0;
      for (let i = 0; i < frame.count; i++) {
        peak = Math.max(peak, Math.abs(frame.minVals[i]), Math.abs(frame.maxVals[i]));
      }
      scale = Math.min(1, Math.max(0.001, Math.pow(2, Math.ceil(Math.log2(peak / 32768 || 0.001)))));
    }
    const yAt = value => mid - value / scale * (bottom - top) / 2;

    ctx.fillStyle = '#0A1220';
    ctx.fillRect(0, 0, w, h);
    ctx.font = '10px ui-monospace, Consolas, monospace';
    ctx.fillStyle = '#94A3B8';
    ctx.strokeStyle = '#324763';
    ctx.lineWidth = 1;
    ctx.textBaseline = 'middle';
    ctx.textAlign = 'right';
    for (const value of [-scale, -scale / 2, 0, scale / 2, scale]) {
      const y = yAt(value);
      ctx.beginPath(); ctx.moveTo(left, y); ctx.lineTo(right, y); ctx.stroke();
      ctx.fillText(String(Number(value.toPrecision(2))), left - 5, y);
    }
    ctx.textAlign = 'center';
    for (const seconds of [-10, -8, -6, -4, -2, 0]) {
      const x = xAt(seconds);
      ctx.beginPath(); ctx.moveTo(x, top); ctx.lineTo(x, bottom); ctx.stroke();
      ctx.fillText(seconds === 0 ? 'Now' : seconds + ' s', x, bottom + 12);
    }

    if (!hasWaveform()) {
      const message = !S.state.connected ? 'Waiting for ESP32 connection'
        : !hasSignal() ? 'Waiting for microphone signal' : 'Waiting for waveform data';
      ctx.fillText(message, (left + right) / 2, mid - 12);
      return;
    }

    const binSeconds = frame.meta / frame.sampleRateHz;
    ctx.fillStyle = frame.clipped ? '#F87171' : '#38BDF8';
    for (let i = 0; i < frame.count; i++) {
      const age = pointAge(i);
      const x0 = Math.max(left, xAt(age - binSeconds / 2));
      const x1 = Math.min(right, xAt(age + binSeconds / 2));
      if (x1 <= x0) continue;
      const y = yAt(frame.maxVals[i] / 32768);
      ctx.fillRect(x0, y, x1 - x0, Math.max(1, yAt(frame.minVals[i] / 32768) - y));
    }
  }

  S.on('init', () => {
    document.getElementById('wf-src').addEventListener('change', event => {
      latestFrame = null;
      if (!heldFrame) frame = null;
      update();
      S.apiFetch('/api/metrics/config', {
        method: 'POST',
        body: { waveform_source: event.target.value, waveform_timebase_ms: windowSeconds * 1000 }
      }).catch(() => S.toast('Waveform source update failed', 'warn'));
    });
    document.getElementById('wf-hold-btn').addEventListener('click', () => {
      heldFrame = heldFrame ? null : capture?.frame;
      frame = heldFrame || latestFrame;
      hoverIndex = -1;
      update();
    });
    document.getElementById('wf-csv-btn').addEventListener('click', () => {
      if (!recorded.length) return;
      const rows = ['received_at_utc,seconds_before_frame,min_norm,max_norm,clip,gap'];
      for (const item of recorded) {
        const saved = item.frame;
        const timestamp = new Date(item.timestamp).toISOString();
        for (let i = 0; i < saved.count; i++) {
          const age = (saved.count - i - 0.5) * saved.meta / saved.sampleRateHz;
          if (age > 1) continue;
          rows.push([timestamp, age.toFixed(6), (saved.minVals[i] / 32768).toFixed(6),
            (saved.maxVals[i] / 32768).toFixed(6), Number(saved.clipped), Number(saved.gap)].join(','));
        }
      }
      S.downloadText('suara_waveform_1s_log.csv', rows.join('\n'), 'text/csv');
    });
    const canvas = document.getElementById('canvas-waveform');
    canvas.addEventListener('mousemove', event => {
      if (!hasWaveform()) return;
      const rect = canvas.getBoundingClientRect();
      const age = (event.clientX - rect.left - rect.width + 16) * windowSeconds / Math.max(1, rect.width - 54);
      hoverIndex = Math.floor(frame.count + age * frame.sampleRateHz / frame.meta);
      update();
    });
    canvas.addEventListener('mouseleave', () => { hoverIndex = -1; update(); });
    update();
  });
  S.on('ws:waveform', incoming => {
    if (!incoming.count || !incoming.meta || !incoming.sampleRateHz) return;
    if (!hasSignal()) return;
    latestFrame = incoming;
    const now = Date.now();
    if (!nextCaptureAt) nextCaptureAt = now + 10000;
    if (now >= nextCaptureAt && incoming.count * incoming.meta / incoming.sampleRateHz >= 9.95) {
      capture = { frame: incoming, timestamp: now };
      captureCount++;
      nextCaptureAt = now + 10000;
    }
    if (!nextRecordAt) nextRecordAt = Date.now() + 1000;
    recordLatest();
    if (!heldFrame) frame = incoming;
    update();
  });
  S.on('metrics', metrics => {
    updateCalibrationCheck();
    for (const metric of ['rms', 'peak']) {
      const value = metrics?.['waveform_' + metric + '_dbfs'];
      document.getElementById('wf-' + metric).textContent = hasSignal() && S.isFiniteNum(value) ? value.toFixed(1) + ' dBFS' : '--.-';
    }
    update();
  });
  S.on('connection', () => {
    if (!S.state.connected) nextCaptureAt = 0;
    updateCalibrationCheck();
    update();
  });
  S.on('page:enter', page => { if (page === 'analyzer') setTimeout(draw, 30); });
  window.addEventListener('resize', () => { if (S.state.activePage === 'analyzer') draw(); });

  S.waveformPlot = { draw };
})(window.SUARA);

