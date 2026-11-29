'use strict';

(function (global) {
  const OCTAVE_NOMINAL_HZ = [
    20, 25, 31.5, 40, 50,
    63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800,
    1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000,
    10000, 12500, 16000, 20000
  ];
  const OCTAVE_LABELS = [
    '20', '25', '31.5', '40', '50',
    '63', '80', '100', '125', '160', '200', '250', '315', '400', '500', '630', '800',
    '1k', '1.25k', '1.6k', '2k', '2.5k', '3.15k', '4k', '5k', '6.3k', '8k',
    '10k', '12.5k', '16k', '20k'
  ];
  const OCTAVE_VALID_MIN_IDX = 5;
  const OCTAVE_VALID_MAX_IDX = 26;

  const EVIDENCE_STATES = [
    'NOT_IMPLEMENTED',
    'IMPLEMENTED_UNVERIFIED',
    'UNIT_TESTED',
    'NUMERICALLY_VERIFIED',
    'HARDWARE_BENCH_TESTED',
    'FIELD_EVALUATED',
    'CALIBRATED_REFERENCE',
    'EXTERNAL_LAB_VERIFIED',
    'NON_COMPLIANT_GAP',
    'NOT_APPLICABLE'
  ];

  const PAGE_TITLES = {
    analyzer: 'Live Analyzer',
    calibration: 'Calibration',
    standards: 'Standards Compliance',
    intelligence: 'Acoustic Intelligence',
    vision: 'Traffic Vision',
    soundscape: 'Soundscape & Assessment',
    recordings: 'Recordings & History',
    resources: 'Resources & Hardware',
    terminal: 'Engineering Terminal',
    settings: 'Settings'
  };

  const BINARY_MAGIC = 0x5355;
  const FRAME_FFT = 0x01;
  const FRAME_WAVEFORM = 0x02;
  const FRAME_OCTAVE_FAST = 0x03;

  const state = {
    connected: false,
    activePage: 'analyzer',
    status: null,
    metrics: null,
    vision: null,
    resources: null,
    calibration: null,
    standards: null,
    intelligence: null,
    soundscape: null,
    recordings: null,
    settings: null,
    authToken: '',
    listeners: new Map()
  };

  try {
    state.authToken = localStorage.getItem('suara_auth_token') || '';
  } catch (_) {}

  function on(event, fn) {
    if (!state.listeners.has(event)) state.listeners.set(event, new Set());
    state.listeners.get(event).add(fn);
    return () => state.listeners.get(event).delete(fn);
  }

  function emit(event, payload) {
    const set = state.listeners.get(event);
    if (!set) return;
    set.forEach((fn) => {
      try { fn(payload); } catch (e) { console.error('[SUARA]', event, e); }
    });
  }

  function isFiniteNum(v) {
    return typeof v === 'number' && Number.isFinite(v);
  }

  function fmtDb(v, digits) {
    const d = digits === undefined ? 1 : digits;
    if (!isFiniteNum(v) || v < -10) return '--.-';
    return v.toFixed(d);
  }

  function fmtDbRaw(v, digits) {
    const d = digits === undefined ? 1 : digits;
    return isFiniteNum(v) ? v.toFixed(d) : '--.-';
  }

  function fmtNum(v, digits, fallback) {
    const fb = fallback === undefined ? '--' : fallback;
    if (!isFiniteNum(v)) return fb;
    return digits === undefined ? String(v) : v.toFixed(digits);
  }

  function fmtDuration(sec) {
    if (!isFiniteNum(sec) || sec < 0) return '--';
    const s = Math.floor(sec);
    const h = Math.floor(s / 3600);
    const m = Math.floor((s % 3600) / 60);
    const r = s % 60;
    const pad = (n) => (n < 10 ? '0' + n : '' + n);
    return h > 0 ? `${h}:${pad(m)}:${pad(r)}` : `${pad(m)}:${pad(r)}`;
  }

  function fmtBytes(bytes) {
    if (!isFiniteNum(bytes) || bytes < 0) return '--';
    if (bytes < 1024) return bytes + ' B';
    if (bytes < 1048576) return (bytes / 1024).toFixed(1) + ' KiB';
    return (bytes / 1048576).toFixed(2) + ' MiB';
  }

  function escHtml(s) {
    return String(s == null ? '' : s)
      .replace(/&/g, '&amp;')
      .replace(/</g, '&lt;')
      .replace(/>/g, '&gt;')
      .replace(/"/g, '&quot;');
  }

  function toast(msg, kind) {
    const root = document.getElementById('toast-root');
    if (!root) return;
    const el = document.createElement('div');
    el.className = 'toast' + (kind ? ' ' + kind : '');
    el.textContent = msg;
    root.appendChild(el);
    setTimeout(() => { el.remove(); }, 3400);
  }

  function setAuthToken(tok) {
    state.authToken = (tok || '').trim();
    try { localStorage.setItem('suara_auth_token', state.authToken); } catch (_) {}
  }

  async function apiFetch(path, opts) {
    const options = Object.assign({ method: 'GET', headers: {} }, opts || {});
    if (options.body && typeof options.body === 'object' && !(options.body instanceof FormData)) {
      options.headers['Content-Type'] = 'application/json';
      options.body = JSON.stringify(options.body);
    }
    if (state.authToken) {
      options.headers['Authorization'] = 'Bearer ' + state.authToken;
      options.headers['X-SUARA-Token'] = state.authToken;
    }
    const res = await fetch(path, options);
    const ct = res.headers.get('content-type') || '';
    const data = ct.includes('application/json') ? await res.json() : await res.text();
    if (!res.ok) {
      const msg = (data && data.error) ? data.error : `HTTP ${res.status}`;
      throw new Error(msg);
    }
    return data;
  }

  function downloadBlob(filename, blob) {
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = filename;
    document.body.appendChild(a);
    a.click();
    a.remove();
    setTimeout(() => URL.revokeObjectURL(url), 1000);
  }

  function downloadText(filename, text, mime) {
    downloadBlob(filename, new Blob([text], { type: mime || 'text/plain;charset=utf-8' }));
  }

  function exportCanvasPng(canvas, filename) {
    if (!canvas) return;
    const a = document.createElement('a');
    a.href = canvas.toDataURL('image/png');
    a.download = filename;
    document.body.appendChild(a);
    a.click();
    a.remove();
  }

  function prepCanvas(canvas) {
    if (!canvas) return null;
    const rect = canvas.getBoundingClientRect();
    if (rect.width < 10 || rect.height < 10) return null;
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    const w = Math.floor(rect.width);
    const h = Math.floor(rect.height);
    if (canvas.width !== Math.floor(w * dpr) || canvas.height !== Math.floor(h * dpr)) {
      canvas.width = Math.floor(w * dpr);
      canvas.height = Math.floor(h * dpr);
    }
    const ctx = canvas.getContext('2d');
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    return { ctx, w, h };
  }

  function decodeBinaryFrame(buffer) {
    if (!(buffer instanceof ArrayBuffer) || buffer.byteLength < 16) return null;
    const dv = new DataView(buffer);
    if (dv.getUint16(0, true) !== BINARY_MAGIC) return null;
    const frameType = dv.getUint8(2);
    const flags = dv.getUint8(3);
    const seq = dv.getUint32(4, true);
    const sampleRateHz = dv.getUint32(8, true);
    const count = dv.getUint16(12, true);
    const meta = dv.getUint16(14, true);
    const header = {
      frameType,
      flags,
      calibrated: Boolean(flags & 0x01),
      clipped: Boolean(flags & 0x02),
      gap: Boolean(flags & 0x04),
      invalid: Boolean(flags & 0x08),
      unitCode: (flags >> 4) & 0x03,
      seq,
      sampleRateHz,
      count,
      meta
    };
    if (frameType === FRAME_FFT || frameType === FRAME_OCTAVE_FAST) {
      if (buffer.byteLength < 16 + count * 4) return null;
      const values = new Float32Array(count);
      for (let i = 0; i < count; i++) values[i] = dv.getFloat32(16 + i * 4, true);
      return Object.assign(header, { values });
    }
    if (frameType === FRAME_WAVEFORM) {
      if (buffer.byteLength < 16 + count * 4) return null;
      const minVals = new Int16Array(count);
      const maxVals = new Int16Array(count);
      for (let i = 0; i < count; i++) {
        minVals[i] = dv.getInt16(16 + i * 4, true);
        maxVals[i] = dv.getInt16(18 + i * 4, true);
      }
      return Object.assign(header, { minVals, maxVals });
    }
    return null;
  }

  function updateHeaderBadges() {
    const connEl = document.getElementById('hdr-conn-badge');
    const modeEl = document.getElementById('hdr-mode-badge');
    const calEl = document.getElementById('hdr-cal-badge');
    const govEl = document.getElementById('hdr-gov-badge');

    if (connEl) {
      connEl.innerHTML = `<i class="status-dot"></i>${state.connected ? 'Online' : 'Disconnected'}`;
      connEl.className = 'pill-status ' + (state.connected ? 'pill-ok' : 'pill-err');
    }

    const st = state.status;
    if (modeEl) {
      modeEl.textContent = st && st.mode ? 'MODE: ' + st.mode : 'MODE: --';
    }

    if (calEl) {
      const cm = st && st.cal_mode ? String(st.cal_mode) : 'UNCALIBRATED';
      if (cm === 'MODE_A_FACTORY_ESTIMATE' || cm === 'MODE_A' || cm === '0') {
        calEl.textContent = 'Cal: Factory Est.';
        calEl.title = 'FACTORY ESTIMATE — NOT INDIVIDUALLY CALIBRATED (Mode A)';
        calEl.className = 'pill-status pill-warn';
      } else if (cm.startsWith('MODE_B') || cm.startsWith('MODE_C') || cm.startsWith('MODE_D')) {
        calEl.textContent = 'Cal: Calibrated';
        calEl.title = 'Active calibrated profile: ' + cm;
        calEl.className = 'pill-status pill-ok';
      } else {
        calEl.textContent = 'Cal: Uncalibrated';
        calEl.title = 'Device is not calibrated';
        calEl.className = 'pill-status pill-warn';
      }
    }

    if (govEl) {
      const gs = (st && st.governor_state) || (state.resources && state.resources.governor_state) || '--';
      govEl.textContent = gs;
      govEl.className = 'sr-gov' + (gs === 'NORMAL' ? '' : (gs === 'PRECISION_PROTECTION' || gs === 'RESOURCE_CONSTRAINED' ? ' err' : ' warn'));
    }
  }

  let wsTel = null;
  let wsRetryMs = 1000;
  let pollTimer = null;
  let resTimer = null;

  function connectTelemetryWs() {
    if (typeof WebSocket === 'undefined' || !global.location || global.location.protocol === 'file:') return;
    const proto = global.location.protocol === 'https:' ? 'wss:' : 'ws:';
    try {
      wsTel = new WebSocket(`${proto}//${global.location.host}/ws/telemetry`);
      wsTel.binaryType = 'arraybuffer';
    } catch (_) {
      scheduleReconnect();
      return;
    }
    wsTel.onopen = () => {
      state.connected = true;
      wsRetryMs = 1000;
      updateHeaderBadges();
      emit('connection', true);
      refreshInitialState();
    };
    wsTel.onclose = () => {
      state.connected = false;
      updateHeaderBadges();
      emit('connection', false);
      scheduleReconnect();
    };
    wsTel.onerror = () => {};
    wsTel.onmessage = (ev) => {
      if (ev.data instanceof ArrayBuffer) {
        const frame = decodeBinaryFrame(ev.data);
        if (!frame) return;
        if (frame.frameType === FRAME_FFT) emit('ws:fft', frame);
        else if (frame.frameType === FRAME_WAVEFORM) emit('ws:waveform', frame);
        else if (frame.frameType === FRAME_OCTAVE_FAST) emit('ws:octave_fast', frame);
        return;
      }
      try {
        const msg = JSON.parse(ev.data);
        if (msg.type === 'metrics' && msg.data) {
          state.metrics = msg.data;
          emit('metrics', msg.data);
        } else if (msg.type === 'status' && msg.data) {
          state.status = msg.data;
          updateHeaderBadges();
          emit('status', msg.data);
        } else if (msg.type === 'vision' && msg.data) {
          state.vision = msg.data;
          emit('vision', msg.data);
        } else if (msg.type === 'event' && msg.data) {
          emit('event', msg.data);
        }
      } catch (_) {}
    };
  }

  function scheduleReconnect() {
    setTimeout(() => {
      wsRetryMs = Math.min(wsRetryMs * 1.5, 8000);
      connectTelemetryWs();
    }, wsRetryMs);
  }

  async function refreshResourcesSilently() {
    try {
      const res = await apiFetch('/api/resources');
      if (res && typeof res === 'object') {
        state.resources = res;
        updateHeaderBadges();
        emit('resources', res);
      }
    } catch (_) {}
  }

  async function refreshInitialState() {
    try {
      const [st, met, res] = await Promise.all([
        apiFetch('/api/status').catch(() => null),
        apiFetch('/api/metrics').catch(() => null),
        apiFetch('/api/resources').catch(() => null)
      ]);
      if (st) {
        state.status = st;
        state.connected = true;
        updateHeaderBadges();
        emit('status', st);
      }
      if (res) {
        state.resources = res;
        updateHeaderBadges();
        emit('resources', res);
      }
      if (met) {
        state.metrics = met;
        emit('metrics', met);
      }
    } catch (_) {}
  }

  function startBackgroundPolls() {
    if (pollTimer) clearInterval(pollTimer);
    pollTimer = setInterval(async () => {
      if (wsTel && wsTel.readyState === WebSocket.OPEN) return;
      try {
        const st = await apiFetch('/api/status');
        if (st && typeof st === 'object') {
          state.status = st;
          if (!state.connected) {
            state.connected = true;
            updateHeaderBadges();
            emit('connection', true);
          } else {
            updateHeaderBadges();
          }
          emit('status', st);
          const met = await apiFetch('/api/metrics');
          if (met && typeof met === 'object') {
            state.metrics = met;
            emit('metrics', met);
          }
        }
      } catch (_) {
        if (state.connected) {
          state.connected = false;
          updateHeaderBadges();
          emit('connection', false);
        }
      }
    }, 3000);

    if (resTimer) clearInterval(resTimer);
    resTimer = setInterval(() => {
      if (state.connected) refreshResourcesSilently();
    }, 4000);
  }

  function switchPage(pageId) {
    state.activePage = pageId;
    document.querySelectorAll('.nav-tab').forEach((btn) => {
      btn.classList.toggle('active', btn.dataset.page === pageId);
    });
    document.querySelectorAll('.page').forEach((sec) => {
      sec.classList.toggle('active', sec.dataset.page === pageId);
    });
    const pt = document.getElementById('hdr-page-title');
    if (pt) pt.textContent = PAGE_TITLES[pageId] || pageId;
    emit('page:enter', pageId);
  }

  function initNavigation() {
    document.querySelectorAll('.nav-tab').forEach((btn) => {
      btn.addEventListener('click', () => switchPage(btn.dataset.page));
    });
  }

  function init() {
    initNavigation();
    updateHeaderBadges();
    emit('init', state);
    if (typeof window !== 'undefined' && window.location && window.location.protocol !== 'file:') {
      refreshInitialState();
      connectTelemetryWs();
      startBackgroundPolls();
    }
  }

  global.SUARA = {
    OCTAVE_NOMINAL_HZ,
    OCTAVE_LABELS,
    OCTAVE_VALID_MIN_IDX,
    OCTAVE_VALID_MAX_IDX,
    EVIDENCE_STATES,
    BINARY_MAGIC,
    FRAME_FFT,
    FRAME_WAVEFORM,
    FRAME_OCTAVE_FAST,
    state,
    on,
    emit,
    isFiniteNum,
    fmtDb,
    fmtDbRaw,
    fmtNum,
    fmtDuration,
    fmtBytes,
    escHtml,
    toast,
    setAuthToken,
    apiFetch,
    downloadBlob,
    downloadText,
    exportCanvasPng,
    prepCanvas,
    decodeBinaryFrame,
    switchPage,
    updateHeaderBadges,
    refreshResourcesSilently
  };

  if (typeof document !== 'undefined') {
    if (document.readyState === 'loading') {
      document.addEventListener('DOMContentLoaded', init);
    } else {
      init();
    }
  }
})(typeof window !== 'undefined' ? window : globalThis);
