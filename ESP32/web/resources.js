'use strict';

(function (S) {
  const DSP_DEADLINE_MS = 10.667;
  let resData = null;

  const DEFAULT_PINS = [
    { sub: 'INMP441 I2S', pins: 'SCK=41, WS=1, SD=42 (internal PD), L/R=GND', status: 'PROVISIONAL_ESP0100' },
    { sub: 'OV5640 Camera', pins: 'XCLK=15, PCLK=13, VSYNC=6, HREF=7, SDA=4, SCL=5, D0-D7=11,9,8,10,12,18,17,16', status: 'PROVISIONAL_ESP0100' },
    { sub: 'MicroSD (1-bit SDMMC)', pins: 'CLK=39, CMD=38, DATA0=40', status: 'PROVISIONAL_OPTIONAL' },
    { sub: 'Aux I2C (INA219/Env)', pins: 'SDA=2, SCL=47 (separate from SCCB 4/5)', status: 'DISABLED_DEFAULT' },
    { sub: 'GPS UART', pins: 'RX=14, TX=2', status: 'OPTIONAL_UART1' },
    { sub: 'Flash / Octal PSRAM', pins: 'GPIO 26–37 (RESERVED)', status: 'SYSTEM_RESERVED' },
    { sub: 'USB Serial/JTAG', pins: 'GPIO 19 (D-), GPIO 20 (D+)', status: 'SYSTEM_RESERVED' },
    { sub: 'Strapping Pins', pins: 'GPIO 0, 3, 45, 46 (PROTECTED)', status: 'BOOT_PROTECTED' }
  ];

  function buildPage() {
    const root = document.getElementById('page-resources');
    if (!root || root.dataset.built) return;
    root.dataset.built = '1';
    root.innerHTML = `
      <div class="stack">
        <div class="grid-4">
          <div class="panel card-body">
            <div class="muted small">Internal SRAM Free / Largest</div>
            <div class="mono" style="font-size:17px;font-weight:700;" id="res-sram">-- / --</div>
            <div class="prog-bar" style="margin-top:6px;"><div id="res-sram-bar" class="prog-fill" style="width:0%"></div></div>
          </div>
          <div class="panel card-body">
            <div class="muted small">Octal PSRAM Free / Largest</div>
            <div class="mono" style="font-size:17px;font-weight:700;" id="res-psram">-- / --</div>
            <div class="prog-bar" style="margin-top:6px;"><div id="res-psram-bar" class="prog-fill ok" style="width:0%"></div></div>
          </div>
          <div class="panel card-body">
            <div class="muted small">DSP Exec Time vs 10.667 ms Budget</div>
            <div class="mono" style="font-size:17px;font-weight:700;" id="res-dsp">-- / 10.667 ms</div>
            <div class="prog-bar" style="margin-top:6px;"><div id="res-dsp-bar" class="prog-fill" style="width:0%"></div></div>
          </div>
          <div class="panel card-body">
            <div class="muted small">Real-Time Resource Governor</div>
            <div style="margin-top:4px;"><span id="res-gov-badge" class="badge badge-neutral">--</span></div>
            <div class="mono small muted" style="margin-top:6px;" id="res-cpu">Core 0: --% | Core 1: --%</div>
          </div>
        </div>

        <div class="grid-2">
          <article class="panel">
            <div class="panel-hdr">
              <div class="ph-title"><span class="dot dot-laeq"></span><h2>Planned vs Measured Resource Budget (ESP32-S3 N16R8)</h2></div>
              <div class="ph-tools">
                <button type="button" class="btn btn-xs" id="res-refresh-btn">Refresh</button>
              </div>
            </div>
            <div class="card-body scroll-y-md">
              <table class="tbl mono" id="res-budget-tbl">
                <thead><tr><th>Resource</th><th>Planned Budget</th><th>Measured</th><th>Status</th></tr></thead>
                <tbody></tbody>
              </table>
            </div>
          </article>

          <article class="panel">
            <div class="panel-hdr">
              <div class="ph-title"><span class="dot dot-lzeq"></span><h2>Task Stacks &amp; Queue Occupancies</h2></div>
            </div>
            <div class="card-body scroll-y-md">
              <table class="tbl mono" id="res-tasks-tbl">
                <thead><tr><th>Task / Queue</th><th>Core</th><th>Stack HWM / Depth</th><th>Status</th></tr></thead>
                <tbody><tr><td colspan="4" class="muted">Awaiting /api/resources from ESP32</td></tr></tbody>
              </table>
            </div>
          </article>
        </div>

        <div class="grid-2">
          <article class="panel">
            <div class="panel-hdr"><div class="ph-title"><h3>Hardware &amp; GPIO Pin Diagnostics (ESP-0100)</h3></div></div>
            <div class="card-body scroll-y-sm">
              <table class="tbl mono" id="res-pins-tbl">
                <thead><tr><th>Subsystem</th><th>Assigned GPIOs</th><th>Status</th></tr></thead>
                <tbody></tbody>
              </table>
            </div>
          </article>

          <article class="panel">
            <div class="panel-hdr">
              <div class="ph-title"><span class="dot dot-fft"></span><h2>Power-On &amp; Digital Self-Test (POST)</h2></div>
              <div class="ph-tools">
                <button type="button" class="btn btn-xs btn-primary" id="res-post-btn">Run Self-Test</button>
              </div>
            </div>
            <div class="card-body scroll-y-sm">
              <table class="tbl mono" id="res-post-tbl">
                <thead><tr><th>Check</th><th>Result</th><th>Detail</th></tr></thead>
                <tbody><tr><td colspan="3" class="muted">Trigger self-test or connect to ESP32</td></tr></tbody>
              </table>
            </div>
          </article>
        </div>
      </div>`;

    document.getElementById('res-refresh-btn').addEventListener('click', refresh);
    document.getElementById('res-post-btn').addEventListener('click', runSelfTest);
    render();
  }

  async function refresh() {
    try {
      resData = await S.apiFetch('/api/resources');
      S.state.resources = resData;
      S.emit('resources', resData);
    } catch (_) {}
    render();
  }

  async function runSelfTest() {
    try {
      const r = await S.apiFetch('/api/selftest', { method: 'POST', body: { mode: 'DIGITAL_SELF_TEST' } });
      if (!resData) resData = {};
      resData.post_checks = (r && r.checks) || resData.post_checks;
      S.toast('POST / Digital Self-Test completed');
      render();
    } catch (e) {
      S.toast('Self-test failed: ' + e.message, 'err');
    }
  }

  function normalizeRes(raw) {
    const r = raw?.resources || raw || {};
    const sram = r.internal_sram || {};
    const psram = r.psram || {};
    const dma = r.dma || {};
    const flash = r.flash || {};
    const cpu = r.cpu || {};
    const dsp = r.dsp || {};
    return {
      governor_state: r.governor_state,
      sram_total: sram.total ?? r.sram_total_bytes,
      sram_free: sram.free ?? r.sram_free_bytes,
      sram_largest: sram.largest_block ?? r.sram_largest_block,
      psram_total: psram.total ?? r.psram_total_bytes,
      psram_free: psram.free ?? r.psram_free_bytes,
      psram_largest: psram.largest_block ?? r.psram_largest_block,
      dma_free: dma.free ?? r.dma_free_bytes,
      dma_largest: dma.largest_block ?? r.dma_largest_block,
      flash_used: flash.used_est_bytes ?? r.flash_used_bytes,
      flash_total: flash.total_bytes ?? r.flash_total_bytes,
      cpu0_pct: cpu.measured_core0_pct,
      cpu1_pct: cpu.measured_core1_pct,
      dsp_exec_ms: dsp.exec_ms ?? (S.isFiniteNum(r.dsp_exec_us) ? r.dsp_exec_us / 1000 : r.dsp_exec_ms),
      dsp_peak_ms: dsp.peak_ms,
      dsp_deadline_ms: dsp.deadline_ms ?? DSP_DEADLINE_MS,
      dsp_misses: dsp.deadline_misses,
      queues: r.queues,
      tasks: r.tasks,
      pins: raw?.pins ?? r.pins,
      post_checks: r.post_checks,
      budget_table: r.budget_table
    };
  }

  function render() {
    const r = normalizeRes(resData || S.state.resources);
    const set = (id, v) => { const e = document.getElementById(id); if (e) e.textContent = v; };
    set('res-sram', `${S.fmtBytes(r.sram_free)} / ${S.fmtBytes(r.sram_largest)}`);
    set('res-psram', `${S.fmtBytes(r.psram_free)} / ${S.fmtBytes(r.psram_largest)}`);

    const dspMs = r.dsp_exec_ms;
    const deadline = r.dsp_deadline_ms || DSP_DEADLINE_MS;
    set('res-dsp', `${S.isFiniteNum(dspMs) ? dspMs.toFixed(2) : '--'} / ${deadline.toFixed(3)} ms`);
    set('res-cpu', `Core 0: ${S.fmtNum(r.cpu0_pct, 0)}% | Core 1: ${S.fmtNum(r.cpu1_pct, 0)}%`);

    const sramBar = document.getElementById('res-sram-bar');
    if (sramBar && S.isFiniteNum(r.sram_total) && S.isFiniteNum(r.sram_free) && r.sram_total > 0) {
      const usedPct = Math.max(0, Math.min(100, ((r.sram_total - r.sram_free) / r.sram_total) * 100));
      sramBar.style.width = usedPct.toFixed(1) + '%';
      sramBar.className = 'prog-fill ' + (usedPct > 85 ? 'err' : (usedPct > 70 ? 'warn' : ''));
    }
    const psBar = document.getElementById('res-psram-bar');
    if (psBar && S.isFiniteNum(r.psram_total) && S.isFiniteNum(r.psram_free) && r.psram_total > 0) {
      const usedPct = Math.max(0, Math.min(100, ((r.psram_total - r.psram_free) / r.psram_total) * 100));
      psBar.style.width = usedPct.toFixed(1) + '%';
    }
    const dspBar = document.getElementById('res-dsp-bar');
    if (dspBar && S.isFiniteNum(dspMs)) {
      const pct = Math.max(0, Math.min(100, (dspMs / deadline) * 100));
      dspBar.style.width = pct.toFixed(1) + '%';
      dspBar.className = 'prog-fill ' + (pct > 85 ? 'err' : (pct > 65 ? 'warn' : 'ok'));
    }

    const gov = document.getElementById('res-gov-badge');
    if (gov) {
      const gs = r.governor_state || (S.state.status && S.state.status.governor_state) || '--';
      gov.textContent = gs;
      gov.className = 'badge ' + (gs === 'NORMAL' ? 'badge-ok' : (gs === '--' ? 'badge-neutral' : 'badge-warn'));
    }

    const btb = document.querySelector('#res-budget-tbl tbody');
    if (btb) {
      const rows = Array.isArray(r.budget_table) ? r.budget_table : [
        { name: 'Flash Partition (App + Web)', planned: '<= 4.0 MiB / 16 MiB', measured: S.fmtBytes(r.flash_used), status: r.flash_used ? 'MEASURED' : 'PENDING' },
        { name: 'Internal SRAM Free', planned: '>= 120 KiB / 512 KiB', measured: S.fmtBytes(r.sram_free), status: S.isFiniteNum(r.sram_free) ? 'MEASURED' : 'PENDING' },
        { name: 'Internal DMA Free / Max Blk', planned: '>= 64 KiB', measured: `${S.fmtBytes(r.dma_free)} / ${S.fmtBytes(r.dma_largest)}`, status: S.isFiniteNum(r.dma_free) ? 'MEASURED' : 'PENDING' },
        { name: 'Octal PSRAM Free', planned: '>= 4.0 MiB / 8 MiB', measured: S.fmtBytes(r.psram_free), status: S.isFiniteNum(r.psram_free) ? 'MEASURED' : 'PENDING' },
        { name: 'Core 1 Audio DSP Block', planned: '< 7.5 ms (10.667 ms hard)', measured: S.isFiniteNum(dspMs) ? `${dspMs.toFixed(2)} ms (pk ${S.fmtNum(r.dsp_peak_ms, 2)})` : '--', status: S.isFiniteNum(dspMs) ? (dspMs < deadline ? 'PASS' : 'OVERRUN') : 'PENDING' }
      ];
      btb.innerHTML = rows.map((row) => `<tr><td>${S.escHtml(row.name)}</td><td>${S.escHtml(row.planned)}</td><td>${S.escHtml(row.measured)}</td><td>${S.escHtml(row.status)}</td></tr>`).join('');
    }

    const ttb = document.querySelector('#res-tasks-tbl tbody');
    if (ttb) {
      const taskRows = Array.isArray(r.tasks) ? r.tasks.map((t) => ({
        name: t.name,
        core: t.core ?? '--',
        hwm: S.isFiniteNum(t.hwm_bytes) ? `${S.fmtBytes(t.hwm_bytes)} / ${S.fmtBytes(t.stack_size)}` : (t.hwm ?? '--'),
        status: t.status || `P${t.priority ?? '-'}`
      })) : [];
      if (r.queues && !Array.isArray(r.queues)) {
        taskRows.push(
          { name: 'Queue: audio', core: 'C1', hwm: `${r.queues.audio ?? 0} / ${r.queues.audio_cap ?? 8}`, status: 'QUEUE' },
          { name: 'Queue: recorder', core: 'C0', hwm: String(r.queues.recorder ?? 0), status: 'QUEUE' },
          { name: 'Queue: mqtt', core: 'C0', hwm: String(r.queues.mqtt ?? 0), status: 'QUEUE' },
          { name: 'Queue: camera', core: 'C0', hwm: String(r.queues.camera ?? 0), status: 'QUEUE' }
        );
      }
      ttb.innerHTML = taskRows.length
        ? taskRows.map((t) => `<tr><td>${S.escHtml(t.name)}</td><td>${S.escHtml(t.core)}</td><td>${S.escHtml(t.hwm)}</td><td>${S.escHtml(t.status)}</td></tr>`).join('')
        : '<tr><td colspan="4" class="muted">Awaiting task stack &amp; queue metrics from ESP32</td></tr>';
    }

    const ptb = document.querySelector('#res-pins-tbl tbody');
    if (ptb) {
      const pins = Array.isArray(r.pins) && r.pins.length ? r.pins : DEFAULT_PINS;
      ptb.innerHTML = pins.map((p) => `<tr><td>${S.escHtml(p.sub || p.name)}</td><td>${S.escHtml(p.pins)}</td><td>${S.escHtml(p.status)}</td></tr>`).join('');
    }

    const postTb = document.querySelector('#res-post-tbl tbody');
    if (postTb) {
      const checks = Array.isArray(r.post_checks) ? r.post_checks : [];
      postTb.innerHTML = checks.length
        ? checks.map((c) => {
            const ok = c.passed != null ? c.passed : c.pass;
            return `<tr><td>${S.escHtml(c.id || c.name)}</td><td><span class="badge ${ok ? 'badge-ok' : (c.skipped ? 'badge-warn' : 'badge-err')}">${ok ? 'PASS' : (c.skipped ? 'SKIP' : 'FAIL')}</span></td><td>${S.escHtml(c.detail || c.description || '')}</td></tr>`;
          }).join('')
        : '<tr><td colspan="3" class="muted">No POST checks reported yet</td></tr>';
    }
  }

  S.on('init', buildPage);
  S.on('resources', (d) => { resData = d; if (S.state.activePage === 'resources') render(); });
  S.on('page:enter', (p) => { if (p === 'resources') refresh(); });
})(window.SUARA);
