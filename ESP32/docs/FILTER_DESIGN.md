# Digital Filter Design & Coefficient Verification

## 1. Overview
All metrology digital filters in SUARA are designed at **$f_s = 48\,000\text{ Hz}$** using Python/SciPy (`ESP32/tools/coefficient_generation/design_filters.py`), verified against exact analytical IEC 61672-1 / IEC 61260-1 transfer functions, and exported as immutable C++ header tables compiled directly into firmware (`components/weighting_filters/` and `components/octave_analyzer/`).

All runtime biquad stages execute in **Direct Form II Transposed** with persistent per-section states (`w0, w1`) to preserve continuous phase and eliminate 1-second reset transients.

## 2. Continuous DC-Blocking Filter
- **Topology**: 1st-order high-pass IIR:
  $$H_{\text{DC}}(z) = \frac{1 - z^{-1}}{1 - r\,z^{-1}}$$
- **Design**: Cutoff $f_c \approx 5\text{ Hz}$ ($r \approx 0.99935$ at $48\text{ kHz}$), providing $> 40\text{ dB}$ DC rejection, $< 0.03\text{ dB}$ attenuation at $20\text{ Hz}$, and $\approx 32\times$ faster transient settling than legacy `edge.cpp` ($r = 0.999975$).
- **Placement**: Runs once immediately after 24-bit PCM-to-Pascal conversion, upstream of all weighting, octave, FFT, and waveform branches.

## 3. Broadband A-, C-, and Z-Weighting Filters
- **Analog Prototypes (IEC 61672-1)**:
  - Poles at $f_1 = 20.598997\text{ Hz}$ (double), $f_2 = 107.65265\text{ Hz}$, $f_3 = 737.86223\text{ Hz}$, $f_4 = 12194.217\text{ Hz}$ (double).
  - Normalized to $0.000\text{ dB}$ at $f = 1000\text{ Hz}$.
- **High-Frequency Bilinear Warping Mitigation**:
  - A naive bilinear transform at $48\text{ kHz}$ warps $f_4 = 12.194\text{ kHz}$, causing several dB of excess roll-off at $16\text{–}20\text{ kHz}$.
  - SUARA's coefficient generator applies matched-Z / high-frequency-compensated SOS design (3–4 SOS sections for A-weighting, 2–3 SOS sections for C-weighting) achieving **$\le 0.15\text{ dB}$ error from $20\text{ Hz}$ to $12.5\text{ kHz}$** and **$\le 0.50\text{ dB}$ at $16\text{ kHz}$** relative to exact analytical IEC 61672-1 curves.
  - Z-weighting passes the DC-blocked signal with flat $0.0\text{ dB}$ gain across the measurement band.
- **Verification**: Eliminates the legacy `main.py` $+8.2\text{ dB}$ C-weighting error at $20\text{ kHz}$ and replaces band-summed approximation with true continuous time-domain filtering.

## 4. 31-Band Base-10 One-Third-Octave Multirate Bank
- **Frequency Grid**: Exact base-10 $G = 10^{3/10}$, $f_m(k) = 1000 \cdot 10^{k/10}$ for $k \in [-17, +13]$ (nominal $20\text{ Hz}$ to $20\text{ kHz}$).
- **Why Multirate Decimation is Mandatory**: Designing a $20\text{ Hz}$ 6th-order bandpass filter directly at $f_s = 48\,000\text{ Hz}$ places poles at $|p| > 0.9997$, causing severe quantization noise and instability in single-precision arithmetic.
- **Shared Decimation Pyramid (Continuous Stateful)**:
  - **Stage 0 ($48\,000\text{ Hz}$)**: Bands $10\text{k}, 12.5\text{k}, 16\text{k}, 20\text{k}\text{ Hz}$
  - **Stage 1 ($24\,000\text{ Hz}$, $\div 2$)**: Bands $4\text{k}, 5\text{k}, 6.3\text{k}, 8\text{k}\text{ Hz}$
  - **Stage 2 ($12\,000\text{ Hz}$, $\div 4$)**: Bands $2\text{k}, 2.5\text{k}, 3.15\text{k}\text{ Hz}$
  - **Stage 3 ($6\,000\text{ Hz}$, $\div 8$)**: Bands $1\text{k}, 1.25\text{k}, 1.6\text{k}\text{ Hz}$
  - **Stage 4 ($3\,000\text{ Hz}$, $\div 16$)**: Bands $500, 630, 800\text{ Hz}$
  - **Stage 5 ($1\,500\text{ Hz}$, $\div 32$)**: Bands $250, 315, 400\text{ Hz}$
  - **Stage 6 ($750\text{ Hz}$, $\div 64$)**: Bands $20, 25, 31.5, 40, 50, 63, 80, 100, 125, 160, 200\text{ Hz}$ (or Stage 7 at $375\text{ Hz}$ / $187.5\text{ Hz}$ for $20\text{–}63\text{ Hz}$ as implemented in `octave_analyzer` for optimal pole conditioning!)
- **Anti-Aliasing**: Each $\div 2$ stage runs a continuous elliptic/Butterworth half-band low-pass filter with $> 75\text{–}80\text{ dB}$ stopband attenuation above $0.45 f_{s,\text{new}}$ prior to dropping alternate samples.
- **Bandpass Topology**: 6th-order (3 cascaded SOS) Butterworth bandpass per band, persistent continuous state across all 512-sample blocks, double-precision squared-pressure accumulators.

## 5. On-Device Parametric SOS EQ (Mode C Calibration)
When Mode C frequency-response equalization is enabled:
- **Structure**: 4 to 8 cascaded Audio EQ Cookbook peaking/shelving SOS biquads.
- **Stability & Safety Bounds**:
  - Gain per band clamped to $[-6.0, +6.0]\text{ dB}$.
  - Quality factor bounded $Q \in [0.5, 6.0]$.
  - Every biquad denominator $1 + a_1 z^{-1} + a_2 z^{-2}$ analytically verified for Schur stability ($|a_2| < 0.990$, $|a_1| < 1 + a_2$, max pole radius $|p| < 0.995$).
  - Optimized exclusively over validated acoustic passband ($63\text{ Hz}$–$8\text{ kHz}$), gated by independent holdout validation before activation.
