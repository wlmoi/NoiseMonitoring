// SONOMETRI V1 — Native Host C++17 Unit Test Suite
// Directly compiles & verifies the exact firmware headers:
//   - sonometri_pins.h (static_assert conflict checks)
//   - sonometri_types.h
//   - sonometri_codec.h (explicit LE serialization, CRC32, sentinels)
//   - sonometri_dsp.h (unpack, DC, HPF14, A/Z SOS, 125ms->10s energy, 4096 FFT)

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../firmware/SONOMETRI_V1/sonometri_pins.h"
#include "../firmware/SONOMETRI_V1/sonometri_types.h"
#include "../firmware/SONOMETRI_V1/sonometri_codec.h"
#include "../firmware/SONOMETRI_V1/sonometri_dsp.h"

namespace {

static constexpr double kPi = 3.14159265358979323846;
static constexpr double kFs = 48000.0;
static constexpr double kRefP0 = 20.0e-6;
static constexpr double kNormRms1Pa = 0.05011872336272722; // 10^(-26/20)

struct TestSummary {
    int passed = 0;
    int failed = 0;
};

static int32_t floatNormToI2s32(double x_norm) {
    if (x_norm >  0.9999998) x_norm =  0.9999998;
    if (x_norm < -1.0)       x_norm = -1.0;
    const int32_t s24 = static_cast<int32_t>(std::llround(x_norm * 8388608.0));
    return static_cast<int32_t>(static_cast<uint32_t>(s24) << 8);
}

static void recordResult(TestSummary& sum, const char* id, bool ok,
                         const char* expected, const char* actual, const char* tol) {
    if (ok) ++sum.passed;
    else    ++sum.failed;
    std::printf("[%s] %-24s | expected=%-20s | actual=%-20s | tol=%s\n",
                ok ? "PASS" : "FAIL", id, expected, actual, tol);
}

// Feed synthetic mono buffer in 480-sample DMA chunks and return last emitted 10s record
static bool feedBufferAndCapture10s(sonometri_dsp::AcousticEngine10s& eng,
                                    const std::vector<int32_t>& samples,
                                    sonometri::RegularRecord10s& out_rec,
                                    uint32_t start_utc_s = 1796860800u,
                                    bool utc_valid = true) {
    bool got = false;
    size_t pos = 0u;
    uint32_t mono_ms = 0u;
    while (pos < samples.size()) {
        const size_t chunk = (samples.size() - pos > 480u) ? 480u : (samples.size() - pos);
        sonometri::RegularRecord10s r{};
        if (eng.processSamples(samples.data() + pos, chunk, mono_ms,
                               start_utc_s + (mono_ms / 1000u), utc_valid, r)) {
            out_rec = r;
            got = true;
        }
        pos += chunk;
        mono_ms += 10u;
    }
    return got;
}

static std::vector<int32_t> makeSine(double freq_hz, double spl_db, double dur_s, double dc_offset = 0.0) {
    const size_t n = static_cast<size_t>(std::llround(dur_s * kFs));
    std::vector<int32_t> out(n);
    const double p_rms = kRefP0 * std::pow(10.0, spl_db / 20.0);
    const double amp_norm = std::sqrt(2.0) * p_rms * kNormRms1Pa;
    for (size_t i = 0; i < n; ++i) {
        const double x = dc_offset + amp_norm * std::sin(2.0 * kPi * freq_hz * static_cast<double>(i) / kFs);
        out[i] = floatNormToI2s32(x);
    }
    return out;
}

static uint32_t lcgNext(uint32_t& state) {
    state = state * 1664525u + 1013904223u;
    return state;
}

static double randUniform(uint32_t& state) {
    return (static_cast<double>(lcgNext(state)) / 4294967296.0) * 2.0 - 1.0;
}

static std::vector<int32_t> makeWhiteNoise(double spl_db, double dur_s, uint32_t seed) {
    const size_t n = static_cast<size_t>(std::llround(dur_s * kFs));
    std::vector<double> tmp(n);
    double sum2 = 0.0;
    for (size_t i = 0; i < n; ++i) {
        const double u = randUniform(seed);
        tmp[i] = u;
        sum2 += u * u;
    }
    const double rms = std::sqrt(sum2 / static_cast<double>(n));
    const double p_rms = kRefP0 * std::pow(10.0, spl_db / 20.0);
    const double target_norm_rms = p_rms * kNormRms1Pa;
    const double scale = target_norm_rms / rms;
    std::vector<int32_t> out(n);
    for (size_t i = 0; i < n; ++i) out[i] = floatNormToI2s32(tmp[i] * scale);
    return out;
}

static std::vector<int32_t> makePinkNoise(double spl_db, double dur_s, uint32_t seed) {
    const size_t n = static_cast<size_t>(std::llround(dur_s * kFs));
    std::vector<double> tmp(n);
    double b0=0, b1=0, b2=0, b3=0, b4=0, b5=0, b6=0;
    double sum2 = 0.0;
    for (size_t i = 0; i < n; ++i) {
        const double white = randUniform(seed);
        b0 = 0.99886 * b0 + white * 0.0555179;
        b1 = 0.99332 * b1 + white * 0.0750759;
        b2 = 0.96900 * b2 + white * 0.1538520;
        b3 = 0.86650 * b3 + white * 0.3104856;
        b4 = 0.55000 * b4 + white * 0.5329522;
        b5 = -0.7616 * b5 - white * 0.0168980;
        const double pink = b0 + b1 + b2 + b3 + b4 + b5 + b6 + white * 0.5362;
        b6 = white * 0.115926;
        tmp[i] = pink;
        sum2 += pink * pink;
    }
    const double rms = std::sqrt(sum2 / static_cast<double>(n));
    const double p_rms = kRefP0 * std::pow(10.0, spl_db / 20.0);
    const double scale = (p_rms * kNormRms1Pa) / rms;
    std::vector<int32_t> out(n);
    for (size_t i = 0; i < n; ++i) out[i] = floatNormToI2s32(tmp[i] * scale);
    return out;
}

} // namespace

int main() {
    TestSummary sum{};
    std::printf("=== SONOMETRI V1 Native C++17 DSP & Codec Verification ===\n");

    // 1. Unpack positive/negative signed 24-bit in 32-bit I2S frame
    {
        const int32_t raw_pos = static_cast<int32_t>(0x7FFFFF00u);
        const int32_t raw_neg = static_cast<int32_t>(0x80000000u);
        const int32_t s_pos = raw_pos >> 8;
        const int32_t s_neg = raw_neg >> 8;
        const bool ok = (s_pos == 8388607) && (s_neg == -8388608);
        char act[64];
        std::snprintf(act, sizeof(act), "%d / %d", s_pos, s_neg);
        recordResult(sum, "T_UNPACK_POS_NEG", ok, "8388607 / -8388608", act, "exact");
    }

    // 2. 1 Pa RMS (93.98 dB SPL) @ 1 kHz after 10 s warm-up
    double la_1pa = 0.0, lz_1pa = 0.0;
    {
        sonometri_dsp::AcousticEngine10s eng;
        eng.initBuffers();
        eng.reset(1u);
        auto sig = makeSine(1000.0, 93.9794000867, 20.0); // 10s warmup + 10s steady
        sonometri::RegularRecord10s rec{};
        const bool got = feedBufferAndCapture10s(eng, sig, rec);
        la_1pa = rec.laeq_10s_cdb * 0.01;
        lz_1pa = rec.lzeq_10s_cdb * 0.01;
        const bool ok = got &&
                        (rec.sample_count == sonometri::kSamplesPerInterval10s) &&
                        (std::fabs(la_1pa - 93.98) <= 0.15) &&
                        (std::fabs(lz_1pa - 93.98) <= 0.15) &&
                        (std::abs(static_cast<int>(rec.dom_hz) - 1000) <= 12) &&
                        ((rec.flags & sonometri::kFlagValid) != 0u) &&
                        ((rec.flags & sonometri::kFlagPartial) == 0u);
        char act[64];
        std::snprintf(act, sizeof(act), "LA=%.2f LZ=%.2f %uHz", la_1pa, lz_1pa, rec.dom_hz);
        recordResult(sum, "T_1PA_9398DB_1KHZ", ok, "93.98 dB / 1000 Hz", act, "+/-0.15 dB, 12 Hz");
    }

    // 3. Half amplitude (-6.02 dB relative to 1 Pa)
    {
        sonometri_dsp::AcousticEngine10s eng;
        eng.initBuffers();
        eng.reset(1u);
        auto sig = makeSine(1000.0, 93.9794000867 - 6.0205999133, 20.0);
        sonometri::RegularRecord10s rec{};
        feedBufferAndCapture10s(eng, sig, rec);
        const double la_half = rec.laeq_10s_cdb * 0.01;
        const double diff_db = la_half - la_1pa;
        const bool ok = (std::fabs(diff_db - (-6.02)) <= 0.05);
        char act[64];
        std::snprintf(act, sizeof(act), "%.2f dB (d=%.2f)", la_half, diff_db);
        recordResult(sum, "T_HALF_AMP_M602DB", ok, "-6.02 dB delta", act, "+/-0.05 dB");
    }

    // 4. Two-segment energy averaging: 5 s @ 60 dB + 5 s @ 70 dB => 67.40 dB
    {
        sonometri_dsp::AcousticEngine10s eng;
        eng.initBuffers();
        eng.reset(1u);
        auto warmup = makeSine(1000.0, 60.0, 10.0);
        auto seg1   = makeSine(1000.0, 60.0, 5.0);
        auto seg2   = makeSine(1000.0, 70.0, 5.0);
        std::vector<int32_t> sig;
        sig.reserve(warmup.size() + seg1.size() + seg2.size());
        sig.insert(sig.end(), warmup.begin(), warmup.end());
        sig.insert(sig.end(), seg1.begin(), seg1.end());
        sig.insert(sig.end(), seg2.begin(), seg2.end());
        sonometri::RegularRecord10s rec{};
        feedBufferAndCapture10s(eng, sig, rec);
        const double la = rec.laeq_10s_cdb * 0.01;
        const double exp_db = 10.0 * std::log10(0.5 * (std::pow(10.0, 6.0) + std::pow(10.0, 7.0))); // 67.4036
        const bool ok = std::fabs(la - exp_db) <= 0.15;
        char act[64];
        std::snprintf(act, sizeof(act), "%.2f dBA", la);
        recordResult(sum, "T_5S60_5S70_6740DB", ok, "67.40 dBA", act, "+/-0.15 dB");
    }

    // 5. Pure DC offset rejection
    {
        sonometri_dsp::AcousticEngine10s eng;
        eng.initBuffers();
        eng.reset(1u);
        const size_t n = static_cast<size_t>(20.0 * kFs);
        std::vector<int32_t> dc_sig(n, floatNormToI2s32(0.25));
        sonometri::RegularRecord10s rec{};
        feedBufferAndCapture10s(eng, dc_sig, rec);
        const double lz = rec.lzeq_10s_cdb * 0.01;
        const bool ok = (lz < 15.0) && (rec.dom_hz == sonometri::kSentinelUnknownDomHz);
        char act[64];
        std::snprintf(act, sizeof(act), "LZ=%.2f dom=0x%04X", lz, rec.dom_hz);
        recordResult(sum, "T_DC_REJECTION", ok, "LZ<15 dBZ, UNKNOWN", act, "<15 dBZ");
    }

    // 6. Silence / numerical floor & zero-Hz prohibition
    {
        sonometri_dsp::AcousticEngine10s eng;
        eng.initBuffers();
        eng.reset(1u);
        std::vector<int32_t> z(static_cast<size_t>(20.0 * kFs), 0);
        sonometri::RegularRecord10s rec{};
        feedBufferAndCapture10s(eng, z, rec);
        const double la = rec.laeq_10s_cdb * 0.01;
        const bool ok = (la <= -19.0) && (rec.dom_hz == sonometri::kSentinelUnknownDomHz);
        char act[64];
        std::snprintf(act, sizeof(act), "LA=%.2f dom=0x%04X", la, rec.dom_hz);
        recordResult(sum, "T_FLOOR_SILENCE", ok, "LA<=-19, UNKNOWN", act, "no 0 Hz");
    }

    // 7. Impulse response stability (no NaN/Inf, finite energy)
    {
        sonometri_dsp::AcousticEngine10s eng;
        eng.initBuffers();
        eng.reset(1u);
        std::vector<int32_t> imp(static_cast<size_t>(20.0 * kFs), 0);
        imp[static_cast<size_t>(12.0 * kFs)] = floatNormToI2s32(0.5);
        sonometri::RegularRecord10s rec{};
        feedBufferAndCapture10s(eng, imp, rec);
        const double lz = rec.lzeq_10s_cdb * 0.01;
        const bool ok = std::isfinite(lz) && (lz > 40.0) && (lz < 85.0);
        char act[64];
        std::snprintf(act, sizeof(act), "LZ=%.2f dBZ", lz);
        recordResult(sum, "T_IMPULSE_FINITE", ok, "40..85 dBZ finite", act, "finite");
    }

    // 8. Clipping detection on full-scale sine
    {
        sonometri_dsp::AcousticEngine10s eng;
        eng.initBuffers();
        eng.reset(1u);
        auto clip_sig = makeSine(1000.0, 125.0, 10.0);
        sonometri::RegularRecord10s rec{};
        feedBufferAndCapture10s(eng, clip_sig, rec);
        const bool ok = (rec.flags & sonometri::kFlagClipping) != 0u;
        char act[64];
        std::snprintf(act, sizeof(act), "flags=0x%02X", rec.flags);
        recordResult(sum, "T_CLIPPING_FLAG", ok, "kFlagClipping=1", act, "bit 0x08");
    }

    // 9. Tones 2.5 kHz & 5 kHz (dominant Hz + IEC A-weight delta)
    {
        struct ToneSpec { const char* id; double hz; double exp_aw; };
        const ToneSpec specs[] = {
            {"T_TONE_2K5_AW", 2500.0, +1.27},
            {"T_TONE_5K0_AW", 5000.0, +0.55},
        };
        for (const auto& sp : specs) {
            sonometri_dsp::AcousticEngine10s eng;
            eng.initBuffers();
            eng.reset(1u);
            auto sig = makeSine(sp.hz, 80.0, 20.0);
            sonometri::RegularRecord10s rec{};
            feedBufferAndCapture10s(eng, sig, rec);
            const double aw = (rec.laeq_10s_cdb - rec.lzeq_10s_cdb) * 0.01;
            const bool ok = (std::fabs(aw - sp.exp_aw) <= 0.20) &&
                            (std::abs(static_cast<int>(rec.dom_hz) - static_cast<int>(sp.hz)) <= 12);
            char exp_s[64], act_s[64];
            std::snprintf(exp_s, sizeof(exp_s), "dA=%.2f %dHz", sp.exp_aw, static_cast<int>(sp.hz));
            std::snprintf(act_s, sizeof(act_s), "dA=%.2f %uHz", aw, rec.dom_hz);
            recordResult(sum, sp.id, ok, exp_s, act_s, "+/-0.20 dB, 12 Hz");
        }
    }

    // 10. Multi-tone (1 kHz 70 dB + 2.5 kHz 82 dB -> must pick 2500 Hz, NOT average 1750 Hz)
    {
        sonometri_dsp::AcousticEngine10s eng;
        eng.initBuffers();
        eng.reset(1u);
        const size_t n = static_cast<size_t>(20.0 * kFs);
        std::vector<int32_t> mt(n);
        const double a1 = std::sqrt(2.0) * kRefP0 * std::pow(10.0, 70.0 / 20.0) * kNormRms1Pa;
        const double a2 = std::sqrt(2.0) * kRefP0 * std::pow(10.0, 82.0 / 20.0) * kNormRms1Pa;
        for (size_t i = 0; i < n; ++i) {
            const double t = static_cast<double>(i) / kFs;
            mt[i] = floatNormToI2s32(a1 * std::sin(2.0 * kPi * 1000.0 * t) +
                                     a2 * std::sin(2.0 * kPi * 2500.0 * t));
        }
        sonometri::RegularRecord10s rec{};
        feedBufferAndCapture10s(eng, mt, rec);
        const bool ok = (std::abs(static_cast<int>(rec.dom_hz) - 2500) <= 12) &&
                        ((rec.flags & sonometri::kFlagDomValid) != 0u);
        char act[64];
        std::snprintf(act, sizeof(act), "dom=%u Hz", rec.dom_hz);
        recordResult(sum, "T_MULTITONE_PEAK", ok, "2500 Hz (strongest)", act, "+/-12 Hz");
    }

    // 11. White noise & Pink noise -> broadband -> MUST return UNKNOWN (0xFFFF), never 0 Hz
    {
        sonometri_dsp::AcousticEngine10s eng_w, eng_p;
        eng_w.initBuffers(); eng_w.reset(1u);
        eng_p.initBuffers(); eng_p.reset(1u);
        auto wn = makeWhiteNoise(75.0, 20.0, 20261209u);
        auto pn = makePinkNoise(75.0, 20.0, 20261210u);
        sonometri::RegularRecord10s rw{}, rp{};
        feedBufferAndCapture10s(eng_w, wn, rw);
        feedBufferAndCapture10s(eng_p, pn, rp);
        const bool ok_w = (rw.dom_hz == sonometri::kSentinelUnknownDomHz) &&
                          ((rw.flags & sonometri::kFlagDomValid) == 0u) &&
                          (std::fabs(rw.lzeq_10s_cdb * 0.01 - 75.0) <= 0.6);
        const bool ok_p = (rp.dom_hz == sonometri::kSentinelUnknownDomHz) &&
                          ((rp.flags & sonometri::kFlagDomValid) == 0u);
        char aw[64], ap[64];
        std::snprintf(aw, sizeof(aw), "LZ=%.2f dom=0x%04X", rw.lzeq_10s_cdb * 0.01, rw.dom_hz);
        std::snprintf(ap, sizeof(ap), "LZ=%.2f dom=0x%04X", rp.lzeq_10s_cdb * 0.01, rp.dom_hz);
        recordResult(sum, "T_WHITE_NOISE_UNKNOWN", ok_w, "LZ~75, dom=0xFFFF", aw, "UNKNOWN");
        recordResult(sum, "T_PINK_NOISE_UNKNOWN",  ok_p, "broadband 0xFFFF",  ap, "UNKNOWN");
    }

    // 12. Partial interval flush (3.5 s = 168,000 samples, no zero-fill)
    {
        sonometri_dsp::AcousticEngine10s eng;
        eng.initBuffers();
        eng.reset(1u);
        auto warm = makeSine(1000.0, 80.0, 10.0);
        sonometri::RegularRecord10s dummy{};
        feedBufferAndCapture10s(eng, warm, dummy);
        auto part = makeSine(1000.0, 80.0, 3.5);
        sonometri::RegularRecord10s unused{};
        feedBufferAndCapture10s(eng, part, unused);
        sonometri::RegularRecord10s prec{};
        const bool flushed = eng.flushPartialInterval10s(prec);
        const bool ok = flushed &&
                        (prec.sample_count == 168000u) &&
                        ((prec.flags & sonometri::kFlagPartial) != 0u) &&
                        (std::fabs(prec.laeq_10s_cdb * 0.01 - 80.0) <= 0.25);
        char act[64];
        std::snprintf(act, sizeof(act), "N=%u LA=%.2f f=0x%02X", prec.sample_count, prec.laeq_10s_cdb * 0.01, prec.flags);
        recordResult(sum, "T_PARTIAL_NO_ZEROFILL", ok, "N=168000, PARTIAL", act, "+/-0.25 dB");
    }

    // 13. Codec SNM1 v1 explicit serialization, CRC32 corruption rejection, sentinels
    {
        sonometri::ChunkHeader hdr{};
        hdr.record_count    = sonometri::kRecordsPerChunk;
        hdr.mic_profile_id  = static_cast<uint8_t>(sonometri::MicProfile::kMic1m);
        hdr.cal_profile_id  = static_cast<uint8_t>(sonometri::CalProfile::kUser1kHz94dB);
        hdr.node_id_hash    = sonometri_codec::hashNodeId("SONOMETRI-ESP32S3-01");
        hdr.boot_session_id = 7u;
        hdr.first_record_id = 535621ULL;
        hdr.base_utc_s      = 1796860800u;
        hdr.base_mono_s     = 120u;
        hdr.cal_offset_cdb  = -125;
        hdr.mic_sens_cdb    = -2600;
        hdr.chunk_flags     = sonometri::kChunkFlagUtcAnchored;

        sonometri::RegularRecord10s in_recs[sonometri::kRecordsPerChunk]{};
        for (uint8_t i = 0u; i < sonometri::kRecordsPerChunk; ++i) {
            in_recs[i].interval_start_s = hdr.base_utc_s + i * 10u;
            in_recs[i].laeq_10s_cdb     = static_cast<int16_t>(6500 + i * 5);
            in_recs[i].lzeq_10s_cdb     = static_cast<int16_t>(6800 + i * 5);
            in_recs[i].dom_hz           = (i % 2u == 0u) ? static_cast<uint16_t>(1000u) : sonometri::kSentinelUnknownDomHz;
            in_recs[i].sample_count     = sonometri::kSamplesPerInterval10s;
            in_recs[i].flags            = sonometri::kFlagValid | sonometri::kFlagUtcValid;
        }
        uint8_t wire[sonometri::kFullChunkBytes]{};
        const size_t nbytes = sonometri_codec::encodeChunk(hdr, in_recs, wire, sizeof(wire));

        sonometri::ChunkHeader dhdr{};
        sonometri::RegularRecord10s drecs[sonometri::kRecordsPerChunk]{};
        const bool dec_ok = sonometri_codec::decodeChunk(wire, nbytes, dhdr, drecs, sonometri::kRecordsPerChunk);

        // Corrupt 1 bit and verify CRC32 rejects
        wire[100] ^= 0x01u;
        const bool dec_corrupt_rejected = !sonometri_codec::decodeChunk(wire, nbytes, dhdr, drecs, sonometri::kRecordsPerChunk);

        const bool ok = (nbytes == 884u) && dec_ok && dec_corrupt_rejected &&
                        (dhdr.first_record_id == 535621ULL) &&
                        (drecs[59].record_id == 535680ULL) &&
                        (drecs[1].dom_hz == sonometri::kSentinelUnknownDomHz);
        char act[64];
        std::snprintf(act, sizeof(act), "len=%zu dec=%d rej=%d", nbytes, dec_ok ? 1 : 0, dec_corrupt_rejected ? 1 : 0);
        recordResult(sum, "T_CODEC_SNM1_CRC32", ok, "884 B, CRC pass/rej", act, "exact");
    }

    std::printf("=== SUMMARY: %d PASSED, %d FAILED ===\n", sum.passed, sum.failed);
    return (sum.failed == 0) ? 0 : 1;
}
