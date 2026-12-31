#pragma once

#include <math.h>
#include <stddef.h>
#include <stdint.h>

// Two-layer acoustic calibration and toggleable Order-5 HPF configuration
// Reference dataset: Class 1 SLM (Pengukuran 1..7.xlsx) vs ESP32-S3 PoC V7

namespace suara_cal {

static constexpr size_t kNumBands31 = 31u;

// Toggle HPF Order-5 (Butterworth fc = 14.0 Hz @ 48 kHz): true = aktif, false = nonaktif (bypass)
static constexpr bool kEnableHpfOrder5 = false;

// Layer 1: Kalibrasi global terhadap Noise Floor (SLM Kelas 1 dikurangi ESP32-S3)
static constexpr float Layer1po = -25.58f;

// Layer 2: Penyesuaian per pita 1/3 oktaf dari 20 Hz sampai 20 kHz (satuan dB)
// Pita rendah (20..50 Hz) dan 100/160 Hz/20 kHz disesuaikan terhadap lantai derau nyata ESP32-S3 vs SLM Kelas 1
static constexpr float Layer2_20Hz    = -16.00f;
static constexpr float Layer2_25Hz    =  -6.50f;
static constexpr float Layer2_31p5Hz  =  +0.50f;
static constexpr float Layer2_40Hz    =  -2.50f;
static constexpr float Layer2_50Hz    =  -0.50f;
static constexpr float Layer2_63Hz    =  +1.00f;
static constexpr float Layer2_80Hz    =  +0.80f;
static constexpr float Layer2_100Hz   =  -3.00f;
static constexpr float Layer2_125Hz   =  +0.50f;
static constexpr float Layer2_160Hz   =  -5.00f;
static constexpr float Layer2_200Hz   =  +0.60f;
static constexpr float Layer2_250Hz   =  +0.80f;
static constexpr float Layer2_315Hz   =  +0.20f;
static constexpr float Layer2_400Hz   =  -0.50f;
static constexpr float Layer2_500Hz   =  -1.20f;
static constexpr float Layer2_630Hz   =  -0.80f;
static constexpr float Layer2_800Hz   =  -0.40f;
static constexpr float Layer2_1000Hz  =   0.00f;
static constexpr float Layer2_1250Hz  =  -0.20f;
static constexpr float Layer2_1600Hz  =  -0.40f;
static constexpr float Layer2_2000Hz  =  -0.60f;
static constexpr float Layer2_2500Hz  =  -0.80f;
static constexpr float Layer2_3150Hz  =  -1.00f;
static constexpr float Layer2_4000Hz  =  -1.25f;
static constexpr float Layer2_5000Hz  =  -1.50f;
static constexpr float Layer2_6300Hz  =  -2.20f;
static constexpr float Layer2_8000Hz  =  -3.40f;
static constexpr float Layer2_10000Hz =  -4.80f;
static constexpr float Layer2_12500Hz =  -6.00f;
static constexpr float Layer2_16000Hz =  -5.20f;
static constexpr float Layer2_20000Hz =  -6.00f;

// Array urut 31 pita (indeks 0 = 20 Hz sampai indeks 30 = 20000 Hz)
static constexpr float kLayer2BandDb[kNumBands31] = {
    Layer2_20Hz,    Layer2_25Hz,    Layer2_31p5Hz,  Layer2_40Hz,    Layer2_50Hz,
    Layer2_63Hz,    Layer2_80Hz,    Layer2_100Hz,   Layer2_125Hz,   Layer2_160Hz,
    Layer2_200Hz,   Layer2_250Hz,   Layer2_315Hz,   Layer2_400Hz,   Layer2_500Hz,
    Layer2_630Hz,   Layer2_800Hz,   Layer2_1000Hz,  Layer2_1250Hz,  Layer2_1600Hz,
    Layer2_2000Hz,  Layer2_2500Hz,  Layer2_3150Hz,  Layer2_4000Hz,  Layer2_5000Hz,
    Layer2_6300Hz,  Layer2_8000Hz,  Layer2_10000Hz, Layer2_12500Hz, Layer2_16000Hz,
    Layer2_20000Hz
};

// Pembobotan A standar IEC 61672-1 pada 31 frekuensi tengah 1/3 oktaf (dB)
static constexpr float kIecAWeightBandDb[kNumBands31] = {
    -50.5f, -44.7f, -39.4f, -34.6f, -30.2f,
    -26.2f, -22.5f, -19.1f, -16.1f, -13.4f,
    -10.9f,  -8.6f,  -6.6f,  -4.8f,  -3.2f,
     -1.9f,  -0.8f,   0.0f,  +0.6f,  +1.0f,
     +1.2f,  +1.3f,  +1.2f,  +1.0f,  +0.5f,
     -0.1f,  -1.1f,  -2.5f,  -4.3f,  -6.6f,
     -9.3f
};

// Keyword fungsi: kalibrasi satu pita dengan Layer1po dan Layer2_<freq>
inline float calApplySingleBand(size_t band_idx, float raw_band_db, float user_offset_db = 0.0f) {
    if (band_idx >= kNumBands31) return raw_band_db;
    return raw_band_db + Layer1po + kLayer2BandDb[band_idx] + user_offset_db;
}

// Keyword fungsi: kalibrasi seluruh 31 pita (Layer 1 + Layer 2)
inline void calApplyAllBands(float band_db[kNumBands31], float user_offset_db = 0.0f) {
    for (size_t i = 0u; i < kNumBands31; ++i) {
        band_db[i] = calApplySingleBand(i, band_db[i], user_offset_db);
    }
}

// Keyword fungsi: hitung LAeq dan LZeq dari 31 pita terkalibrasi (mengikuti rumus SLM IEC 61672-1)
inline void calSynthesizeLeqAAndZ(const float cal_band_db[kNumBands31],
                                  float& out_laeq_db,
                                  float& out_lzeq_db) {
    double sum_a = 0.0;
    double sum_z = 0.0;
    for (size_t i = 0u; i < kNumBands31; ++i) {
        const double lz = static_cast<double>(cal_band_db[i]);
        const double la = lz + static_cast<double>(kIecAWeightBandDb[i]);
        sum_z += pow(10.0, lz / 10.0);
        sum_a += pow(10.0, la / 10.0);
    }
    out_lzeq_db = static_cast<float>(10.0 * log10(sum_z + 1.0e-12));
    out_laeq_db = static_cast<float>(10.0 * log10(sum_a + 1.0e-12));
}

} // namespace suara_cal
