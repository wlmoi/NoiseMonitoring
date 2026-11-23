#!/usr/bin/env python3
"""
capture_raw.py — Rekam sinyal dari ESP32 untuk diagnosis spektrum.

Sampel yang direkam adalah output ESP32 SETELAH filter IIR (INMP441 EQ + DC blocker)
dan SEBELUM dikali calib — sama persis dengan yang diterima main.py.

Cara pakai (di Raspberry Pi, HENTIKAN main.py dulu karena port-nya dipakai):
    python3 capture_raw.py                          # 10 detik, /dev/ttyACM0, nada uji 1000 Hz
    python3 capture_raw.py -t 10 -o uji_1k_on       # speaker 1 kHz MENYALA
    python3 capture_raw.py -t 10 -o uji_1k_off      # speaker MATI
    python3 capture_raw.py --tone 500 -o uji_500    # nada uji lain

Output:
    <nama>.wav        sinyal, 48 kHz float32 (dinormalisasi ke 24-bit full scale) -> bisa dibuka MATLAB
    <nama>_plot.png   domain waktu, zoom di batas frame, dan spektrum
    ringkasan di terminal: kontinuitas frame, amplitudo, korelasi sampel,
    puncak frekuensi, level per pita, dan pita nada uji vs tetangganya
"""
import argparse
import struct
import sys
import time

import numpy as np
import serial

FS             = 48000
SAMPLES_SHORT  = 6000
FRAME_MS       = 1000 * SAMPLES_SHORT / FS   # 125 ms
START          = struct.pack('<I', 0xAA55AA55)
END_MARKER     = 0x55AA55AA
HEADER_FMT     = '<II5f'                     # start, ts_ms, lat, lon, calib, batt, mode
HEADER_SIZE    = struct.calcsize(HEADER_FMT)  # 28
FRAME_SIZE     = HEADER_SIZE + SAMPLES_SHORT * 4 + 4   # 24032, sama dengan main.py
FULL_SCALE     = 8388607.0                   # 2^23 - 1 (24-bit, MIC_CONVERT >> 8)


def parse_frames(buf):
    """Ambil semua frame utuh dari bytearray. Return (frames, sisa_buffer, n_corrupt)."""
    frames, corrupt = [], 0
    while True:
        i = buf.find(START)
        if i < 0:
            return frames, buf[-3:], corrupt
        if len(buf) - i < FRAME_SIZE:
            return frames, buf[i:], corrupt
        fr = bytes(buf[i:i + FRAME_SIZE])
        if struct.unpack('<I', fr[-4:])[0] != END_MARKER:
            corrupt += 1
            buf = buf[i + 1:]
            continue
        h = struct.unpack(HEADER_FMT, fr[:HEADER_SIZE])
        s = np.frombuffer(fr[HEADER_SIZE:HEADER_SIZE + SAMPLES_SHORT * 4], dtype='<f4').copy()
        frames.append({'ts': h[1], 'calib': h[4], 'batt': h[5], 'mode': h[6], 'x': s})
        buf = buf[i + FRAME_SIZE:]


def capture(port, seconds):
    try:
        ser = serial.Serial(port, 115200, timeout=0.05)
    except serial.SerialException as e:
        sys.exit(f"Tidak bisa membuka {port}: {e}\n"
                 "-> Pastikan main.py sudah dihentikan dan port-nya benar (-p).")
    ser.reset_input_buffer()
    buf, frames, corrupt = bytearray(), [], 0
    t_end = time.time() + seconds + 0.5
    while time.time() < t_end:
        buf += ser.read(16384)
        new, buf, c = parse_frames(buf)
        frames += new
        corrupt += c
    ser.close()
    return frames[1:], corrupt          # frame pertama dibuang (bisa setengah jalan)


def third_octave_levels(x):
    """Level per pita (dB SPL tanpa calib) memakai OctaveFilterBank dari main.py."""
    try:
        import main as M
        fb = M.OctaveFilterBank(FS, M.OCTAVE_FRACTION, M.OCTAVE_ORDER, M.FREQ_LIMITS)
        return np.array(fb.freq), np.array(fb.filter_signal_to_leq_bands(x))
    except Exception as e:
        print(f"  (lewati level per pita: {e})")
        return None, None


def analyze(frames, corrupt, out, tone):
    if not frames:
        print("Tidak ada frame valid. Cek port / apakah main.py masih jalan.")
        return
    x  = np.concatenate([f['x'] for f in frames]).astype(np.float64)
    ts = np.array([f['ts'] for f in frames], dtype=np.int64)
    dt = np.diff(ts)

    print("\n=== 1. KONTINUITAS DATA ===")
    print(f"Frame valid      : {len(frames)}   corrupt (rusak di jalur USB/Pi): {corrupt}")
    print(f"Durasi sampel    : {len(x)/FS:.2f} s")
    late = 0
    if len(dt):
        late = int(np.sum(dt > FRAME_MS + 10))
        print(f"Interval frame   : rata2 {dt.mean():.1f} ms, min {dt.min()}, max {dt.max()} "
              f"(ideal {FRAME_MS:.0f} ms)")
        if late == 0:
            verdict = "OK"
        elif corrupt > 0:
            verdict = ("ada celah, TAPI ada frame corrupt -> bisa jadi frame dibuang di Pi, "
                       "bukan sampel hilang di ESP32. Ulangi rekaman.")
        else:
            verdict = "ADA SAMPEL HILANG di ESP32 (DMA overflow?)"
        print(f"Frame terlambat  : {late}  -> {verdict}")
    print(f"calib={frames[-1]['calib']:.4f}  mode={frames[-1]['mode']:.0f}  "
          f"batt={frames[-1]['batt']:.1f}")

    print("\n=== 2. AMPLITUDO & KORELASI ===")
    rms, peak = np.sqrt(np.mean(x**2)), np.max(np.abs(x))
    print(f"RMS  = {rms:14.1f}  ({20*np.log10(rms/FULL_SCALE+1e-20):6.1f} dBFS)")
    print(f"Peak = {peak:14.1f}  ({20*np.log10(peak/FULL_SCALE+1e-20):6.1f} dBFS)"
          + ("  <-- CLIPPING / skala data tidak wajar" if peak > 0.9*FULL_SCALE else ""))
    print(f"DC   = {np.mean(x):14.1f}")

    # Sinyal akustik di 48 kHz sangat berkorelasi antar sampel (sinus 1 kHz: r1 ~ 0.99).
    # Data digital acak (bit error, slot I2S kosong/mengambang) memberi r1 ~ 0.
    r1 = np.corrcoef(x[:-1], x[1:])[0, 1] if rms > 0 else float('nan')
    print(f"Korelasi lag-1   = {r1:.3f}  -> "
          + ("sinyal akustik wajar" if r1 > 0.5 else
             "<-- sampel hampir tidak berkorelasi = data digital acak, bukan suara "
             "(cek channel I2S L/R, kabel, format data)"))
    print("  (baca nilai ini dari rekaman speaker ON; saat OFF, noise mic sendiri bisa memberi r1 rendah)")

    # Sampel persis 0: mic tidak mengirim data (noise mic sendiri tidak pernah tepat 0)
    zero_frac = float(np.mean(x == 0))
    print(f"Sampel bernilai 0 = {100*zero_frac:.1f}%  "
          + ("(OK)" if zero_frac < 0.01 else
             "<-- MIC TIDAK MENGIRIM DATA (cek VDD 3.3V, GND, SD, SCK, WS, L/R)"))

    # Spike 1 sampel dengan besar 2^k = bit error di jalur data I2S
    # (ESP32 mengalikan dengan gain filter INMP441 ~1.0023 sebelum dikirim)
    e = x[1:-1] - 0.5 * (x[:-2] + x[2:])
    mad = np.median(np.abs(e - np.median(e))) + 1e-9
    spk = np.where(np.abs(e) > 20 * mad)[0]
    spk = spk[np.abs(e[spk]) > 1000]
    bitflips = 0
    if len(spk):
        lg = np.log2(np.abs(e[spk]) / 1.0023)
        bitflips = int(np.sum(np.abs(lg - np.round(lg)) < 0.05))
    print(f"Spike 1-sampel   = {len(spk)}  (dengan besar ~2^k: {bitflips})  -> "
          + ("OK" if bitflips < 3 else
             "<-- BIT ERROR di data I2S: cek kabel/sambungan SD-SCK-WS, panjang kabel, GND bersama"))

    # Lompatan di batas frame vs di dalam frame (hanya bermakna kalau corrupt = 0)
    d = np.abs(np.diff(x))
    b = np.arange(SAMPLES_SHORT - 1, len(x) - 1, SAMPLES_SHORT)
    ratio = 0.0
    if len(b):
        ratio = np.max(d[b]) / (np.percentile(d, 99.9) + 1e-12)
        print(f"Lompatan terbesar di batas frame / lompatan normal (p99.9) = {ratio:.1f}x  "
              + ("(OK)" if ratio < 2 else
                 "<-- ada patahan di batas frame"
                 + (" (mungkin akibat frame corrupt yang dibuang)" if corrupt else "")))

    print("\n=== 3. SPEKTRUM (FFT) ===")
    n = min(len(x), FS * 4)
    w = np.hanning(n)
    X = np.abs(np.fft.rfft(x[:n] * w))
    f = np.fft.rfftfreq(n, 1/FS)
    Xdb = 20*np.log10(X + 1e-12)
    valid = np.where(f > 15)[0]
    idx = valid[np.argsort(X[valid])[::-1]]
    shown = []
    for k in idx:
        if all(abs(f[k]-s) > 50 for s in shown):
            shown.append(f[k])
        if len(shown) == 5:
            break
    print("5 puncak terbesar (Hz): " + ", ".join(f"{s:.0f}" for s in shown))
    tonal = Xdb[idx[0]] - np.median(Xdb[valid])
    print(f"Puncak tertinggi {tonal:.0f} dB di atas median spektrum  -> "
          + ("ada nada jelas di FFT" if tonal > 30 else "mirip NOISE / tidak ada nada jelas"))
    print("  (FFT resolusinya 0,25 Hz, jadi nada bisa terlihat di sini walau di pita 1/3 oktaf "
          "masih tenggelam. Lihat juga bagian 4.)")

    print("\n=== 4. LEVEL PER PITA 1/3 OKTAF (seluruh rekaman, belum dikali calib) ===")
    freq, lev = third_octave_levels(x)
    if lev is not None:
        print("  " + "  ".join(f"{fr:.0f}:{v:.1f}" for fr, v in zip(freq, lev)))
        k = int(np.argmin(np.abs(np.log(freq / tone))))
        neigh = [lev[j] for j in (k - 1, k + 1) if 0 <= j < len(lev)]
        margin = lev[k] - max(neigh)
        print(f"\nPita {freq[k]:.0f} Hz = {lev[k]:.1f} dB, tetangga = "
              + ", ".join(f"{v:.1f}" for v in neigh)
              + f"  -> selisih {margin:+.1f} dB")
        if margin >= 20 and late == 0 and ratio < 2 and bitflips < 3 and zero_frac < 0.01:
            print("  -> nada uji jelas di pita 1/3 oktaf: data ESP32 BENAR, lanjut cek InfluxDB/Grafana")
        elif margin >= 20:
            print("  -> nada uji terlihat, TAPI ada masalah data di atas (sampel hilang/bit error/nol)")
        else:
            print("  -> nada uji TIDAK menonjol di pita 1/3 oktaf (target: >= 20-30 dB di atas tetangga)")

    # Simpan WAV
    try:
        from scipy.io import wavfile
        wavfile.write(f"{out}.wav", FS, (x / FULL_SCALE).astype(np.float32))
        print(f"\nTersimpan: {out}.wav")
    except Exception as e:
        np.save(f"{out}.npy", x)
        print(f"\n(scipy tidak ada: {e}) Tersimpan: {out}.npy")

    # Plot
    try:
        import matplotlib
        matplotlib.use('Agg')
        import matplotlib.pyplot as plt
        t = np.arange(len(x)) / FS * 1000
        fig, ax = plt.subplots(3, 1, figsize=(12, 10))
        ax[0].plot(t[:480], x[:480], '.-')
        ax[0].set(title='10 ms pertama', xlabel='ms', ylabel='nilai sampel')
        c = min(SAMPLES_SHORT * 2, len(x) - 241)
        ax[1].plot(t[c-240:c+240], x[c-240:c+240], '.-')
        ax[1].axvline(t[c], color='r', ls='--', label='batas frame')
        ax[1].set(title='Zoom di batas frame (harus mulus kalau tidak ada sampel hilang)',
                  xlabel='ms')
        ax[1].legend()
        ax[2].semilogx(f[1:], Xdb[1:])
        ax[2].axvline(tone, color='r', ls=':', alpha=.6, label=f'nada uji {tone:g} Hz')
        ax[2].set(title='Spektrum', xlabel='Hz', ylabel='dB (relatif)', xlim=(20, 24000))
        ax[2].grid(True, which='both', alpha=.3)
        ax[2].legend()
        plt.tight_layout()
        plt.savefig(f"{out}_plot.png", dpi=120)
        print(f"Tersimpan: {out}_plot.png")
    except Exception as e:
        print(f"(plot gagal: {e})")


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description="Rekam & diagnosis sinyal ESP32")
    ap.add_argument('-p', '--port', default='/dev/ttyACM0')
    ap.add_argument('-t', '--seconds', type=float, default=10)
    ap.add_argument('-o', '--out', default='raw_capture')
    ap.add_argument('--tone', type=float, default=1000, help='frekuensi nada uji (Hz)')
    a = ap.parse_args()
    print(f"Merekam {a.seconds}s dari {a.port} ... (pastikan main.py sudah dihentikan)")
    fr, c = capture(a.port, a.seconds)
    analyze(fr, c, a.out, a.tone)
