'use strict';

(function (S) {
  let interval = '60s';
  let windowMode = 'rolling';
  let activeViz = 'waveform';
  const eventLog = [];

  const FLAG_LABELS = {
    UNCALIBRATED: 'Not individually calibrated',
    FACTORY_ESTIMATE: 'Factory sensitivity estimate (Mode A)',
    PROFILE_EXPIRED: 'Calibration profile expired',
    PROFILE_MISMATCH: 'Calibration profile mismatch',
    TIME_UNSYNCHRONIZED: 'Clock not NTP-synchronized',
    INSUFFICIENT_DURATION: 'Integration duration still accumulating',
    INSUFFICIENT_COVERAGE: 'Sample coverage below target',
    SAMPLE_LOSS: 'Audio sample loss detected',
    DMA_OVERRUN: 'I2S DMA overrun detected',
    DIGITAL_CLIPPING: 'Digital clipping detected',
    ACOUSTIC_OVERLOAD_RISK: 'Acoustic overload risk',
    BELOW_VALIDATED_RANGE: 'Signal near/below noise floor',
    ABOVE_VALIDATED_RANGE: 'Signal above validated dynamic range',
    FREQUENCY_RANGE_UNVALIDATED: 'Edge bands (20–50 Hz / 10–20 kHz) unvalidated',
    FILTER_SETTLING: 'Digital filters settling',
    REFERENCE_UNAVAILABLE: 'External acoustic reference unavailable',
    ENVIRONMENT_UNVERIFIED: 'Weather/wind metadata unverified',
    STORAGE_FAILURE: 'Storage write failure'
  };

  function setText(id, val) {
    const el = document.getElementById(id);
    if (el) el.textContent = val;
  }

  function syncWindowModePills(wm) {
    const txt = (wm || windowMode || 'rolling').toUpperCase();
    ['laeq-wmode', 'lzeq-wmode', 'lceq-wmode'].forEach((id) => setText(id, txt));
  }

  function updateMeterBar(laeq) {
    const fill = document.getElementById('laeq-meter-fill');
    if (!fill) return;
    if (!S.isFiniteNum(laeq) || laeq < -10) {
      fill.style.width = '0%';
      return;
    }
    const pct = Math.max(0, Math.min(100, ((laeq - 30) / 80) * 100));
    fill.style.width = pct.toFixed(1) + '%';
  }

  function updateMicStatus(hw) {
    const hdrMic = document.getElementById('hdr-mic-badge');
    const heroMic = document.getElementById('hero-mic-pill');
    if (!hw) {
      if (hdrMic) { hdrMic.textContent = 'Mic: --'; hdrMic.className = 'pill-status pill-muted'; }
      if (heroMic) { heroMic.textContent = 'MIC --'; heroMic.className = 'mic-chip mic-off mono'; }
      return;
    }
    const live = Boolean(hw.mic_connected);
    const slot = hw.active_slot || 'LEFT';
    const pins = 'SD ' + (hw.sd_pin ?? '--') + ' / WS ' + (hw.ws_pin ?? '--') + ' / SCLK ' + (hw.sck_pin ?? '--');
    const tip = pins + ' | ' + `Slot: ${slot} | L peak: ${hw.left_peak_abs ?? '--'} | R peak: ${hw.right_peak_abs ?? '--'} | lag1 corr: ${S.fmtNum(hw.lag1_corr, 3)} | zero blks: ${hw.zero_blocks ?? 0}`;
    if (hdrMic) {
      hdrMic.textContent = live ? `INMP441 Connected (${slot[0]})` : 'No Signal (' + pins + ')';
      hdrMic.className = 'pill-status ' + (live ? 'pill-ok' : 'pill-warn');
      hdrMic.title = tip;
    }
    if (heroMic) {
      heroMic.textContent = live ? `INMP441 Connected (${slot})` : 'No Signal (' + pins + ')';
      heroMic.className = 'mic-chip mono ' + (live ? 'mic-live' : 'mic-off');
      heroMic.title = tip;
    }
  }

  function renderQualityNotices(flags, disconnected) {
    const btn = document.getElementById('btn-qflags-toggle');
    const sum = document.getElementById('qflags-summary');
    const list = document.getElementById('val-qflags');
    if (disconnected) {
      if (btn) btn.className = 'notice-btn notice-err';
      if (sum) sum.textContent = 'Disconnected';
      if (list) list.innerHTML = '<span class="notice-item is-err">Device WebSocket / HTTP link disconnected</span>';
      return;
    }
    const arr = Array.isArray(flags) ? flags : [];
    if (!arr.length) {
      if (btn) btn.className = 'notice-btn notice-ok';
      if (sum) sum.textContent = 'Nominal';
      if (list) list.innerHTML = '<span class="notice-item">All acoustic integrity checks nominal</span>';
      return;
    }
    const hasErr = arr.some((f) => /LOSS|CLIP|OVERLOAD|OVERRUN|FAILURE/i.test(f));
    if (btn) btn.className = 'notice-btn ' + (hasErr ? 'notice-err' : 'notice-warn');
    if (sum) sum.textContent = `${arr.length} Notice${arr.length === 1 ? '' : 's'}`;
    if (list) {
      list.innerHTML = arr.map((f) => {
        const isErr = /LOSS|CLIP|OVERLOAD|OVERRUN|FAILURE/i.test(f);
        const human = FLAG_LABELS[f] || f.replace(/_/g, ' ').toLowerCase();
        return `<span class="notice-item ${isErr ? 'is-err' : 'is-warn'}" title="${S.escHtml(f)}">${S.escHtml(human)}</span>`;
      }).join('');
    }
  }

  function renderDisconnected() {
    ['val-laeq', 'val-lzeq', 'val-lceq', 'val-laf', 'val-las', 'val-lafmax', 'val-lcpeak', 'val-l90', 'val-lae', 'val-lcmla']
      .forEach((id) => setText(id, '--.-'));
    ['unc-laeq', 'unc-lzeq', 'unc-lceq'].forEach((id) => setText(id, ''));
    const pEl = document.getElementById('part-laeq');
    if (pEl) { pEl.textContent = 'DISCONNECTED'; pEl.className = 'chip chip-err'; }
    setText('val-fs', '--');
    setText('val-dur', '--');
    setText('val-cov', '--');
    updateMeterBar(null);
    updateMicStatus(null);
    renderQualityNotices([], true);
  }

  function safeMetric(v, validOk) {
    if (!S.isFiniteNum(v) || v < -10) return null;
    if (validOk === false && v < 0) return null;
    return v;
  }

  function renderMetrics(m) {
    if (!m) { renderDisconnected(); return; }
    const mv = m.measurement_valid;

    const laeqVal = safeMetric(m.laeq, mv);
    const lzeqVal = safeMetric(m.lzeq, mv);
    const lceqVal = safeMetric(m.lceq, mv);

    setText('val-laeq', S.fmtDb(laeqVal));
    setText('val-lzeq', S.fmtDb(lzeqVal));
    setText('val-lceq', S.fmtDb(lceqVal));
    updateMeterBar(laeqVal);

    const intLbl = m.interval || interval;
    ['laeq-int', 'lzeq-int', 'lceq-int'].forEach((id) => setText(id, intLbl));
    syncWindowModePills(m.window_mode || windowMode);

    const uStr = S.isFiniteNum(m.uncertainty_db) ? `± ${m.uncertainty_db.toFixed(1)} dB` : '';
    setText('unc-laeq', uStr);
    setText('unc-lzeq', uStr);
    setText('unc-lceq', uStr);

    const pEl = document.getElementById('part-laeq');
    if (pEl) {
      if (mv === false) {
        pEl.textContent = `FLAGGED | ${S.fmtDuration(m.elapsed_s)}`;
        pEl.className = 'chip chip-warn';
      } else if (m.partial) {
        pEl.textContent = `PARTIAL | ${S.fmtDuration(m.elapsed_s)}`;
        pEl.className = 'chip chip-muted';
      } else {
        pEl.textContent = S.isFiniteNum(m.elapsed_s) ? `VALID | ${S.fmtDuration(m.elapsed_s)}` : 'VALID';
        pEl.className = 'chip chip-ok';
      }
    }

    // Compact 6-metric strip (clamped cleanly against sub-floor silence like -171 dB)
    setText('val-laf', S.fmtDb(safeMetric(m.laf, mv)));
    setText('val-las', S.fmtDb(safeMetric(m.las, mv)));
    setText('val-lafmax', S.fmtDb(safeMetric(m.lafmax, mv)));
    setText('val-lcpeak', S.fmtDb(safeMetric(m.lcpeak, mv)));
    setText('val-l90', S.fmtDb(safeMetric(m.l90, mv)));
    setText('val-lae', S.fmtDb(safeMetric(m.lae, mv)));
    setText('val-lcmla', S.isFiniteNum(m.lc_minus_la) ? m.lc_minus_la.toFixed(1) : '--.-');
    setText('val-fs', S.isFiniteNum(m.sample_rate_hz) ? (m.sample_rate_hz / 1000).toFixed(1) + ' kHz' : '--');
    setText('val-dur', S.fmtDuration(m.duration_s));
    setText('val-cov', S.isFiniteNum(m.coverage_pct) ? `${m.coverage_pct.toFixed(1)}%` : '--');

    updateMicStatus(m.audio_hw);
    renderQualityNotices(m.quality_flags, false);
    renderAudioClass(m.audio_class);
    if (m.mqtt) renderMqttSummary(m.mqtt);
    if (Array.isArray(m.events) && m.events.length) {
      m.events.forEach((ev) => pushEvent(ev));
      renderEventLog();
    }
    if (m.vision) renderVisionMini(m.vision);
  }

  function renderAudioClass(ac) {
    const badge = document.getElementById('ai-model-badge');
    const lbl = document.getElementById('ai-class-label');
    const conf = document.getElementById('ai-class-conf');
    const ambig = document.getElementById('ai-ambig-badge');
    const top3 = document.getElementById('ai-top3');
    if (!ac) return;
    const st = ac.status || 'UNAVAILABLE';
    if (badge) {
      badge.textContent = st === 'SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED' ? 'PROTOTYPE' : st;
      badge.className = 'badge ' + (st === 'MODEL_NOT_INSTALLED' ? 'badge-warn' : 'badge-info');
    }
    if (lbl) lbl.textContent = st === 'MODEL_NOT_INSTALLED' ? 'MODEL_NOT_INSTALLED' : (ac.label || 'unknown');
    if (conf) conf.textContent = S.isFiniteNum(ac.confidence) ? (ac.confidence * 100).toFixed(0) + '%' : '--%';
    if (ambig) ambig.textContent = ac.ambiguous ? 'Ambiguous / overlapping sources' : 'Advisory edge classification';
    if (top3 && Array.isArray(ac.top3)) {
      top3.innerHTML = ac.top3.slice(0, 3).map((item) => {
        const p = S.isFiniteNum(item.prob) ? item.prob : item.confidence;
        const pct = S.isFiniteNum(p) ? Math.max(0, Math.min(100, p * 100)) : 0;
        return `<div class="bar-row mono">
          <span>${S.escHtml(item.label || '--')}</span>
          <div class="bar-track"><div class="bar-fill" style="width:${pct.toFixed(1)}%"></div></div>
          <span>${pct.toFixed(0)}%</span>
        </div>`;
      }).join('');
    }
  }

  function renderVisionMini(v) {
    const badge = document.getElementById('vis-status-badge');
    if (badge) {
      badge.textContent = v && v.available ? `CAM ${S.fmtNum(v.fps, 1)} FPS` : 'CAMERA_UNAVAILABLE';
      badge.className = 'badge ' + (v && v.available ? 'badge-ok' : 'badge-neutral');
    }
    const c = (v && v.counts) || {};
    setText('vc-moto', c.motorcycle != null ? String(c.motorcycle) : '--');
    setText('vc-car', c.car != null ? String(c.car) : '--');
    setText('vc-van', c.van != null ? String(c.van) : '--');
    setText('vc-heavy', c.heavy_vehicle != null ? String(c.heavy_vehicle) : '--');
    setText('vc-total', c.total != null ? String(c.total) : '--');
  }

  function pushEvent(ev) {
    if (!ev) return;
    const key = (ev.event_id || ev.id || '') + '|' + (ev.timestamp_us || ev.timestamp || '');
    if (eventLog.length && eventLog[0]._k === key) return;
    eventLog.unshift(Object.assign({ _k: key }, ev));
    if (eventLog.length > 50) eventLog.pop();
  }

  function renderEventLog() {
    setText('evt-count-badge', String(eventLog.length));
    const tb = document.querySelector('#live-event-table tbody');
    if (!tb) return;
    if (!eventLog.length) {
      tb.innerHTML = '<tr><td colspan="4" class="muted">No events</td></tr>';
      return;
    }
    tb.innerHTML = eventLog.slice(0, 10).map((e) => `<tr>
      <td>${S.escHtml(e.timestamp || (e.timestamp_us ? S.fmtDuration(e.timestamp_us / 1e6) : '--'))}</td>
      <td>${S.escHtml(e.acoustic_class || e.type || '--')}</td>
      <td>${S.fmtDb(e.laeq)}</td>
      <td>${S.escHtml(e.association_type || e.flag || 'INFO')}</td>
    </tr>`).join('');
  }

  function renderMqttSummary(mq) {
    const badge = document.getElementById('mqtt-status-badge');
    if (badge) {
      badge.textContent = mq.connected ? 'MQTT: Online' : 'MQTT: Offline';
      badge.className = 'sr-mqtt' + (mq.connected ? ' ok' : '');
    }
    setText('hlth-mqtt-topic', mq.topic || '--');
    setText('hlth-mqtt-stat', `${mq.tx_ok ?? '--'} / ${mq.tx_err ?? '--'} / Q:${mq.queued ?? '--'}`);
  }

  function renderResourcesRibbon(response) {
    if (!response) return;
    const r = response.resources || response;
    const sramFree = r.internal_sram ? r.internal_sram.free : r.sram_free_bytes;
    const psramFree = r.psram ? r.psram.free : r.psram_free_bytes;
    const dspMs = r.dsp ? r.dsp.exec_ms : r.dsp_exec_ms;
    const dspDeadline = (r.dsp && r.dsp.deadline_ms) || 10.67;
    const c0 = r.cpu?.measured_core0_pct;
    const c1 = r.cpu?.measured_core1_pct;
    const upS = S.isFiniteNum(r.uptime_ms) ? r.uptime_ms / 1000 : r.uptime_s;

    setText('hlth-sram', S.fmtBytes(sramFree));
    setText('hlth-psram', S.fmtBytes(psramFree));
    setText('hlth-dsp', S.isFiniteNum(dspMs) ? `${dspMs.toFixed(2)} / ${dspDeadline.toFixed(2)} ms` : '-- / 10.67 ms');
    document.getElementById('hlth-dsp').classList.toggle('over-budget', S.isFiniteNum(dspMs) && dspMs > dspDeadline);
    setText('hlth-cpu', `${S.isFiniteNum(c0) ? c0.toFixed(0) + '%' : '--'} / ${S.isFiniteNum(c1) ? c1.toFixed(0) + '%' : '--'}`);
    if (S.isFiniteNum(upS)) setText('hlth-uptime', S.fmtDuration(upS));
  }

  function renderStatusSummary(st) {
    if (!st) return;
    if (S.isFiniteNum(st.uptime_s)) setText('hlth-uptime', S.fmtDuration(st.uptime_s));
    if (st.gps_valid) setText('hlth-gps', `${S.fmtNum(st.lat, 5)}, ${S.fmtNum(st.lon, 5)}`);
    else setText('hlth-gps', 'No Fix');
    if (st.mqtt) renderMqttSummary(st.mqtt);
    if (st.sram_free_bytes != null) renderResourcesRibbon(st);
  }

  function switchVizMode(mode) {
    activeViz = mode;
    const body = document.getElementById('viz-body');
    const pWf = document.getElementById('panel-waveform');
    const pOct = document.getElementById('panel-octave');
    const pFft = document.getElementById('panel-fft');
    if (!body || !pWf || !pOct || !pFft) return;

    document.querySelectorAll('#viz-tabs .viz-tab').forEach((t) => {
      t.classList.toggle('active', t.dataset.viz === mode);
    });
    document.querySelectorAll('.viz-tool-set').forEach((grp) => {
      const modes = (grp.dataset.for || '').split(' ');
      grp.classList.toggle('hidden', !modes.includes(mode));
    });

    body.className = 'viz-body ' + (mode === 'split' ? 'mode-split' : 'mode-single');
    pWf.classList.toggle('hidden', mode !== 'split' && mode !== 'waveform');
    pOct.classList.toggle('hidden', mode !== 'split' && mode !== 'octave');
    pFft.classList.toggle('hidden', mode !== 'fft');

    setTimeout(() => {
      if (S.waveformPlot && (mode === 'split' || mode === 'waveform')) S.waveformPlot.draw();
      if (S.octavePlot && (mode === 'split' || mode === 'octave')) S.octavePlot.draw();
      if (S.fftPlot && mode === 'fft') S.fftPlot.draw();
    }, 30);
  }

  function sendIntervalConfig() {
    S.apiFetch('/api/metrics/config', {
      method: 'POST',
      body: { interval, window_mode: windowMode }
    }).catch(() => {});
  }

  function bindControls() {
    const selInt = document.getElementById('sel-interval');
    if (selInt) selInt.addEventListener('change', () => {
      interval = selInt.value;
      ['laeq-int', 'lzeq-int', 'lceq-int'].forEach((id) => setText(id, interval));
      sendIntervalConfig();
    });

    document.querySelectorAll('#win-mode-group .seg').forEach((btn) => {
      btn.addEventListener('click', () => {
        windowMode = btn.dataset.wmode;
        document.querySelectorAll('#win-mode-group .seg').forEach((b) => b.classList.toggle('active', b === btn));
        syncWindowModePills(windowMode);
        sendIntervalConfig();
      });
    });

    document.querySelectorAll('#viz-tabs .viz-tab').forEach((tab) => {
      tab.addEventListener('click', () => switchVizMode(tab.dataset.viz));
    });

    const btnQ = document.getElementById('btn-qflags-toggle');
    const drQ = document.getElementById('qflags-drawer');
    if (btnQ && drQ) {
      btnQ.addEventListener('click', () => {
        const open = drQ.classList.toggle('hidden') === false;
        btnQ.setAttribute('aria-expanded', String(open));
      });
    }

    const btnMore = document.getElementById('btn-lower-details');
    const drMore = document.getElementById('lower-details-drawer');
    if (btnMore && drMore) {
      btnMore.addEventListener('click', () => {
        const open = drMore.classList.toggle('hidden') === false;
        btnMore.setAttribute('aria-expanded', String(open));
        btnMore.innerHTML = open ? 'Less &#9652;' : 'More &#9662;';
      });
    }

    const btnReset = document.getElementById('btn-reset-session');
    if (btnReset) btnReset.addEventListener('click', () => {
      S.apiFetch('/api/metrics/config', { method: 'POST', body: { reset_session: true } })
        .then(() => S.toast('Integration interval reset'))
        .catch((e) => S.toast('Reset failed: ' + e.message, 'err'));
    });

    const btnPrint = document.getElementById('btn-print-quick');
    if (btnPrint) btnPrint.addEventListener('click', () => {
      if (S.report) S.report.generateAndOpen();
    });
  }

  S.on('init', () => { bindControls(); syncWindowModePills(windowMode); renderDisconnected(); switchVizMode('waveform'); });
  S.on('metrics', renderMetrics);
  S.on('status', renderStatusSummary);
  S.on('resources', renderResourcesRibbon);
  S.on('vision', renderVisionMini);
  S.on('event', (ev) => { pushEvent(ev); renderEventLog(); });
  S.on('connection', (c) => { if (!c) renderDisconnected(); });
})(window.SUARA);
