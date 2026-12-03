'use strict';

(function (S) {
  const WIZARD_STEPS = [
    { n: 1, action: 'check_ready', title: 'Hardware Readiness', desc: 'Verify 48 kHz I2S lock, zero DMA drops, no clipping, and stable power rail.' },
    { n: 2, action: 'set_reference', title: 'Reference Instrument', desc: 'Specify acoustic calibrator (IEC 60942) or reference Class 1 SLM level and uncertainty.' },
    { n: 3, action: 'measure_ambient', title: 'Ambient Background', desc: 'Measure background noise floor to ensure adequate SNR (>= 15-20 dB) before tone injection.' },
    { n: 4, action: 'detect_tone', title: 'Auto Tone Detection', desc: 'ESP32 detects calibration tone frequency, SNR, and amplitude stability automatically.' },
    { n: 5, action: 'acquire', title: 'Stable Acquisition', desc: 'Acquire stationary reference integration blocks on ESP32 without dropout or clipping.' },
    { n: 6, action: 'estimate_sensitivity', title: 'Sensitivity Estimation', desc: 'Compute single-point microphone sensitivity (dBFS @ 94 dB SPL) and calibration offset once.' },
    { n: 7, action: 'estimate_response', title: 'Freq-Response Est.', desc: 'Capture multi-point / 31-band reference deviations (63 Hz - 8 kHz validated region).' },
    { n: 8, action: 'optimize_sos', title: 'On-Device SOS Optim.', desc: 'Run bounded, stable (pole radius < 1) SOS compensation filter design on ESP32.' },
    { n: 9, action: 'validate', title: 'Independent Validation', desc: 'Verify residual error on independent holdout measurement; reject automatically on failure.' },
    { n: 10, action: 'activate', title: 'Activate / Rollback', desc: 'Commit validated profile to cal_nvs, rollback to previous profile, or export JSON.' }
  ];

  let activeStep = 1;
  let calState = null;
  let calPoll = null;
  let sending = false;

  // Web Audio local excitation generator (explicitly NOT a physical SPL reference!)
  let audioCtx = null;
  let activeNodes = [];
  let stopTimeout = null;

  function stopSignal() {
    if (stopTimeout) { clearTimeout(stopTimeout); stopTimeout = null; }
    activeNodes.forEach((n) => {
      try { if (n.stop) n.stop(); } catch (_) {}
      try { if (n.disconnect) n.disconnect(); } catch (_) {}
    });
    activeNodes = [];
    const st = document.getElementById('sig-play-state');
    if (st) st.textContent = 'IDLE';
  }

  function playSignal() {
    stopSignal();
    const Ctx = window.AudioContext || window.webkitAudioContext;
    if (!Ctx) { S.toast('Web Audio API unavailable in this browser', 'err'); return; }
    if (!audioCtx) audioCtx = new Ctx();
    if (audioCtx.state === 'suspended') audioCtx.resume();

    const kind = document.getElementById('sig-kind').value;
    const dur = Math.max(0.5, Math.min(120, Number(document.getElementById('sig-dur').value) || 5));
    const levelDbfs = Math.max(-60, Math.min(-1, Number(document.getElementById('sig-level').value) || -12));
    const amp = Math.pow(10, levelDbfs / 20);
    const bandHz = Number(document.getElementById('sig-band-hz').value) || 1000;

    const gain = audioCtx.createGain();
    gain.gain.setValueAtTime(0.0001, audioCtx.currentTime);
    gain.gain.exponentialRampToValueAtTime(amp, audioCtx.currentTime + 0.03);
    gain.gain.setValueAtTime(amp, audioCtx.currentTime + Math.max(0.05, dur - 0.04));
    gain.gain.exponentialRampToValueAtTime(0.0001, audioCtx.currentTime + dur);
    gain.connect(audioCtx.destination);
    activeNodes.push(gain);

    const now = audioCtx.currentTime;
    if (kind === 'tone_1k' || kind === 'tone_band') {
      const osc = audioCtx.createOscillator();
      osc.type = 'sine';
      osc.frequency.setValueAtTime(kind === 'tone_1k' ? 1000 : bandHz, now);
      osc.connect(gain);
      osc.start(now);
      osc.stop(now + dur);
      activeNodes.push(osc);
    } else if (kind === 'log_sweep') {
      const osc = audioCtx.createOscillator();
      osc.type = 'sine';
      osc.frequency.setValueAtTime(20, now);
      osc.frequency.exponentialRampToValueAtTime(20000, now + dur);
      osc.connect(gain);
      osc.start(now);
      osc.stop(now + dur);
      activeNodes.push(osc);
    } else if (kind === 'multitone') {
      const freqs = [63, 250, 1000, 4000, 8000];
      const subGain = audioCtx.createGain();
      subGain.gain.value = 1 / freqs.length;
      subGain.connect(gain);
      activeNodes.push(subGain);
      freqs.forEach((f) => {
        const osc = audioCtx.createOscillator();
        osc.type = 'sine';
        osc.frequency.setValueAtTime(f, now);
        osc.connect(subGain);
        osc.start(now);
        osc.stop(now + dur);
        activeNodes.push(osc);
      });
    } else if (kind === 'white_noise' || kind === 'pink_noise') {
      const sr = audioCtx.sampleRate;
      const len = Math.floor(sr * Math.min(dur, 10));
      const buf = audioCtx.createBuffer(1, len, sr);
      const data = buf.getChannelData(0);
      let b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
      for (let i = 0; i < len; i++) {
        const white = Math.random() * 2 - 1;
        if (kind === 'white_noise') {
          data[i] = white * 0.5;
        } else {
          b0 = 0.99886 * b0 + white * 0.0555179;
          b1 = 0.99332 * b1 + white * 0.0750759;
          b2 = 0.96900 * b2 + white * 0.1538520;
          b3 = 0.86650 * b3 + white * 0.3104856;
          b4 = 0.55000 * b4 + white * 0.5329522;
          b5 = -0.7616 * b5 - white * 0.0168980;
          data[i] = (b0 + b1 + b2 + b3 + b4 + b5 + b6 + white * 0.5362) * 0.08;
          b6 = white * 0.115926;
        }
      }
      const src = audioCtx.createBufferSource();
      src.buffer = buf;
      src.loop = true;
      src.connect(gain);
      src.start(now);
      src.stop(now + dur);
      activeNodes.push(src);
    }

    const st = document.getElementById('sig-play-state');
    if (st) st.textContent = `PLAYING ${kind.toUpperCase()} (${levelDbfs} dBFS, ${dur}s)`;
    stopTimeout = setTimeout(stopSignal, dur * 1000 + 80);
  }

  function buildPage() {
    const root = document.getElementById('page-calibration');
    if (!root || root.dataset.built) return;
    root.dataset.built = '1';

    const bandOpts = S.OCTAVE_NOMINAL_HZ.map((f) => `<option value="${f}"${f === 1000 ? ' selected' : ''}>${f} Hz</option>`).join('');
    const stepCards = WIZARD_STEPS.map((st) => `
      <div class="wiz-step${st.n === 1 ? ' active' : ''}" data-step="${st.n}">
        <div class="ws-num">Step ${st.n}</div>
        <div>${S.escHtml(st.title)}</div>
      </div>`).join('');

    root.innerHTML = `
      <div class="stack">
        <div class="alert alert-warn">
          <strong>Metrological Guardrail:</strong> Factory nominal INMP441 sensitivity (-26 dBFS @ 94 dB SPL, 1 kHz) is a <b>Mode A Factory Estimate</b> only. Individual calibration requires an IEC 60942 acoustic calibrator or calibrated Class 1 reference SLM. Failed calibration steps never overwrite the active NVS profile.
        </div>

        <article class="panel">
          <div class="panel-hdr">
            <div class="ph-title"><span class="dot dot-laeq"></span><h2>10-Step Automatic Calibration Wizard (ESP32 On-Device Execution)</h2></div>
            <div class="ph-tools">
              <span id="cal-profile-badge" class="badge badge-warn">PROFILE: --</span>
              <button type="button" class="btn btn-xs" id="cal-refresh-btn">Refresh</button>
              <button type="button" class="btn btn-xs" id="cal-export-btn">Export Profile JSON</button>
              <button type="button" class="btn btn-xs btn-danger" id="cal-rollback-btn">Rollback</button>
            </div>
          </div>
          <div class="card-body">
            <div class="wiz-steps" id="cal-wiz-steps">${stepCards}</div>
            <div class="grid-2">
              <div class="panel">
                <div class="panel-hdr"><div class="ph-title"><h3 id="cal-step-title">Step 1: Hardware Readiness</h3></div></div>
                <div class="card-body stack">
                  <div id="cal-step-desc" class="muted"></div>
                  <div class="form-grid" id="cal-step-inputs">
                    <div class="field"><label for="cal-ref-spl">Reference SPL (dB)</label><input id="cal-ref-spl" type="number" step="0.1" value="94.0"></div>
                    <div class="field"><label for="cal-ref-freq">Reference Freq (Hz)</label><input id="cal-ref-freq" type="number" step="1" value="1000"></div>
                    <div class="field"><label for="cal-ref-class">Reference Instrument</label>
                      <select id="cal-ref-class">
                        <option value="IEC60942_CLASS1">IEC 60942 Class 1 Calibrator</option>
                        <option value="IEC60942_CLASS2">IEC 60942 Class 2 Calibrator</option>
                        <option value="REF_SLM_CLASS1">Calibrated Reference Class 1 SLM</option>
                      </select>
                    </div>
                    <div class="field"><label for="cal-ref-unc">Ref Uncertainty U (dB, k=2)</label><input id="cal-ref-unc" type="number" step="0.05" value="0.25"></div>
                    <div class="field"><label for="cal-prof-name">Profile Name</label><input id="cal-prof-name" type="text" value="field_cal_1"></div>
                  </div>
                  <label class="field field-check"><input type="checkbox" id="cal-ref-confirmed"> A known 1 kHz acoustic calibrator is attached and on</label>
                  <div class="ph-tools">
                    <button type="button" class="btn btn-primary" id="cal-run-step-btn">Run automatic Mode B</button>
                    <button type="button" class="btn" id="cal-prev-btn">Prev</button>
                    <button type="button" class="btn" id="cal-next-btn">Next</button>
                    <button type="button" class="btn btn-danger" id="cal-abort-btn">Abort</button>
                  </div>
                </div>
              </div>

              <div class="panel">
                <div class="panel-hdr"><div class="ph-title"><h3>ESP32 Calibration Telemetry &amp; Validation</h3></div></div>
                <div class="card-body mono small">
                  <div class="kv-grid">
                    <span>Active Mode:</span><b id="cal-kv-mode">--</b>
                    <span>Sensitivity (1 kHz):</span><b id="cal-kv-sens">-- dBFS @ 94 dB</b>
                    <span>Offset Applied:</span><b id="cal-kv-offset">-- dB</b>
                    <span>Ambient Floor:</span><b id="cal-kv-amb">-- dBA</b>
                    <span>Detected Tone:</span><b id="cal-kv-tone">-- Hz / SNR -- dB</b>
                    <span>Stability (sigma):</span><b id="cal-kv-stab">-- dB</b>
                    <span>SOS Sections / Max |p|:</span><b id="cal-kv-sos">-- / --</b>
                    <span>Validation Residual:</span><b id="cal-kv-res">-- dB</b>
                    <span>Combined U (k=2):</span><b id="cal-kv-unc">-- dB</b>
                    <span>Wizard Message:</span><b id="cal-kv-msg">Awaiting ESP32 status</b>
                  </div>
                </div>
              </div>
            </div>
          </div>
        </article>

        <article class="panel">
          <div class="panel-hdr">
            <div class="ph-title"><span class="dot dot-warn"></span><h2>Reference Signal Library (Local Browser Web Audio Excitation)</h2></div>
            <span id="sig-play-state" class="badge badge-neutral">IDLE</span>
          </div>
          <div class="card-body stack">
            <div class="alert alert-err">
              <strong>WARNING:</strong> Digital playback amplitude does not establish a known physical SPL. Speaker gain, room acoustics, and distance are uncalibrated — always measure true physical SPL concurrently using a calibrated reference SLM placed beside the SUARA microphone.
            </div>
            <div class="form-grid">
              <div class="field"><label for="sig-kind">Excitation Signal</label>
                <select id="sig-kind">
                  <option value="tone_1k">1 kHz Reference Sine Tone</option>
                  <option value="tone_band">31 One-Third-Octave Tone (Select Band)</option>
                  <option value="log_sweep">Logarithmic Sweep (20 Hz – 20 kHz)</option>
                  <option value="white_noise">White Noise</option>
                  <option value="pink_noise">Pink Noise</option>
                  <option value="multitone">Multitone (63, 250, 1k, 4k, 8k Hz)</option>
                </select>
              </div>
              <div class="field"><label for="sig-band-hz">1/3-Octave Band</label><select id="sig-band-hz">${bandOpts}</select></div>
              <div class="field"><label for="sig-dur">Duration (s)</label><input id="sig-dur" type="number" min="1" max="120" value="10"></div>
              <div class="field"><label for="sig-level">Digital Level (dBFS)</label><input id="sig-level" type="number" min="-60" max="-1" step="1" value="-12"></div>
            </div>
            <div class="ph-tools">
              <button type="button" class="btn btn-primary" id="sig-play-btn">&#9654; Play Excitation Tone</button>
              <button type="button" class="btn btn-danger" id="sig-stop-btn">&#9632; Stop Playback</button>
            </div>
            <div class="alert alert-info small">
              <strong>SLM-Assisted Workflow:</strong> (1) Position SUARA INMP441 and Reference Class 1 SLM side-by-side 0.5–1.0 m from a flat monitor speaker in a low-reverberation space. (2) Measure ambient floor (Step 3). (3) Play excitation signal at steady level >= 20 dB above ambient without clipping. (4) Read physical SPL from Reference SLM and enter it into Step 2/7. (5) Run Steps 4–9 on ESP32 and activate only after independent validation passes.
            </div>
          </div>
        </article>
      </div>`;

    root.querySelectorAll('.wiz-step').forEach((el) => {
      el.addEventListener('click', () => selectStep(Number(el.dataset.step)));
    });
    document.getElementById('cal-prev-btn').addEventListener('click', () => selectStep(Math.max(1, activeStep - 1)));
    document.getElementById('cal-next-btn').addEventListener('click', () => selectStep(Math.min(10, activeStep + 1)));
    document.getElementById('cal-run-step-btn').addEventListener('click', executeActiveStep);
    document.getElementById('cal-abort-btn').addEventListener('click', () => postModeB('abort'));
    document.getElementById('cal-rollback-btn').addEventListener('click', () => postStep(10, 'rollback'));
    document.getElementById('cal-refresh-btn').addEventListener('click', refreshStatus);
    document.getElementById('cal-export-btn').addEventListener('click', exportProfile);
    document.getElementById('sig-play-btn').addEventListener('click', playSignal);
    document.getElementById('sig-stop-btn').addEventListener('click', stopSignal);

    selectStep(1);
  }

  function selectStep(n) {
    activeStep = n;
    const st = WIZARD_STEPS[n - 1];
    document.querySelectorAll('#cal-wiz-steps .wiz-step').forEach((el) => {
      el.classList.toggle('active', Number(el.dataset.step) === n);
    });
    const t = document.getElementById('cal-step-title');
    const d = document.getElementById('cal-step-desc');
    if (t) t.textContent = `Step ${st.n}: ${st.title}`;
    if (d) d.textContent = st.desc;
  }

  async function postModeB(action) {
    if (sending) return;
    const fields = {
      action,
      ref_spl_db: Number(document.getElementById('cal-ref-spl').value),
      ref_freq_hz: Number(document.getElementById('cal-ref-freq').value),
      reference_confirmed: document.getElementById('cal-ref-confirmed').checked
    };
    if (action === 'start_mode_b' &&
        (!fields.reference_confirmed || ![94, 114].includes(fields.ref_spl_db) || fields.ref_freq_hz !== 1000)) {
      S.toast('Confirm a 1 kHz calibrator at 94 or 114 dB SPL', 'warn');
      return;
    }
    sending = true;
    renderStatus();
    try {
      const res = await S.apiFetch('/api/calibration/step', {method: 'POST', body: fields});
      if (res?.ok !== true) throw new Error(res?.error || 'Calibration request was not accepted');
      S.toast(action === 'abort' ? 'Abort requested' : 'Mode B requested; keep the reference attached');
      await refreshStatus();
    } catch (e) {
      S.toast(e.message, 'err');
    } finally {
      sending = false;
      renderStatus();
    }
  }

  function executeActiveStep() {
    postModeB('start_mode_b');
  }

  async function refreshStatus() {
    clearTimeout(calPoll);
    try {
      calState = await S.apiFetch('/api/calibration/status');
    } catch (_) {
      calState = {message: 'Calibration status unavailable'};
    }
    renderStatus();
    if (calState?.running && S.state.activePage === 'calibration') {
      calPoll = setTimeout(refreshStatus, 800);
    }
  }

  async function exportProfile() {
    try {
      const data = await S.apiFetch('/api/calibration/export');
      S.downloadText('suara_calibration_profile.json', JSON.stringify(data, null, 2), 'application/json');
    } catch (e) {
      S.toast('Calibration export unavailable: ' + e.message, 'warn');
    }
  }

  function renderStatus() {
    const c = calState || {};
    const start = document.getElementById('cal-run-step-btn');
    const abort = document.getElementById('cal-abort-btn');
    if (start) start.disabled = sending || Boolean(c.running);
    if (abort) abort.disabled = sending || !c.running;
    const set = (id, v) => { const e = document.getElementById(id); if (e) e.textContent = v; };
    const badge = document.getElementById('cal-profile-badge');
    if (badge) {
      badge.textContent = 'PROFILE: ' + (c.profile_id || 'UNAVAILABLE');
      badge.className = 'badge ' + (c.cal_mode && c.cal_mode !== 'MODE_A_FACTORY_ESTIMATE' ? 'badge-ok' : 'badge-warn');
    }
    set('cal-kv-mode', ['Factory estimate', 'Mode B', 'Mode C'][c.mode] || c.cal_mode || 'Unavailable');
    const sensitivity = c.sensitivity_dbfs_at_94db ?? c.sensitivity_dbfs;
    set('cal-kv-sens', S.isFiniteNum(sensitivity) ? `${sensitivity.toFixed(2)} dBFS @ 94 dB` : '-- dBFS @ 94 dB');
    set('cal-kv-offset', S.isFiniteNum(c.offset_db) ? `${c.offset_db >= 0 ? '+' : ''}${c.offset_db.toFixed(2)} dB` : '-- dB');
    set('cal-kv-amb', S.isFiniteNum(c.ambient_dba) ? `${c.ambient_dba.toFixed(1)} dBA` : '-- dBA');
    set('cal-kv-tone', (S.isFiniteNum(c.detected_freq_hz) ? `${c.detected_freq_hz.toFixed(1)} Hz` : '-- Hz') + ' / SNR ' + (S.isFiniteNum(c.detected_snr_db) ? `${c.detected_snr_db.toFixed(1)} dB` : '-- dB'));
    set('cal-kv-stab', S.isFiniteNum(c.stability_sigma_db) ? `${c.stability_sigma_db.toFixed(3)} dB` : '-- dB');
    set('cal-kv-sos', `${c.comp_sos_count ?? c.sos_sections ?? '--'} / ${S.isFiniteNum(c.max_pole_radius) ? c.max_pole_radius.toFixed(4) : '--'}`);
    set('cal-kv-res', S.isFiniteNum(c.validation_residual_db) ? `${c.validation_residual_db.toFixed(2)} dB` : '-- dB');
    set('cal-kv-unc', S.isFiniteNum(c.combined_uncertainty_db) ? `± ${c.combined_uncertainty_db.toFixed(2)} dB` : '-- dB');
    set('cal-kv-msg', c.message || (S.state.connected ? 'Ready' : 'DISCONNECTED'));

    if (Array.isArray(c.completed_steps)) {
      document.querySelectorAll('#cal-wiz-steps .wiz-step').forEach((el) => {
        el.classList.toggle('done', c.completed_steps.includes(Number(el.dataset.step)));
      });
    }
  }

  S.on('init', buildPage);
  S.on('page:enter', (p) => { if (p === 'calibration') refreshStatus(); else stopSignal(); });
})(window.SUARA);
