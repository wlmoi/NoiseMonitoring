# Acoustic DSP Theory & Mathematical Reference

## 1. Acoustic Pressure & Digital Full-Scale Normalization
Standard reference sound pressure in air is:
$$p_0 = 20 \times 10^{-6}\text{ Pa} = 20\,\mu\text{Pa}$$

For a signed 24-bit PCM sample $x[n] \in [-2^{23},\, 2^{23}-1]$ extracted by right-shifting a left-justified 32-bit I2S slot (`raw >> 8`, sign-extended into `int32_t`):
- Digital full-scale peak: $\text{FS}_{\text{peak}} = 2^{23} = 8\,388\,608$
- Digital full-scale sine RMS (AES17 / IEC dBFS sine convention):
  $$\text{FS}_{\text{rms}} = \frac{2^{23}}{\sqrt{2}} \approx 5\,931\,641.9901$$
- INMP441 nominal sensitivity: $S_{\text{dBFS}} = -26.0\text{ dBFS}$ at $L_{\text{ref}} = 94.0\text{ dB SPL}$ ($p_{\text{ref}} = 1.0\text{ Pa RMS}$ at $1\text{ kHz}$).
- Expected RMS digital code for $1.0\text{ Pa RMS}$ ($94.0\text{ dB SPL}$):
  $$x_{\text{rms,1Pa}} = \text{FS}_{\text{rms}} \cdot 10^{S_{\text{dBFS}}/20} = \frac{2^{23}}{\sqrt{2}} \cdot 10^{-26/20} \approx 297\,285.91\text{ counts}$$
- Instantaneous acoustic pressure in Pascals (with single scalar calibration gain $g_{\text{cal}}$, default $1.0$ in Mode A):
  $$p[n] = g_{\text{cal}} \cdot \frac{x[n]}{x_{\text{rms,1Pa}}} \quad [\text{Pa}]$$

### Proof of Zero $3.0103\text{ dB}$ Error
Given a pure $1\text{ kHz}$ sine wave with peak amplitude $A_{\text{peak}} = 2^{23} \cdot 10^{-26/20}$ (`-26.0 dBFS` peak):
$$x_{\text{rms}} = \frac{A_{\text{peak}}}{\sqrt{2}} = \frac{2^{23}}{\sqrt{2}} \cdot 10^{-26/20} = x_{\text{rms,1Pa}} \implies p_{\text{rms}} = 1.0\text{ Pa}$$
$$L_p = 20\log_{10}\!\left(\frac{p_{\text{rms}}}{p_0}\right) = 20\log_{10}\!\left(\frac{1.0}{20\times 10^{-6}}\right) = 93.9794\text{ dB SPL} \approx 94.0\text{ dB SPL}$$
(Note: exact $94.000\text{ dB SPL}$ corresponds to $p_{\text{ref}} = p_0 \cdot 10^{94/20} = 1.002374\text{ Pa}$; SUARA uses exact $p_{\text{ref}} = p_0 \cdot 10^{94/20}$ so a $-26.0\text{ dBFS}$ sine reads $94.000\text{ dB SPL}$ with zero rounding discrepancy.)

## 2. Continuous DC Blocker
To eliminate MEMS DC offset without introducing the legacy $0.833\text{ s}$ settling tail:
$$H_{\text{DC}}(z) = \frac{1 - z^{-1}}{1 - r\,z^{-1}}$$
with $r$ chosen for $f_c \approx 5\text{ Hz}$ at $f_s = 48\,000\text{ Hz}$ ($r \approx 0.99935$, attenuation $< 0.03\text{ dB}$ at $20\text{ Hz}$ when combined into the system magnitude response, while settling much faster than $r = 0.999975$). Filter state persists across every block.

## 3. Broadband A-, C-, and Z-Weighting Filters (IEC 61672-1 Analytical Prototypes)
Analog prototype pole frequencies (IEC 61672-1 standard analytical constants):
- $f_1 = 20.598997\text{ Hz}$, $f_2 = 107.65265\text{ Hz}$, $f_3 = 737.86223\text{ Hz}$, $f_4 = 12194.217\text{ Hz}$
- $\omega_k = 2\pi f_k$

Analog transfer functions:
$$H_C(s) = K_C \frac{\omega_4^2\,s^2}{(s + \omega_1)^2 (s + \omega_4)^2}, \qquad H_A(s) = K_A \frac{\omega_4^2\,s^4}{(s + \omega_1)^2 (s + \omega_2)(s + \omega_3)(s + \omega_4)^2}$$
where $K_A, K_C$ normalize $|H(j2\pi \cdot 1000)| = 1$ ($0.000\text{ dB}$ at $1\text{ kHz}$).

Because standard bilinear warping compresses frequencies near Nyquist ($f_4 = 12.194\text{ kHz}$ at $f_s = 48\text{ kHz}$), SUARA's `tools/coefficient_generation/design_filters.py` designs prewarped/matched-Z / optimized cascaded Second-Order Sections (SOS) in Direct Form II Transposed (`double` states or verified high-precision `float`/`double`), verified against the exact analytical magnitude equations:
$$A(f) = 20\log_{10}\!\left(\frac{f_4^2 f^4}{(f^2+f_1^2)\sqrt{(f^2+f_2^2)(f^2+f_3^2)}(f^2+f_4^2)}\right) - A_{1000}$$
$$C(f) = 20\log_{10}\!\left(\frac{f_4^2 f^2}{(f^2+f_1^2)(f^2+f_4^2)}\right) - C_{1000}$$
Z-weighting is flat unity ($0.0\text{ dB}$) across the instrument passband.

## 4. Equivalent Continuous Sound Level ($L_{\text{eq}}$) & Sound Exposure Level ($L_{\text{AE}}$)
Over $N$ valid samples at rate $f_s$ (duration $T = N / f_s$):
$$L_{W\text{eq},T} = 10\log_{10}\!\left(\frac{1}{N}\sum_{n=0}^{N-1} \frac{p_W^2[n]}{p_0^2}\right)$$
where $W \in \{A, C, Z\}$ and $\sum p_W^2[n]$ is accumulated in IEEE-754 **double precision** (`double`) to prevent catastrophic float32 precision loss over 1-hour ($1.728 \times 10^8$ samples) or multi-day sessions.
- If $N = 0$ or $\sum p_W^2[n] = 0$, the output is **`NaN` (`valid = false`)**, never `0.0 dB`.
- Sound Exposure Level (reference duration $T_0 = 1.0\text{ s}$):
  $$L_{\text{AE}} = 10\log_{10}\!\left(\frac{1}{f_s T_0}\sum_{n=0}^{N-1} \frac{p_A^2[n]}{p_0^2}\right) = L_{\text{Aeq},T} + 10\log_{10}\!\left(\frac{T}{T_0}\right)$$

## 5. Exponential Time Weighting (Fast & Slow) & $L_{\text{Cpeak}}$
Exponentially time-weighted mean-square pressure with time constant $\tau \in \{0.125\text{ s (Fast)},\, 1.0\text{ s (Slow)}\}$:
$$\alpha = e^{-1/(f_s \tau)}, \qquad y[n] = \alpha\,y[n-1] + (1 - \alpha)\,p_W^2[n]$$
$$L_{WF/S}[n] = 10\log_{10}\!\left(\frac{y[n]}{p_0^2}\right)$$
Instantaneous C-weighted peak sound level over an interval:
$$L_{\text{Cpeak}} = 20\log_{10}\!\left(\frac{\max_n |p_C[n]|}{p_0}\right)$$
*Note on intersample peaks*: Sample-domain $\max_n |p_C[n]|$ at $48\text{ kHz}$ can underestimate true analog intersample peaks of very high-frequency bursts ($> 10\text{ kHz}$) by up to a few tenths of a dB; this is explicitly documented in firmware telemetry and reports.

## 6. Base-10 One-Third-Octave Multirate Bank (31 Bands)
Center frequencies $f_m(k) = 1000 \cdot 10^{k/10}$ ($k = -17\dots +13$), band edges $f_1 = f_m \cdot 10^{-1/20}$, $f_2 = f_m \cdot 10^{+1/20}$.
Decimation stages halve $f_s$ sequentially ($48\text{k} \to 24\text{k} \to 12\text{k} \to 6\text{k} \to 3\text{k} \to 1.5\text{k} \to 750\text{ Hz}$) with continuous anti-aliasing filters so each octave trio operates at an optimal normalized frequency $f_m / f_{s,\text{stage}}$, guaranteeing numerical pole stability for $20\text{ Hz}$ while maintaining low CPU cost on Core 1.

## 7. Calibrated Hann-Windowed FFT & PSD Scaling
For an $N$-point FFT ($N = 4096$ default at $f_s = 48\,000\text{ Hz}$, $\Delta f = 11.71875\text{ Hz}$) using the Hann window $w[n] = 0.5\left(1 - \cos\!\left(\frac{2\pi n}{N}\right)\right)$:
- Window sum: $S_1 = \sum_{n=0}^{N-1} w[n] = N/2$ (Coherent Gain $\text{CG} = S_1 / N = 0.5$)
- Squared window sum: $S_2 = \sum_{n=0}^{N-1} w^2[n] = \frac{3}{8}N$
- Equivalent Noise Bandwidth: $\text{ENBW} = f_s \frac{S_2}{S_1^2} = 1.5\,\Delta f$
- One-sided RMS amplitude spectrum for interior bins $1 \le k < N/2$:
  $$P_{\text{rms}}[k] = \frac{\sqrt{2}\,|X[k]|}{S_1}, \qquad L_{\text{SPL}}[k] = 20\log_{10}\!\left(\frac{P_{\text{rms}}[k]}{p_0}\right)$$
- One-sided Power Spectral Density (PSD, $\text{Pa}^2/\text{Hz}$):
  $$\text{PSD}[k] = \frac{2\,|X[k]|^2}{f_s S_2}, \qquad L_{\text{PSD}}[k] = 10\log_{10}\!\left(\frac{\text{PSD}[k]}{p_0^2}\right) \quad [\text{dB re } (20\,\mu\text{Pa})^2/\text{Hz}]$$
- Parabolic peak interpolation around local bin maximum $k$ (in dB domain):
  $$\delta = \frac{1}{2}\frac{L[k-1] - L[k+1]}{L[k-1] - 2L[k] + L[k+1]}, \qquad \hat{f} = (k + \delta)\,\Delta f$$

## 8. Statistical Exceedance Percentiles & Composite Indicators
- **Percentiles ($L_{\text{A10}}, L_{\text{A50}}, L_{\text{A90}}, L_{\text{A95}}$)**: Computed from a bounded $0.1\text{ dB}$ histogram ($0.0\text{–}140.0\text{ dB}$, $1401$ `uint32_t` bins $= 5.6\text{ KiB}$) of $L_{\text{AF}}$ (or $1\text{ s}$ $L_{\text{Aeq}}$) samples. $L_{N}$ is the level exceeded for $N\%$ of the observation period.
- **Day-Evening-Night ($L_{\text{den}}$)**:
  $$L_{\text{den}} = 10\log_{10}\!\left[\frac{1}{24}\left(12\cdot 10^{L_{\text{day}}/10} + 4\cdot 10^{(L_{\text{evening}}+5)/10} + 8\cdot 10^{(L_{\text{night}}+10)/10}\right)\right]$$
  with explicit coverage qualification for each period.
- **Low-Frequency Indicator**: $\Delta_{C-A} = L_{\text{Ceq}} - L_{\text{Aeq}}$. Values $> 10\text{–}15\text{ dB}$ indicate substantial low-frequency energy content.
