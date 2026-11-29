'use strict';

(function (S) {
  const MODES = [
    'FULL_MULTIMODAL',
    'PRECISION_SLM',
    'ACOUSTIC_INTELLIGENCE',
    'TRAFFIC_VISION',
    'AUTO_CALIBRATION',
    'RECORDING',
    'DIAGNOSTICS',
    'LOW_POWER_MONITORING'
  ];

  function buildPage() {
    const root = document.getElementById('page-settings');
    if (!root || root.dataset.built) return;
    root.dataset.built = '1';

    const modeOpts = MODES.map((m) => `<option value="${m}">${m}</option>`).join('');
    root.innerHTML = `
      <div class="stack">
        <div class="grid-2">
          <article class="panel">
            <div class="panel-hdr"><div class="ph-title"><span class="dot dot-laeq"></span><h2>Operating Mode &amp; Authentication</h2></div></div>
            <div class="card-body stack">
              <div class="form-grid">
                <div class="field"><label for="set-mode">Active Operating Mode (No Reflash)</label><select id="set-mode">${modeOpts}</select></div>
                <div class="field"><label for="set-tz">Timezone (POSIX / IANA)</label><input id="set-tz" type="text" value="WIB-7"></div>
                <div class="field"><label for="set-auth-tok">Browser API Auth Token (Bearer)</label><input id="set-auth-tok" type="password" placeholder="Set token for mutating APIs"></div>
                <div class="field"><label for="set-dev-id">Device ID</label><input id="set-dev-id" type="text" value="suara-esp32s3-01"></div>
              </div>
              <div class="ph-tools">
                <button type="button" class="btn btn-primary" id="set-save-token">Save Local Token</button>
                <button type="button" class="btn btn-danger" id="set-reboot-btn">Reboot ESP32-S3</button>
              </div>
            </div>
          </article>

          <article class="panel">
            <div class="panel-hdr"><div class="ph-title"><span class="dot dot-lzeq"></span><h2>Wi-Fi STA &amp; SoftAP Provisioning</h2></div></div>
            <div class="card-body form-grid">
              <div class="field"><label for="set-wifi-ssid">Wi-Fi STA SSID</label><input id="set-wifi-ssid" type="text" placeholder="Station SSID"></div>
              <div class="field"><label for="set-wifi-pass">Wi-Fi STA Password</label><input id="set-wifi-pass" type="password" placeholder="Leave blank to keep"></div>
              <div class="field"><label for="set-ap-ssid">Fallback SoftAP SSID</label><input id="set-ap-ssid" type="text" value="SUARA-ESP32S3"></div>
              <div class="field"><label for="set-mdns">mDNS Hostname</label><input id="set-mdns" type="text" value="suara"></div>
            </div>
          </article>
        </div>

        <div class="grid-2">
          <article class="panel">
            <div class="panel-hdr"><div class="ph-title"><span class="dot dot-lceq"></span><h2>MQTT Telemetry &amp; Legacy Compatibility</h2></div></div>
            <div class="card-body form-grid">
              <div class="field"><label for="set-mqtt-host">Broker Host / IP (Never hardcoded localhost)</label><input id="set-mqtt-host" type="text" placeholder="broker.example.local"></div>
              <div class="field"><label for="set-mqtt-port">Port</label><input id="set-mqtt-port" type="number" value="1883"></div>
              <div class="field"><label for="set-mqtt-user">Username</label><input id="set-mqtt-user" type="text"></div>
              <div class="field"><label for="set-mqtt-pass">Password</label><input id="set-mqtt-pass" type="password" placeholder="Leave blank to keep"></div>
              <div class="field"><label for="set-mqtt-qos">QoS</label><select id="set-mqtt-qos"><option value="0">0</option><option value="1" selected>1 (Recommended)</option></select></div>
              <div class="field"><label for="set-mqtt-legacy-topic">Legacy Topic</label><input id="set-mqtt-legacy-topic" type="text" value="kebisingan/alat1"></div>
              <div class="field field-check"><input id="set-mqtt-tls" type="checkbox"><label for="set-mqtt-tls">Enable TLS (MQTTS)</label></div>
              <div class="field field-check"><input id="set-mqtt-legacy" type="checkbox" checked><label for="set-mqtt-legacy">Publish Legacy Topic + Schema v2</label></div>
            </div>
          </article>

          <article class="panel">
            <div class="panel-hdr"><div class="ph-title"><span class="dot dot-fft"></span><h2>Optional Peripherals (Disabled Safely When Absent)</h2></div></div>
            <div class="card-body form-grid">
              <div class="field field-check"><input id="set-periph-cam" type="checkbox" checked><label for="set-periph-cam">OV5640 Camera Module</label></div>
              <div class="field field-check"><input id="set-periph-sd" type="checkbox"><label for="set-periph-sd">MicroSD Storage</label></div>
              <div class="field field-check"><input id="set-periph-gps" type="checkbox"><label for="set-periph-gps">UART NMEA GPS Receiver</label></div>
              <div class="field field-check"><input id="set-periph-ina" type="checkbox"><label for="set-periph-ina">INA219 Power Monitor (I2C)</label></div>
              <div class="field field-check"><input id="set-periph-env" type="checkbox"><label for="set-periph-env">Environmental Temp/RH Sensor</label></div>
            </div>
          </article>
        </div>

        <div class="ph-tools" style="justify-content:flex-end;">
          <button type="button" class="btn" id="set-reload-btn">Reload from ESP32</button>
          <button type="button" class="btn btn-primary" id="set-save-all-btn">Save Configuration to ESP32</button>
        </div>
      </div>`;

    document.getElementById('set-auth-tok').value = S.state.authToken || '';
    document.getElementById('set-save-token').addEventListener('click', () => {
      S.setAuthToken(document.getElementById('set-auth-tok').value);
      S.toast('Local API auth token updated');
    });
    document.getElementById('set-reload-btn').addEventListener('click', refresh);
    document.getElementById('set-save-all-btn').addEventListener('click', saveAll);
    document.getElementById('set-reboot-btn').addEventListener('click', async () => {
      if (!window.confirm('Reboot ESP32-S3 device now?')) return;
      try {
        await S.apiFetch('/api/system/reboot', { method: 'POST', body: {} });
        S.toast('Reboot command sent', 'warn');
      } catch (e) { S.toast('Reboot failed: ' + e.message, 'err'); }
    });
  }

  async function refresh() {
    try {
      const d = await S.apiFetch('/api/settings');
      if (!d) return;
      S.state.settings = d;
      const setV = (id, v) => { const e = document.getElementById(id); if (e && v != null) e.value = v; };
      const setC = (id, v) => { const e = document.getElementById(id); if (e && typeof v === 'boolean') e.checked = v; };
      setV('set-mode', d.mode);
      setV('set-tz', d.timezone);
      setV('set-dev-id', d.device_id);
      setV('set-wifi-ssid', d.wifi_ssid);
      setV('set-ap-ssid', d.ap_ssid);
      setV('set-mdns', d.mdns_host);
      setV('set-mqtt-host', d.mqtt_host);
      setV('set-mqtt-port', d.mqtt_port);
      setV('set-mqtt-user', d.mqtt_user);
      setV('set-mqtt-qos', d.mqtt_qos);
      setV('set-mqtt-legacy-topic', d.mqtt_legacy_topic);
      setC('set-mqtt-tls', d.mqtt_tls);
      setC('set-mqtt-legacy', d.mqtt_legacy_compat);
      setC('set-periph-cam', d.enable_camera);
      setC('set-periph-sd', d.enable_sd);
      setC('set-periph-gps', d.enable_gps);
      setC('set-periph-ina', d.enable_ina219);
      setC('set-periph-env', d.enable_env_sensor);
    } catch (_) {}
  }

  async function saveAll() {
    S.setAuthToken(document.getElementById('set-auth-tok').value);
    const body = {
      mode: document.getElementById('set-mode').value,
      timezone: document.getElementById('set-tz').value,
      device_id: document.getElementById('set-dev-id').value,
      wifi_ssid: document.getElementById('set-wifi-ssid').value,
      wifi_pass: document.getElementById('set-wifi-pass').value || undefined,
      ap_ssid: document.getElementById('set-ap-ssid').value,
      mdns_host: document.getElementById('set-mdns').value,
      mqtt_host: document.getElementById('set-mqtt-host').value,
      mqtt_port: Number(document.getElementById('set-mqtt-port').value) || 1883,
      mqtt_user: document.getElementById('set-mqtt-user').value,
      mqtt_pass: document.getElementById('set-mqtt-pass').value || undefined,
      mqtt_qos: Number(document.getElementById('set-mqtt-qos').value) || 1,
      mqtt_legacy_topic: document.getElementById('set-mqtt-legacy-topic').value,
      mqtt_tls: document.getElementById('set-mqtt-tls').checked,
      mqtt_legacy_compat: document.getElementById('set-mqtt-legacy').checked,
      enable_camera: document.getElementById('set-periph-cam').checked,
      enable_sd: document.getElementById('set-periph-sd').checked,
      enable_gps: document.getElementById('set-periph-gps').checked,
      enable_ina219: document.getElementById('set-periph-ina').checked,
      enable_env_sensor: document.getElementById('set-periph-env').checked
    };
    try {
      await S.apiFetch('/api/settings', { method: 'POST', body });
      S.toast('Settings saved to ESP32');
    } catch (e) {
      S.toast('Save failed: ' + e.message, 'err');
    }
  }

  S.on('init', buildPage);
  S.on('page:enter', (p) => { if (p === 'settings') refresh(); });
})(window.SUARA);
