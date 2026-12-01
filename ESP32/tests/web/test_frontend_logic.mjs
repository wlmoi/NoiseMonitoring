import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const appJsPath = path.resolve(__dirname, '../../web/app.js');
const appCode = fs.readFileSync(appJsPath, 'utf8');

const sandbox = {
  globalThis: null,
  console,
  Float32Array,
  Int16Array,
  ArrayBuffer,
  DataView,
  Map,
  Set,
  Number,
  Math,
  Date,
  setTimeout,
  clearTimeout,
  setInterval,
  clearInterval
};
sandbox.globalThis = sandbox;
vm.createContext(sandbox);
vm.runInContext(appCode, sandbox);

const S = sandbox.SUARA;
assert.ok(S, 'SUARA namespace must be exposed');

// 1. Strict null/NaN/sub-floor formatting (never fabricate numbers or show -171 dB silence artifacts)
assert.equal(S.fmtDb(null), '--.-');
assert.equal(S.fmtDb(undefined), '--.-');
assert.equal(S.fmtDb(NaN), '--.-');
assert.equal(S.fmtDb(Infinity), '--.-');
assert.equal(S.fmtDb(-171.1), '--.-');
assert.equal(S.fmtDb(64.26), '64.3');
assert.equal(S.fmtNum(null, 2), '--');
assert.equal(S.fmtDuration(null), '--');
assert.equal(S.fmtDuration(65), '01:05');
assert.equal(S.fmtBytes(null), '--');
assert.equal(S.fmtBytes(2048), '2.0 KiB');

// 2. ISO 31-band range & validated indices (63 Hz .. 8 kHz)
assert.equal(S.OCTAVE_NOMINAL_HZ.length, 31);
assert.equal(S.OCTAVE_LABELS.length, 31);
assert.equal(S.OCTAVE_NOMINAL_HZ[0], 20);
assert.equal(S.OCTAVE_NOMINAL_HZ[30], 20000);
assert.equal(S.OCTAVE_NOMINAL_HZ[S.OCTAVE_VALID_MIN_IDX], 63);
assert.equal(S.OCTAVE_NOMINAL_HZ[S.OCTAVE_VALID_MAX_IDX], 8000);
assert.equal(S.EVIDENCE_STATES.length, 10);

// 3. Binary WebSocket frame decoder — FFT (0x01)
{
  const count = 4;
  const buf = new ArrayBuffer(16 + count * 4);
  const dv = new DataView(buf);
  dv.setUint16(0, 0x5355, true);
  dv.setUint8(2, 0x01);
  dv.setUint8(3, 0x01); // calibrated
  dv.setUint32(4, 42, true);
  dv.setUint32(8, 48000, true);
  dv.setUint16(12, count, true);
  dv.setUint16(14, 4096, true);
  dv.setFloat32(16, 45.5, true);
  dv.setFloat32(20, 62.25, true);
  dv.setFloat32(24, 94.0, true);
  dv.setFloat32(28, 31.75, true);

  const frame = S.decodeBinaryFrame(buf);
  assert.ok(frame);
  assert.equal(frame.frameType, S.FRAME_FFT);
  assert.equal(frame.calibrated, true);
  assert.equal(frame.clipped, false);
  assert.equal(frame.seq, 42);
  assert.equal(frame.sampleRateHz, 48000);
  assert.equal(frame.meta, 4096);
  assert.equal(frame.values.length, 4);
  assert.ok(Math.abs(frame.values[2] - 94.0) < 1e-5);
}

// 4. Binary WebSocket frame decoder — Waveform min/max envelope (0x02)
{
  const count = 3;
  const buf = new ArrayBuffer(16 + count * 4);
  const dv = new DataView(buf);
  dv.setUint16(0, 0x5355, true);
  dv.setUint8(2, 0x02);
  dv.setUint8(3, 0x06); // clipped (0x02) | gap (0x04)
  dv.setUint32(4, 7, true);
  dv.setUint32(8, 48000, true);
  dv.setUint16(12, count, true);
  dv.setUint16(14, 128, true);
  dv.setInt16(16, -12000, true); dv.setInt16(18, 15000, true);
  dv.setInt16(20, -32768, true); dv.setInt16(22, 32767, true);
  dv.setInt16(24, -500, true); dv.setInt16(26, 600, true);

  const frame = S.decodeBinaryFrame(buf);
  assert.ok(frame);
  assert.equal(frame.frameType, S.FRAME_WAVEFORM);
  assert.equal(frame.clipped, true);
  assert.equal(frame.gap, true);
  assert.equal(frame.minVals[1], -32768);
  assert.equal(frame.maxVals[1], 32767);
}

// 5. Reject bad magic & truncated buffers
{
  const bad = new ArrayBuffer(20);
  assert.equal(S.decodeBinaryFrame(bad), null);
  const shortBuf = new ArrayBuffer(10);
  assert.equal(S.decodeBinaryFrame(shortBuf), null);
}

console.log('[PASS] Node frontend logic & binary WebSocket decoder tests passed.');
