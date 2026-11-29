# IEC 61260 Fractional-Octave Filter Bank Review

> **Status**: **IEC 61260-1 Class 1 Digital Design Target (NOT Certified)**  
> **Normative Clause & Tolerance Mask Notice**: Official IEC 61260-1, IEC 61260-2, and IEC 61260-3 tolerance mask tables are not bundled in this repository and are marked `STANDARD_TEXT_REQUIRED`.

## 1. Exact Base-10 Fractional-Octave Frequency Grid
SUARA implements **31 one-third-octave bands** spanning nominal frequencies **$20\text{ Hz}$ to $20\text{ kHz}$** using the **base-10 octave ratio** (matching IEC 61260-1 / ANSI S1.11 base-10 convention and preserving legacy `New_Software/octave_filter.py` center frequencies):

- Exact octave ratio: $G = 10^{3/10} \approx 1.9952623149688795$
- Reference frequency: $f_r = 1000\text{ Hz}$
- Exact center frequency for band index $k \in [-17, +13]$ (31 bands, where $k = 0 \Rightarrow 1000\text{ Hz}$):
  $$f_m(k) = f_r \cdot G^{k/3} = 1000 \cdot 10^{k/10}$$
- Exact band-edge frequencies:
  $$f_1(k) = f_m(k) \cdot G^{-1/6}, \qquad f_2(k) = f_m(k) \cdot G^{+1/6}$$

Note that at $f_s = 48\,000\text{ Hz}$, the highest upper band edge is $f_2(+13) = 19952.62 \times 10^{1/20} \approx 22387.21\text{ Hz} < f_s / 2 = 24000\text{ Hz}$, so all 31 bands fit below the Nyquist frequency without violating digital stability.

## 2. Continuous Multirate Architecture vs Legacy Stateless Design
Legacy `New_Software/main.py` suffered from three critical fractional-octave defects:
1. **Stateless 1-second filter reset**: `signal.sosfilt(sos, sd)` started from zero state every second, causing $-1.5\text{ dB}$ attenuation at $20\text{ Hz}$, $-0.9\text{ dB}$ at $31.5\text{ Hz}$, and $-0.4\text{ dB}$ at $63\text{ Hz}$.
2. **Isolated-window resampling**: `signal.resample_poly()` was applied independently to isolated 1-second chunks, creating boundary ringing and non-continuous phase.
3. **Band-summed broadband Leq**: Broadband $L_{\text{Aeq}}$, $L_{\text{Ceq}}$, and $L_{\text{Zeq}}$ were synthesized by summing the 31 band levels rather than using continuous time-domain broadband weighting filters.

SUARA's ESP32-S3 `octave_analyzer` eliminates all three defects:
- **Shared continuous decimation pyramid**: $48\text{ kHz} \to 24\text{ kHz} \to 12\text{ kHz} \to 6\text{ kHz} \to 3\text{ kHz} \to 1.5\text{ kHz} \to 750\text{ Hz}$, with stateful anti-aliasing low-pass filters persisted across every 512-sample block.
- **Persistent 6th-order (3-SOS) Butterworth bandpass filter states** per band, running continuously with zero inter-block resets.
- **Double-precision energy accumulators** per band supporting 1 s, 60 s, and session $L_{\text{eq}}$ plus peak hold.
- **Diagnostic separation**: The band-summed total is computed strictly as a diagnostic cross-check (`band_sum_diagnostic_db`) and NEVER replaces the primary broadband $L_{\text{Zeq}}/L_{\text{Aeq}}/L_{\text{Ceq}}$.

## 3. Validated vs Extended Band Qualification
Because of the INMP441 microphone's physical acoustic response ($60\text{ Hz}$–$15\text{ kHz}$ at $-3\text{ dB}$, rising self-noise and low-frequency port sensitivity below $63\text{ Hz}$, and breakout diffraction above $8\text{ kHz}$):

| Band Group | Nominal Frequencies | Digital Verification | Acoustic Hardware Qualification |
| :--- | :--- | :--- | :--- |
| **Extended Low** | 20, 25, 31.5, 40, 50 Hz (5 bands) | Verified digitally (Category A) | `FREQUENCY_RANGE_UNVALIDATED` (outside INMP441 flat acoustic passband) |
| **Validated Core Target** | 63 Hz – 8 kHz (22 bands) | Verified digitally (Category A) | Primary acoustic calibration & validation target (Category B) |
| **Extended High** | 10k, 12.5k, 16k, 20k Hz (4 bands) | Verified digitally (Category A) | `FREQUENCY_RANGE_UNVALIDATED` (high-frequency roll-off & diffraction risk) |

Both firmware telemetry (`valid_mask`) and the embedded Web UI visually distinguish the 22 validated-target bands from the 9 extended bands.

## 4. IEC 61260-2 / 61260-3 Verification Requirements
- **Digital verification (implemented)**: Sine-tone sweeps at all 31 exact center frequencies, band-edge $-3\text{ dB}$ attenuation checks, stopband rejection checks, white/pink noise band flatness, and zero-reset continuity verification (`tools/golden_reference/`).
- **Formal mask & periodic verification (`STANDARD_TEXT_REQUIRED`)**: Full relative attenuation masks, effective bandwidth checks, and linear-operating-range tests must be checked against licensed IEC 61260-1/-2/-3 tables prior to formal conformity claims.
