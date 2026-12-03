'use strict';

(function (S) {
  const PCM24_48K_BYTES_PER_SEC = 144000;
  let recActive = false;
  let recTargetSec = 10;
  let recStartMs = 0;
  let recPollPending = false;
  let recTimerHandle = null;
  let recordingsData = { files: [], storage_free_bytes: null, storage_total_bytes: null, storage_target: 'psram' };
  let historyRows = [];

  function getSelectedDuration() {
    const sel = document.getElementById('rec-dur-sel');
    const cust = document.getElementById('rec-dur-custom');
    if (!sel) return 10;
    if (sel.value === 'custom') return Math.max(1, Number(cust && cust.value) || 15);
    return Number(sel.value) || 10;
  }

  function updateRecUi() {
    const btnStart = document.getElementById('rec-start-btn');
    const btnStop = document.getElementById('rec-stop-btn');
    const elTimer = document.getElementById('rec-timer');
    const elCap = document.getElementById('rec-cap-info');

    if (btnStart) {
      btnStart.disabled = recActive;
      btnStart.classList.toggle('recording', recActive);
    }
    if (btnStop) btnStop.disabled = !recActive;
    const pageStart = document.getElementById('rec-page-start');
    const pageStop = document.getElementById('rec-page-stop');
    if (pageStart) pageStart.disabled = recActive;
    if (pageStop) pageStop.disabled = !recActive;

    if (elTimer) {
      const elapsed = recActive ? (recordingsData.active_duration_s ?? (Date.now() - recStartMs) / 1000) : 0;
      elTimer.textContent = `${S.fmtDuration(elapsed)} / ${S.fmtDuration(recTargetSec)}`;
    }

    if (elCap) {
      if (S.isFiniteNum(recordingsData.storage_free_bytes)) {
        const maxSec = recordingsData.storage_max_duration_s ?? Math.floor(recordingsData.storage_free_bytes / PCM24_48K_BYTES_PER_SEC);
        elCap.textContent = `Free: ${S.fmtBytes(recordingsData.storage_free_bytes)} (max ~${S.fmtDuration(maxSec)} @ 48k/24b)`;
      } else {
        elCap.textContent = 'Storage: --';
      }
    }
  }

  function syncTimer() {
    if (recActive && !recTimerHandle) {
      recTimerHandle = setInterval(async () => {
        if (recPollPending) return;
        recPollPending = true;
        try { await refreshRecordings(); }
        finally { recPollPending = false; }
      }, 1000);
    } else if (!recActive && recTimerHandle) {
      clearInterval(recTimerHandle);
      recTimerHandle = null;
    }
  }

  function recordingError(action, error) {
    const message = error.message === 'UNAUTHORIZED'
      ? 'Open Settings, enter the device API token, and click Save Local Token.'
      : error.message;
    S.toast(`Record ${action} failed: ${message}`, 'err');
  }

  async function startRecording(targetOverride) {
    recTargetSec = getSelectedDuration();
    const target = targetOverride || recordingsData.storage_target || 'psram';
    try {
      await S.apiFetch('/api/recordings/start', {
        method: 'POST',
        body: { duration_s: recTargetSec, target }
      });
      recActive = true;
      recStartMs = Date.now();
      recordingsData.active_duration_s = 0;
      syncTimer();
      updateRecUi();
      updateLatestDownload();
      renderRecordingsPage();
      S.toast(`Recording started (${recTargetSec}s, PCM24 48kHz)`);
    } catch (e) {
      recordingError('start', e);
    }
  }

  async function stopRecording() {
    try {
      await S.apiFetch('/api/recordings/stop', { method: 'POST', body: {} });
      recActive = false;
      syncTimer();
      updateRecUi();
      await refreshRecordings();
      S.toast('Recording stopped & finalized');
    } catch (e) {
      recordingError('stop', e);
    }
  }

  async function refreshRecordings() {
    try {
      const d = await S.apiFetch('/api/recordings');
      if (d && typeof d === 'object') {
        recordingsData = Object.assign(recordingsData, d);
        if (Array.isArray(d.recordings)) {
          recordingsData.files = d.recordings.slice().reverse().map((record) => ({
            ...record,
            filename: (record.file_path || '').split(/[\\/]/).pop() || `${record.id}.wav`,
            timestamp: Number.isFinite(record.start_timestamp_ms) && record.start_timestamp_ms > 0
              ? `Uptime ${S.fmtDuration(record.start_timestamp_ms / 1000)}` : null,
            storage_target: (record.file_path || '').startsWith('psram://') ? 'psram' : null,
            calibration_profile_id: record.cal_profile_id
          }));
        }
        if (d.storage && typeof d.storage === 'object') {
          recordingsData.storage_free_bytes = d.storage.free_bytes;
          recordingsData.storage_total_bytes = d.storage.total_bytes;
          recordingsData.storage_max_duration_s = d.storage.max_duration_s;
        }
        if (typeof d.recording === 'boolean') recActive = d.recording;
        else if (typeof d.active === 'boolean') recActive = d.active;
        recordingsData.active_duration_s = S.isFiniteNum(d.active?.duration_s) ? d.active.duration_s : null;
      }
    } catch (_) {}
    syncTimer();
    updateRecUi();
    updateLatestDownload();
    renderRecordingsPage();
  }

  async function refreshHistory() {
    try {
      const d = await S.apiFetch('/api/history');
      if (d && Array.isArray(d.records)) historyRows = d.records;
      else if (Array.isArray(d)) historyRows = d;
    } catch (_) {}
    renderRecordingsPage();
  }

  function updateLatestDownload() {
    const dl = document.getElementById('rec-dl-latest');
    const player = document.getElementById('rec-audio-player');
    const files = recordingsData.files || [];
    if (!recActive && files.length > 0) {
      const latest = files[0];
      const url = `/api/recordings/download?id=${encodeURIComponent(latest.id)}`;
      if (dl) {
        dl.href = url;
        dl.download = latest.filename || 'suara_recording.wav';
        dl.classList.remove('disabled');
      }
      if (player) {
        if (player.getAttribute('src') !== url) player.src = url;
        player.classList.remove('hidden');
      }
    } else {
      if (dl) { dl.removeAttribute('href'); dl.classList.add('disabled'); }
      if (player) { player.pause(); player.removeAttribute('src'); player.classList.add('hidden'); }
    }
  }

  function buildRecordingsPage() {
    const root = document.getElementById('page-recordings');
    if (!root || root.dataset.built) return;
    root.dataset.built = '1';
    root.innerHTML = `
      <div class="stack">
        <article class="panel">
          <div class="panel-hdr">
            <div class="ph-title"><span class="dot dot-laeq"></span><h2>WAV Recordings (PCM 24-bit, 48 kHz Mono — 144,000 B/s)</h2></div>
            <div class="ph-tools">
              <select id="rec-page-target">
                <option value="psram">Bounded PSRAM</option>
                <option value="sd">MicroSD Stream</option>
                <option value="stream">Direct HTTP Stream</option>
              </select>
              <button type="button" class="btn btn-xs btn-rec" id="rec-page-start">&#9679; Start Recording</button>
              <button type="button" class="btn btn-xs" id="rec-page-stop">&#9632; Stop</button>
              <button type="button" class="btn btn-xs" id="rec-page-refresh">Refresh</button>
            </div>
          </div>
          <div class="card-body">
            <div class="alert alert-info" id="rec-storage-banner">Storage capacity: awaiting ESP32 status...</div>
            <div style="margin:8px 0;"><audio id="rec-page-player" controls style="width:100%;height:32px;" preload="none"></audio></div>
            <div class="scroll-y-md">
              <table class="tbl mono" id="rec-files-table">
                <thead><tr><th>Filename</th><th>Timestamp</th><th>Duration</th><th>Size</th><th>Target</th><th>Cal Profile</th><th>Actions</th></tr></thead>
                <tbody><tr><td colspan="7" class="muted">No recordings loaded</td></tr></tbody>
              </table>
            </div>
          </div>
        </article>

        <article class="panel">
          <div class="panel-hdr">
            <div class="ph-title"><span class="dot dot-lzeq"></span><h2>Measurement History Log &amp; Export</h2></div>
            <div class="ph-tools">
              <button type="button" class="btn btn-xs" id="hist-refresh-btn">Refresh</button>
              <button type="button" class="btn btn-xs" id="hist-csv-btn">Export CSV</button>
              <button type="button" class="btn btn-xs" id="hist-json-btn">Export JSON</button>
              <button type="button" class="btn btn-xs btn-primary" id="hist-report-btn">Printable Engineering HTML Report</button>
            </div>
          </div>
          <div class="card-body scroll-y-md">
            <table class="tbl mono" id="hist-table">
              <thead><tr><th>Seq</th><th>Time</th><th>LAeq</th><th>LZeq</th><th>LCeq</th><th>LAFmax</th><th>LCpeak</th><th>Cal</th><th>Flags</th></tr></thead>
              <tbody><tr><td colspan="9" class="muted">No measurement history available (disconnected or empty)</td></tr></tbody>
            </table>
          </div>
        </article>
      </div>`;

    document.getElementById('rec-page-start').addEventListener('click', () => {
      const tgt = document.getElementById('rec-page-target').value;
      startRecording(tgt);
    });
    document.getElementById('rec-page-stop').addEventListener('click', stopRecording);
    document.getElementById('rec-page-refresh').addEventListener('click', refreshRecordings);
    document.getElementById('hist-refresh-btn').addEventListener('click', refreshHistory);
    document.getElementById('hist-csv-btn').addEventListener('click', () => {
      const hdr = 'seq,timestamp,laeq_dba,lzeq_dbz,lceq_dbc,lafmax_dba,lcpeak_dbc,cal_profile,quality_flags';
      const lines = historyRows.map((r) => [
        r.seq ?? '', r.timestamp ?? '', r.laeq ?? '', r.lzeq ?? '', r.lceq ?? '',
        r.lafmax ?? '', r.lcpeak ?? '', r.cal_profile ?? '', (r.quality_flags || []).join('|')
      ].join(','));
      S.downloadText('suara_measurement_history.csv', [hdr].concat(lines).join('\n'), 'text/csv');
    });
    document.getElementById('hist-json-btn').addEventListener('click', () => {
      S.downloadText('suara_measurement_history.json', JSON.stringify(historyRows, null, 2), 'application/json');
    });
    document.getElementById('hist-report-btn').addEventListener('click', () => {
      if (S.report) S.report.generateAndOpen();
    });
  }

  function renderRecordingsPage() {
    const banner = document.getElementById('rec-storage-banner');
    if (banner) {
      if (S.isFiniteNum(recordingsData.storage_free_bytes)) {
        const maxS = recordingsData.storage_max_duration_s ?? Math.floor(recordingsData.storage_free_bytes / PCM24_48K_BYTES_PER_SEC);
        banner.textContent = `Target: ${recordingsData.storage_target || '--'} | Free: ${S.fmtBytes(recordingsData.storage_free_bytes)} / Total: ${S.fmtBytes(recordingsData.storage_total_bytes)} | Max PCM24 48kHz Duration: ${S.fmtDuration(maxS)}`;
      } else {
        banner.textContent = 'Storage status UNAVAILABLE (disconnected or storage backend not mounted).';
      }
    }

    const tb = document.querySelector('#rec-files-table tbody');
    if (tb) {
      const files = recordingsData.files || [];
      if (!files.length) {
        tb.innerHTML = '<tr><td colspan="7" class="muted">No WAV recordings available</td></tr>';
      } else {
        tb.innerHTML = files.map((f, index) => {
          const url = `/api/recordings/download?id=${encodeURIComponent(f.id)}`;
          const available = !recActive && index === 0;
          const playback = available ? `
              <button type="button" class="btn btn-xs" data-play="${S.escHtml(url)}">Play</button>
              <a class="btn btn-xs" href="${S.escHtml(url)}" download="${S.escHtml(f.filename || 'rec.wav')}">WAV</a>
            ` : '<span class="muted">WAV unavailable</span>';
          return `<tr>
            <td>${S.escHtml(f.filename || f.id)}</td>
            <td>${S.escHtml(f.timestamp || '--')}</td>
            <td>${S.fmtDuration(f.duration_s)}</td>
            <td>${S.fmtBytes(f.size_bytes)}</td>
            <td>${S.escHtml(f.storage_target || '--')}</td>
            <td>${S.escHtml(f.calibration_profile_id || '--')}</td>
            <td>
              ${playback}
              <button type="button" class="btn btn-xs btn-danger" data-del="${S.escHtml(f.id)}">Del</button>
            </td>
          </tr>`;
        }).join('');

        tb.querySelectorAll('[data-play]').forEach((b) => {
          b.addEventListener('click', () => {
            const p = document.getElementById('rec-page-player');
            if (p) { p.src = b.dataset.play; p.play().catch(() => {}); }
          });
        });
        tb.querySelectorAll('[data-del]').forEach((b) => {
          b.addEventListener('click', async () => {
            try {
              await S.apiFetch(`/api/recordings?id=${encodeURIComponent(b.dataset.del)}`, { method: 'DELETE' });
              refreshRecordings();
            } catch (e) { S.toast('Delete failed: ' + e.message, 'err'); }
          });
        });
      }
    }

    const htb = document.querySelector('#hist-table tbody');
    if (htb) {
      if (!historyRows.length) {
        htb.innerHTML = '<tr><td colspan="9" class="muted">No measurement history records available</td></tr>';
      } else {
        htb.innerHTML = historyRows.slice(0, 200).map((r) => `<tr>
          <td>${S.escHtml(r.seq ?? '--')}</td>
          <td>${S.escHtml(r.timestamp ?? '--')}</td>
          <td>${S.fmtDb(r.laeq)}</td>
          <td>${S.fmtDb(r.lzeq)}</td>
          <td>${S.fmtDb(r.lceq)}</td>
          <td>${S.fmtDb(r.lafmax)}</td>
          <td>${S.fmtDb(r.lcpeak)}</td>
          <td>${S.escHtml(r.cal_profile ?? '--')}</td>
          <td>${S.escHtml((r.quality_flags || []).join(', ') || 'OK')}</td>
        </tr>`).join('');
      }
    }
  }

  function bindDockControls() {
    const sel = document.getElementById('rec-dur-sel');
    const cust = document.getElementById('rec-dur-custom');
    const btnStart = document.getElementById('rec-start-btn');
    const btnStop = document.getElementById('rec-stop-btn');

    if (sel) sel.addEventListener('change', () => {
      if (cust) cust.classList.toggle('hidden', sel.value !== 'custom');
      recTargetSec = getSelectedDuration();
      updateRecUi();
    });
    if (cust) cust.addEventListener('change', () => { recTargetSec = getSelectedDuration(); updateRecUi(); });
    if (btnStart) btnStart.addEventListener('click', () => startRecording());
    if (btnStop) btnStop.addEventListener('click', stopRecording);
  }

  S.on('init', () => { bindDockControls(); buildRecordingsPage(); updateRecUi(); });
  S.on('page:enter', (p) => { if (p === 'recordings') { refreshRecordings(); refreshHistory(); } });
  S.on('connection', (c) => { if (c) refreshRecordings(); });

  S.recording = { startRecording, stopRecording, refreshRecordings, refreshHistory };
})(window.SUARA);
