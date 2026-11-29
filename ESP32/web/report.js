'use strict';

(function (S) {
  function buildReportHtml(snap) {
    const st = snap.status || S.state.status || {};
    const m = snap.metrics || S.state.metrics || {};
    const res = snap.resources || S.state.resources || {};
    const bands = (m.octave_31 && Array.isArray(m.octave_31.z)) ? m.octave_31.z : [];
    const now = new Date().toISOString();

    const sramFree = (res.internal_sram && res.internal_sram.free) ?? res.sram_free_bytes ?? st.sram_free_bytes;
    const psramFree = (res.psram && res.psram.free) ?? res.psram_free_bytes ?? st.psram_free_bytes;
    const dspMs = (res.dsp && res.dsp.exec_ms) ?? res.dsp_exec_ms ?? st.dsp_exec_ms;

    const bandRows = S.OCTAVE_NOMINAL_HZ.map((hz, i) => {
      const zone = (i >= S.OCTAVE_VALID_MIN_IDX && i <= S.OCTAVE_VALID_MAX_IDX) ? 'Validated (63Hz-8kHz)' : 'Unvalidated Edge';
      return `<tr><td>${i + 1}</td><td>${hz} Hz</td><td>${S.fmtDb(bands[i])}</td><td>${zone}</td></tr>`;
    }).join('');

    return `<!DOCTYPE html>
<html lang="en"><head><meta charset="UTF-8"><title>SUARA Engineering Verification Report</title>
<style>
  body { font-family: system-ui, sans-serif; color: #0F172A; margin: 24px; font-size: 12.5px; }
  h1 { margin: 0 0 4px 0; font-size: 20px; }
  h2 { border-bottom: 1px solid #CBD5E1; padding-bottom: 3px; margin-top: 18px; font-size: 14px; }
  .banner { background: #FEF3C7; border: 2px solid #D97706; padding: 10px 12px; font-weight: 700; margin: 10px 0 16px 0; }
  .grid { display: grid; grid-template-columns: repeat(3, 1fr); gap: 10px; }
  .box { border: 1px solid #CBD5E1; padding: 8px; border-radius: 4px; }
  .mono { font-family: ui-monospace, Consolas, monospace; }
  table { width: 100%; border-collapse: collapse; margin-top: 6px; font-size: 11.5px; }
  th, td { border: 1px solid #CBD5E1; padding: 4px 6px; text-align: left; }
  th { background: #F1F5F9; }
  @media print { .no-print { display: none; } }
</style></head><body>
  <div class="no-print" style="margin-bottom:12px;">
    <button onclick="window.print()">Print / Save as PDF</button>
  </div>
  <h1>SUARA — ESP32-S3 Precision Acoustic Engineering Report</h1>
  <div class="mono">Generated: ${S.escHtml(now)} | Device: ${S.escHtml(st.device_id || 'ESP32-S3 SUARA')} | FW: ${S.escHtml(st.fw_version || '--')}</div>
  <div class="banner">
    ENGINEERING VERIFICATION REPORT — NOT AN ACCREDITED CALIBRATION CERTIFICATE.<br>
    Design Target: IEC 61672 Class 1 Design Target (NOT Class 1 Certified). Calibration State: ${S.escHtml(st.cal_mode || 'UNCALIBRATED')}.
  </div>

  <h2>1. Primary Acoustic Measurements (Calculated on ESP32)</h2>
  <div class="grid mono">
    <div class="box"><b>LAeq (${S.escHtml(m.interval || '--')})</b><div style="font-size:20px">${S.fmtDb(m.laeq)} dBA</div><div>U: ${S.isFiniteNum(m.uncertainty_db) ? '± ' + m.uncertainty_db.toFixed(1) + ' dB' : '--'}</div></div>
    <div class="box"><b>LZeq (${S.escHtml(m.interval || '--')})</b><div style="font-size:20px">${S.fmtDb(m.lzeq)} dBZ</div><div>Duration: ${S.fmtDuration(m.duration_s)}</div></div>
    <div class="box"><b>LCeq (${S.escHtml(m.interval || '--')})</b><div style="font-size:20px">${S.fmtDb(m.lceq)} dBC</div><div>LCeq − LAeq: ${S.fmtDbRaw(m.lc_minus_la)} dB</div></div>
  </div>
  <table class="mono">
    <tr><th>LAF</th><th>LAS</th><th>LAFmax</th><th>LCpeak</th><th>L90</th><th>LAE</th><th>Sample Rate</th><th>Coverage / Drops</th><th>Quality Flags</th></tr>
    <tr>
      <td>${S.fmtDb(m.laf)}</td><td>${S.fmtDb(m.las)}</td><td>${S.fmtDb(m.lafmax)}</td>
      <td>${S.fmtDb(m.lcpeak)}</td><td>${S.fmtDb(m.l90)}</td><td>${S.fmtDb(m.lae)}</td>
      <td>${S.isFiniteNum(m.sample_rate_hz) ? m.sample_rate_hz + ' Hz' : '--'}</td>
      <td>${S.isFiniteNum(m.coverage_pct) ? m.coverage_pct.toFixed(2) + '%' : '--'} / ${m.samples_lost ?? '--'}</td>
      <td>${S.escHtml((m.quality_flags || []).join(', ') || (S.state.connected ? 'NOMINAL' : 'DISCONNECTED'))}</td>
    </tr>
  </table>

  <h2>2. 31-Band One-Third-Octave Spectrum (Z-Weighted, IEC 61260-1)</h2>
  <table class="mono">
    <thead><tr><th>#</th><th>Nominal Frequency</th><th>Level (dBZ)</th><th>Validation Zone</th></tr></thead>
    <tbody>${bandRows}</tbody>
  </table>

  <h2>3. Hardware &amp; Real-Time Integrity Summary</h2>
  <table class="mono">
    <tr><th>Operating Mode</th><th>Governor State</th><th>SRAM Free</th><th>PSRAM Free</th><th>DSP Exec / Budget</th><th>POST Status</th></tr>
    <tr>
      <td>${S.escHtml(st.mode || '--')}</td>
      <td>${S.escHtml(res.governor_state || st.governor_state || '--')}</td>
      <td>${S.fmtBytes(sramFree)}</td>
      <td>${S.fmtBytes(psramFree)}</td>
      <td>${S.isFiniteNum(dspMs) ? dspMs.toFixed(2) + ' ms' : '--'} / 10.667 ms</td>
      <td>${S.escHtml(st.post_status || '--')}</td>
    </tr>
  </table>
</body></html>`;
  }

  async function generateAndOpen() {
    let snap = {};
    try { snap = await S.apiFetch('/api/report'); } catch (_) {}
    const html = buildReportHtml(snap || {});
    const win = window.open('', '_blank');
    if (win) {
      win.document.open();
      win.document.write(html);
      win.document.close();
    } else {
      S.downloadText('suara_engineering_report.html', html, 'text/html');
      S.toast('Popup blocked — downloaded engineering HTML report');
    }
  }

  S.report = { buildReportHtml, generateAndOpen };
})(window.SUARA);
