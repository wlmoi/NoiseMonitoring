'use strict';

(function (S) {
  const COMMANDS = [
    'help', 'status', 'version', 'sysinfo', 'uptime', 'heap', 'psram',
    'tasks', 'tasks stack', 'pins', 'health',
    'audio status', 'slm status', 'weighting status', 'octave status',
    'fft status', 'waveform status', 'noise status',
    'cal status', 'cal verify', 'cal rollback',
    'record status', 'record start', 'record stop',
    'camera status', 'ai status', 'fusion status',
    'wifi status', 'mqtt status', 'storage status',
    'diagnostics', 'benchmark', 'reboot',
    'standards status', 'requirements status', 'verify status',
    'quality status', 'clock status', 'resource status',
    'memory status', 'cpu status', 'selftest'
  ];

  const MAX_LINES = 500;
  const lines = [];
  const history = [];
  let histIdx = -1;
  let searchFilter = '';
  let wsTerm = null;
  let wsOpen = false;

  function nowTs() {
    return new Date().toTimeString().slice(0, 8);
  }

  function appendLine(text, severity, ts) {
    lines.push({ ts: ts || nowTs(), severity: severity || 'info', text: String(text) });
    if (lines.length > MAX_LINES) lines.shift();
    renderLogs();
  }

  function renderLogInto(container) {
    if (!container) return;
    const q = searchFilter.toLowerCase();
    const filtered = q ? lines.filter((l) => l.text.toLowerCase().includes(q)) : lines;
    container.innerHTML = filtered.map((l) =>
      `<div class="term-line"><span class="term-ts">[${S.escHtml(l.ts)}]</span><span class="term-sev-${S.escHtml(l.severity)}">${S.escHtml(l.text)}</span></div>`
    ).join('');
    container.scrollTop = container.scrollHeight;
  }

  function renderLogs() {
    renderLogInto(document.getElementById('term-drawer-log'));
    renderLogInto(document.getElementById('term-full-log'));
  }

  function updateWsBadges() {
    ['term-ws-badge', 'term-full-ws-badge'].forEach((id) => {
      const el = document.getElementById(id);
      if (!el) return;
      el.textContent = wsOpen ? 'WS OPEN' : 'WS CLOSED';
      el.className = 'badge ' + (wsOpen ? 'badge-ok' : 'badge-err');
    });
  }

  function connectTerminalWs() {
    if (typeof WebSocket === 'undefined' || !window.location || window.location.protocol === 'file:') return;
    const proto = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
    try {
      wsTerm = new WebSocket(`${proto}//${window.location.host}/ws/terminal`);
    } catch (_) {
      setTimeout(connectTerminalWs, 3000);
      return;
    }
    wsTerm.onopen = () => {
      wsOpen = true;
      updateWsBadges();
      appendLine('Connected to ESP32-S3 Engineering Terminal (/ws/terminal).', 'ok');
    };
    wsTerm.onclose = () => {
      wsOpen = false;
      updateWsBadges();
      setTimeout(connectTerminalWs, 3000);
    };
    wsTerm.onmessage = (ev) => {
      try {
        const msg = JSON.parse(ev.data);
        if (msg && msg.text != null) {
          const ts = S.isFiniteNum(msg.ts_ms) ? (msg.ts_ms / 1000).toFixed(2) + 's' : nowTs();
          appendLine(msg.text, msg.severity || 'info', ts);
          return;
        }
      } catch (_) {}
      appendLine(ev.data, 'info');
    };
  }

  function sendCommand(raw) {
    const cmd = (raw || '').trim();
    if (!cmd) return;
    history.unshift(cmd);
    if (history.length > 80) history.pop();
    histIdx = -1;
    appendLine('suara> ' + cmd, 'cmd');

    if (cmd === 'clear') { lines.length = 0; renderLogs(); return; }
    if (wsTerm && wsTerm.readyState === WebSocket.OPEN) {
      wsTerm.send(JSON.stringify({ type: 'cmd', cmd, token: S.state.authToken || undefined }));
    } else {
      appendLine('Terminal WebSocket disconnected — command not sent to ESP32.', 'warn');
    }
  }

  function handleInputKey(e, inputEl) {
    if (e.key === 'ArrowUp') {
      e.preventDefault();
      if (history.length && histIdx < history.length - 1) {
        histIdx++;
        inputEl.value = history[histIdx];
      }
    } else if (e.key === 'ArrowDown') {
      e.preventDefault();
      if (histIdx > 0) {
        histIdx--;
        inputEl.value = history[histIdx];
      } else {
        histIdx = -1;
        inputEl.value = '';
      }
    } else if (e.key === 'Tab') {
      e.preventDefault();
      const cur = inputEl.value.trim().toLowerCase();
      if (!cur) return;
      const matches = COMMANDS.filter((c) => c.startsWith(cur));
      if (matches.length === 1) {
        inputEl.value = matches[0];
      } else if (matches.length > 1) {
        appendLine('Completions: ' + matches.join('  '), 'debug');
      }
    }
  }

  function copyLogs() {
    const txt = lines.map((l) => `[${l.ts}] [${l.severity.toUpperCase()}] ${l.text}`).join('\n');
    if (navigator.clipboard && navigator.clipboard.writeText) {
      navigator.clipboard.writeText(txt).then(() => S.toast('Terminal log copied'));
    }
  }

  function downloadLogs() {
    const txt = lines.map((l) => `[${l.ts}] [${l.severity.toUpperCase()}] ${l.text}`).join('\n');
    S.downloadText('suara_terminal.log', txt, 'text/plain');
  }

  function toggleDrawer(forceOpen) {
    const d = document.getElementById('term-drawer');
    if (!d) return;
    const isClosed = d.classList.contains('closed');
    const open = forceOpen !== undefined ? forceOpen : isClosed;
    d.classList.toggle('closed', !open);
    if (open) {
      const inp = document.getElementById('term-drawer-input');
      if (inp) setTimeout(() => inp.focus(), 60);
    }
  }

  function buildFullPage() {
    const root = document.getElementById('page-terminal');
    if (!root || root.dataset.built) return;
    root.dataset.built = '1';
    root.innerHTML = `
      <div class="term-full-box">
        <div class="term-drawer-hdr">
          <div class="ph-title">
            <span class="dot dot-fft"></span>
            <h2>Full-Page Engineering Terminal (ESP32-S3 Command Console)</h2>
            <span id="term-full-ws-badge" class="badge badge-err">WS CLOSED</span>
          </div>
          <div class="ph-tools">
            <input id="term-full-search" type="search" placeholder="Search logs..." class="inp-sm">
            <button type="button" class="btn btn-xs" id="term-full-copy">Copy</button>
            <button type="button" class="btn btn-xs" id="term-full-dl">Download</button>
            <button type="button" class="btn btn-xs" id="term-full-clear">Clear</button>
          </div>
        </div>
        <div id="term-full-log" class="term-log mono" role="log"></div>
        <form id="term-full-form" class="term-input-row" autocomplete="off">
          <span class="term-prompt mono">suara&gt;</span>
          <input id="term-full-input" class="term-input mono" type="text" placeholder="Enter SUARA command (Tab completion, Up/Down history)...">
          <button type="submit" class="btn btn-xs btn-primary">Send</button>
        </form>
      </div>`;

    const fInp = document.getElementById('term-full-input');
    document.getElementById('term-full-form').addEventListener('submit', (e) => {
      e.preventDefault(); sendCommand(fInp.value); fInp.value = '';
    });
    fInp.addEventListener('keydown', (e) => handleInputKey(e, fInp));
    document.getElementById('term-full-search').addEventListener('input', (e) => { searchFilter = e.target.value; renderLogs(); });
    document.getElementById('term-full-copy').addEventListener('click', copyLogs);
    document.getElementById('term-full-dl').addEventListener('click', downloadLogs);
    document.getElementById('term-full-clear').addEventListener('click', () => { lines.length = 0; renderLogs(); });
  }

  function bindDrawer() {
    const btn = document.getElementById('btn-term-drawer');
    const closeBtn = document.getElementById('term-close-btn');
    const form = document.getElementById('term-drawer-form');
    const inp = document.getElementById('term-drawer-input');
    const srch = document.getElementById('term-search');

    if (btn) btn.addEventListener('click', () => toggleDrawer());
    if (closeBtn) closeBtn.addEventListener('click', () => toggleDrawer(false));
    if (form && inp) {
      form.addEventListener('submit', (e) => { e.preventDefault(); sendCommand(inp.value); inp.value = ''; });
      inp.addEventListener('keydown', (e) => handleInputKey(e, inp));
    }
    if (srch) srch.addEventListener('input', (e) => { searchFilter = e.target.value; renderLogs(); });
    document.getElementById('term-copy-btn')?.addEventListener('click', copyLogs);
    document.getElementById('term-dl-btn')?.addEventListener('click', downloadLogs);
    document.getElementById('term-clear-btn')?.addEventListener('click', () => { lines.length = 0; renderLogs(); });

    window.addEventListener('keydown', (e) => {
      if (e.ctrlKey && e.key === '`') { e.preventDefault(); toggleDrawer(); }
    });
  }

  S.on('init', () => {
    bindDrawer();
    buildFullPage();
    appendLine('SUARA Engineering Terminal ready. Type "help" or press Tab for commands.', 'info');
    connectTerminalWs();
  });
  S.on('page:enter', (p) => { if (p === 'terminal') { toggleDrawer(false); renderLogs(); } });

  S.terminal = { sendCommand, toggleDrawer, appendLine, COMMANDS };
})(window.SUARA);
