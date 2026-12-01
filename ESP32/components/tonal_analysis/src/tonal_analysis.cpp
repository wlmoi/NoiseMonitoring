#include "tonal_analysis.h"
#include <algorithm>
#include <cmath>

namespace suara {

double TonalAnalyzer::iso1996_band_threshold_db(double fc_hz) {
    if (fc_hz <= 135.0) return 15.0;  // 25..125 Hz
    if (fc_hz <= 450.0) return 8.0;   // 160..400 Hz
    return 5.0;                       // 500..10000 Hz
}

TonalSnapshot TonalAnalyzer::analyze(
    const OctaveSpectrumSnapshot& octave,
    const FftSnapshot&            fft,
    double                        harmonic_ratio
) const {
    TonalSnapshot out{};
    out.valid = octave.valid || fft.valid;
    out.tonal_detected = false;
    out.tonal_band_index = 0;
    out.tonal_frequency_hz = NAN;
    out.prominence_db = 0.0;
    out.harmonic_count = fft.valid ? fft.harmonic_count : 0;
    out.harmonic_ratio = std::isfinite(harmonic_ratio) ? harmonic_ratio : 0.0;

    if (!out.valid) {
        return out;
    }

    // 1. Check 1/3-octave band prominence across 25 Hz (idx 1) .. 10 kHz (idx 27)
    double best_excess = -1.0e9;
    double best_prom = 0.0;
    uint8_t best_band = 0;
    bool oct_tonal = false;

    if (octave.valid) {
        for (size_t b = 1; b <= 27 && b + 1 < kOctaveBandCount; ++b) {
            double lv = octave.leq_1s_z_db[b];
            double lo = octave.leq_1s_z_db[b - 1];
            double hi = octave.leq_1s_z_db[b + 1];
            if (!std::isfinite(lv) || !std::isfinite(lo) || !std::isfinite(hi)) {
                continue;
            }
            double min_margin = std::min(lv - lo, lv - hi);
            double thresh = iso1996_band_threshold_db(coeffs::kOctaveBandRegistry[b].nominal_hz);
            double excess = min_margin - thresh;
            if (min_margin > best_prom) {
                best_prom = min_margin;
            }
            if (excess >= 0.0 && excess > best_excess) {
                best_excess = excess;
                best_band = static_cast<uint8_t>(b);
                oct_tonal = true;
            }
        }
    }

    // 2. Check narrowband FFT peak prominence (>= 12 dB above local floor)
    bool fft_tonal = false;
    double fft_freq = NAN;
    double fft_prom = 0.0;
    if (fft.valid && fft.peak_count > 0) {
        fft_freq = fft.peaks[0].frequency_hz;
        fft_prom = fft.peaks[0].prominence_db;
        if (fft_prom >= 12.0) {
            fft_tonal = true;
        }
    }

    out.tonal_detected = oct_tonal || fft_tonal;
    out.tonal_band_index = best_band;
    out.prominence_db = std::max(best_prom, fft_prom);

    if (fft_tonal && std::isfinite(fft_freq)) {
        out.tonal_frequency_hz = fft_freq;
    } else if (oct_tonal) {
        out.tonal_frequency_hz = coeffs::kOctaveBandRegistry[best_band].exact_fc_hz;
    } else if (fft.valid && fft.peak_count > 0) {
        out.tonal_frequency_hz = fft.peaks[0].frequency_hz;
    }

    return out;
}

} // namespace suara
