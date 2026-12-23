#pragma once
// Filter coefficients for Base-2 1/3-octave filter bank (fs = 48 kHz)
// Pre-conditioning: toggleable Butterworth HPF Order-5 (fc = 14.0 Hz, 3 SOS)

#include <stdint.h>

namespace oct31 {

struct BiquadCoeffs {
    float b0, b1, b2, a1, a2;
};

struct BiquadCoeffsD {
    double b0, b1, b2, a1, a2;
};

static constexpr uint32_t kSampleRateHz  = 48000u;
static constexpr uint8_t  kNumOctaves    = 10u;
static constexpr uint8_t  kBandsPerOct   = 3u;
static constexpr uint8_t  kNumBands      = 31u; // 31 bands: 20 Hz .. 20 kHz
static constexpr uint8_t  kHpfOrder5Sec  = 3u;  // 5th-order Butterworth HPF (3 SOS)
static constexpr uint8_t  kBpSections    = 3u;  // 6th-order Elliptic bandpass (3 SOS)
static constexpr uint8_t  kLpfSections   = 4u;  // 8th-order Elliptic anti-aliasing LPF (4 SOS)
static constexpr uint8_t  kAWeightSec    = 4u;  // IEC 61672-1 A-weighting (4 SOS @ 48 kHz)

static constexpr float kBandCenterHz[kNumBands] = {
    19.6863f, 24.8031f, 31.2500f, 39.3725f, 49.6063f, 62.5000f,
    78.7451f, 99.2126f, 125.0000f, 157.4901f, 198.4251f, 250.0000f,
    314.9803f, 396.8503f, 500.0000f, 629.9605f, 793.7005f, 1000.0000f,
    1259.9210f, 1587.4011f, 2000.0000f, 2519.8421f, 3174.8021f, 4000.0000f,
    5039.6842f, 6349.6042f, 8000.0000f, 10079.3684f, 12699.2084f, 16000.0000f, 20158.7368f
};

// Pre-conditioning HPF Butterworth Order-5 (fc = 14.0 Hz @ 48 kHz, 3 SOS, float32)
static constexpr BiquadCoeffs kHpfOrder5Sos[kHpfOrder5Sec] = {
    { +9.970391892e-01f, -9.970391892e-01f, +0.000000000e+00f, -9.981690814e-01f, +0.000000000e+00f },
    { +1.000000000e+00f, -2.000000000e+00f, +1.000000000e+00f, -1.997035836e+00f, +9.970391892e-01f },
    { +1.000000000e+00f, -2.000000000e+00f, +1.000000000e+00f, -1.998864679e+00f, +9.988680352e-01f },
};

// Pre-conditioning HPF Butterworth Order-5 (fc = 14.0 Hz @ 48 kHz, 3 SOS, 64-bit double precision)
static constexpr BiquadCoeffsD kHpfOrder5SosD[kHpfOrder5Sec] = {
    { +9.970391892047e-01, -9.970391892047e-01, +0.000000000000e+00, -9.981690814397e-01, +0.000000000000e+00 },
    { +1.000000000000e+00, -2.000000000000e+00, +1.000000000000e+00, -1.997035835770e+00, +9.970391892047e-01 },
    { +1.000000000000e+00, -2.000000000000e+00, +1.000000000000e+00, -1.998864678724e+00, +9.988680352296e-01 },
};

// Anti-aliasing LPF for Decimation /2 (Elliptic Order-8, fp = 9.4 kHz, rp = 0.02 dB, rs = 85 dB)
static constexpr BiquadCoeffs kDecimLpfSos[kLpfSections] = {
    { +1.533900084e-01f, +2.843807311e-01f, +1.533900084e-01f, -9.257821069e-01f, +2.531891787e-01f },
    { +3.308378471e-01f, +3.666059581e-01f, +3.308378471e-01f, -7.778072148e-01f, +4.376449358e-01f },
    { +4.065538748e-01f, +2.123732901e-01f, +4.065538748e-01f, -6.144415295e-01f, +6.758779255e-01f },
    { +2.195100700e-01f, +5.834151612e-02f, +2.195100700e-01f, -5.379216313e-01f, +8.931061815e-01f },
};

// Shared Top-Octave (m = 0 @ 48 kHz) 1/3-Octave Bandpass Filters
static constexpr BiquadCoeffs kBandpassSos[kBandsPerOct][kBpSections] = {
    { // j = 0 (fc0 = 10079.3684 Hz)
        { +1.953774844e-01f, +0.000000000e+00f, -1.953774844e-01f, -4.110071671e-01f, +7.359254952e-01f },
        { +1.007679634e-01f, +1.894696001e-01f, +1.007679634e-01f, -1.867872022e-01f, +8.570599824e-01f },
        { +1.507014066e-01f, -2.944005808e-01f, +1.507014066e-01f, -6.795212479e-01f, +8.655863837e-01f },
    },
    { // j = 1 (fc0 = 12699.2084 Hz)
        { +2.336469809e-01f, +0.000000000e+00f, -2.336469809e-01f, +1.833320281e-01f, +6.772747040e-01f },
        { +1.478382230e-01f, -2.669726853e-01f, +1.478382230e-01f, -1.168902235e-01f, +8.273562926e-01f },
        { +1.748248173e-01f, +3.273822624e-01f, +1.748248173e-01f, +5.062866500e-01f, +8.331988189e-01f },
    },
    { // j = 2 (fc0 = 16000.0000 Hz)
        { +1.745782224e-01f, -2.949568828e-01f, +1.745782224e-01f, +8.620501841e-01f, +6.292692671e-01f },
        { +1.725314918e-01f, +0.000000000e+00f, -1.725314918e-01f, +5.744435988e-01f, +7.828454559e-01f },
        { +3.291690034e-01f, +6.479138636e-01f, +3.291690034e-01f, +1.258014233e+00f, +8.291528829e-01f },
    },
};

// Band 31 (index 30, fc = 20158.7368 Hz nominal 20 kHz @ 48 kHz, 6th-order Butterworth)
static constexpr BiquadCoeffs kBand20kSos[kBpSections] = {
    { +4.896599799e-02f, -9.793199599e-02f, +4.896599799e-02f, +1.410281181e+00f, +5.204541087e-01f },
    { +3.302720785e-01f, +0.000000000e+00f, -3.302720785e-01f, +1.187649369e+00f, +6.284460425e-01f },
    { +1.042390347e+00f, +2.084780693e+00f, +1.042390347e+00f, +1.848134041e+00f, +8.818091154e-01f },
};

// IEC 61672-1:2013 A-weighting IIR (4 SOS @ 48 kHz, max digital error 0.0064 dB)
static constexpr BiquadCoeffs kAWeightSos[kAWeightSec] = {
    { +5.913312743e-01f, -1.182662549e+00f, +5.913312743e-01f, -1.893870495e+00f, +8.951597691e-01f },
    { +1.000000000e+00f, -2.000000000e+00f, +1.000000000e+00f, -1.994614456e+00f, +9.946217070e-01f },
    { +1.000000000e+00f, +6.520365440e-01f, +6.062256460e-02f, -3.605833046e-01f, +2.728878163e-02f },
    { +1.000000000e+00f, +1.158018965e-01f, +0.000000000e+00f, +4.258808623e-01f, +0.000000000e+00f },
};

} // namespace oct31
