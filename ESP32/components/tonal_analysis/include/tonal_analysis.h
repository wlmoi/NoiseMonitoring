#ifndef SUARA_TONAL_ANALYSIS_H
#define SUARA_TONAL_ANALYSIS_H

#include "suara_common_types.h"
#include "octave_coeffs.h"

namespace suara {

// ============================================================================
// Tonal Prominence & Harmonic Content Analyzer
// ============================================================================
// Combines:
//   1. ISO 1996-2 simplified 1/3-octave band prominence criterion
//      (exceeds both adjacent bands by >= 15 dB [25-125 Hz], >= 8 dB [160-400 Hz],
//       or >= 5 dB [500-10000 Hz])
//   2. Narrowband FFT peak prominence & harmonic structure cross-check
// ============================================================================
class TonalAnalyzer {
public:
    TonalAnalyzer() = default;

    TonalSnapshot analyze(
        const OctaveSpectrumSnapshot& octave,
        const FftSnapshot&            fft,
        double                        harmonic_ratio
    ) const;

private:
    static double iso1996_band_threshold_db(double fc_hz);
};

} // namespace suara

#endif // SUARA_TONAL_ANALYSIS_H
