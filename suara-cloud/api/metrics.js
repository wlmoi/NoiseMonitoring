import { queryReadings } from '../lib/store.js';

// Prometheus / Grafana Cloud compatible /api/metrics endpoint
export default async function handler(req, res) {
  if (req.method !== 'GET') return res.status(405).end();
  try {
    const rows = await queryReadings('1h', 10);
    const r = rows.length > 0 ? rows[rows.length - 1] : null;
    const lines = [
      '# HELP suara_laeq_db Equivalent continuous A-weighted sound level (dBA)',
      '# TYPE suara_laeq_db gauge',
      '# HELP suara_lceq_db Equivalent continuous C-weighted sound level (dBC)',
      '# TYPE suara_lceq_db gauge',
      '# HELP suara_lzeq_db Equivalent continuous Z-weighted sound level (dBZ)',
      '# TYPE suara_lzeq_db gauge',
      '# HELP suara_dom_hz Dominant spectral frequency (Hz)',
      '# TYPE suara_dom_hz gauge',
      '# HELP suara_sram_free_bytes Free ESP32-S3 internal SRAM (bytes)',
      '# TYPE suara_sram_free_bytes gauge',
      '# HELP suara_psram_free_bytes Free ESP32-S3 Octal PSRAM (bytes)',
      '# TYPE suara_psram_free_bytes gauge'
    ];
    if (r) {
      const dev = String(r.device_id || 'suara-esp32s3-01').replace(/"/g, '');
      const lbl = `{device="${dev}"}`;
      if (r.laeq_db != null) lines.push(`suara_laeq_db${lbl} ${r.laeq_db}`);
      if (r.lceq_db != null) lines.push(`suara_lceq_db${lbl} ${r.lceq_db}`);
      if (r.lzeq_db != null) lines.push(`suara_lzeq_db${lbl} ${r.lzeq_db}`);
      if (r.dom_hz != null)  lines.push(`suara_dom_hz${lbl} ${r.dom_hz}`);
      if (r.sram_free != null) lines.push(`suara_sram_free_bytes${lbl} ${r.sram_free}`);
      if (r.psram_free != null) lines.push(`suara_psram_free_bytes${lbl} ${r.psram_free}`);
    }
    res.setHeader('Content-Type', 'text/plain; version=0.0.4; charset=utf-8');
    return res.status(200).send(lines.join('\n') + '\n');
  } catch (err) {
    return res.status(500).end(String(err?.message || err));
  }
}
