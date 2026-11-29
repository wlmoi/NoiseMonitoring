// Independent Native Host C++17 Verification Suite for SUARA Acoustic DSP & Metrology
// Links ACTUAL firmware sources from ESP32/components/ (zero mocks of DSP math).

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "acoustic_engine.h"

using namespace suara;

namespace {

static constexpr double kPi = 3.14159265358979323846;
static constexpr double kP0 = 20.0e-6;
static constexpr double kFs = 48000.0;
static constexpr double kG10 = 1.9952623149688795; // 10^(3/10)

int g_pass = 0;
int g_fail = 0;
std::vector<std::string> g_results;

void check(bool cond, const std::string& name, const std::string& detail) {
    if (cond) {
        ++g_pass;
        g_results.push_back("[PASS] " + name + " | " + detail);
        std::cout << "[PASS] " << name << " | " << detail << "\n";
    } else {
        ++g_fail;
        g_results.push_back("[FAIL] " + name + " | " + detail);
        std::cerr << "[FAIL] " << name << " | " << detail << "\n";
    }
}

// Independent IEC 61672-1 analytical A/C formulas (duplicated independently from verifier)
double ref_a_weight_db(double f) {
    constexpr double f1 = 20.598997, f2 = 107.65265, f3 = 737.86223, f4 = 12194.217;
    auto ra = [&](double x) {
        double x2 = x * x;
        return (f4 * f4 * x2 * x2) /
               ((x2 + f1 * f1) * std::sqrt((x2 + f2 * f2) * (x2 + f3 * f3)) * (x2 + f4 * f4));
    };
    return 20.0 * std::log10(ra(f) / ra(1000.0));
}

double ref_c_weight_db(double f) {
    constexpr double f1 = 20.598997, f4 = 12194.217;
    auto rc = [&](double x) {
        double x2 = x * x;
        return (f4 * f4 * x2) / ((x2 + f1 * f1) * (x2 + f4 * f4));
    };
    return 20.0 * std::log10(rc(f) / rc(1000.0));
}

// Generate signed 24-bit PCM sine wave for exact RMS SPL given mic sensitivity (dBFS @ 94 dB SPL)
std::vector<int32_t> gen_sine_pcm24(double spl_db, double freq_hz, size_t n_samples,
                                    double sens_dbfs_at_94 = -26.0, double phase0 = 0.0) {
    double p_rms = kP0 * std::pow(10.0, spl_db / 20.0);
    double p_94  = kP0 * std::pow(10.0, 94.0 / 20.0);
    double peak_norm = std::pow(10.0, sens_dbfs_at_94 / 20.0) * (p_rms / p_94);
    double peak_counts = peak_norm * kPcm24FullScalePeak;
    std::vector<int32_t> out(n_samples);
    for (size_t i = 0; i < n_samples; ++i) {
        double v = peak_counts * std::sin(2.0 * kPi * freq_hz * static_cast<double>(i) / kFs + phase0);
        long long iv = std::llround(v);
        if (iv > 8388607LL) iv = 8388607LL;
        if (iv < -8388608LL) iv = -8388608LL;
        out[i] = static_cast<int32_t>(iv);
    }
    return out;
}

void feed_blocks(AcousticEngine& eng, const std::vector<int32_t>& pcm,
                 uint64_t& seq, uint64_t& ts_us, uint64_t dropped = 0, uint64_t overruns = 0) {
    for (size_t off = 0; off < pcm.size(); off += kBlockSizeSamples) {
        size_t n = std::min(kBlockSizeSamples, pcm.size() - off);
        AudioBlockMeta meta{};
        meta.sequence_number = ++seq;
        meta.timestamp_us = ts_us;
        meta.sample_rate_hz = kSampleRateHz;
        meta.sample_count = n;
        meta.dropped_samples_total = dropped;
        meta.dma_overruns_total = overruns;
        meta.gap_before_block = false;
        meta.time_synchronized = true;
        meta.self_test_mode = false;
        eng.process_block(pcm.data() + off, meta, 1700000000000ULL + ts_us / 1000ULL, 12);
        ts_us += static_cast<uint64_t>(std::llround(1e6 * static_cast<double>(n) / kFs));
    }
}

} // namespace

int main(int argc, char** argv) {
    std::string evidence_dir = (argc > 1) ? argv[1] : "ESP32/evidence";
    std::cout << "=== SUARA Native C++17 Acoustic DSP & Metrology Verification ===\n";

    // ------------------------------------------------------------------------
    // TEST 1: PCM24 Sign Extension & Peak/RMS Sensitivity Conversion (no 3.0103 dB bug)
    // ------------------------------------------------------------------------
    {
        int32_t pos = math::sign_extend_pcm24(0x007FFFFFu);
        int32_t neg_one = math::sign_extend_pcm24(0x00FFFFFFu);
        int32_t min_neg = math::sign_extend_pcm24(0x00800000u);
        int32_t slot_neg = math::extract_pcm24_from_i2s32(static_cast<int32_t>(0x80000000u));
        bool ext_ok = (pos == 8388607) && (neg_one == -1) && (min_neg == -8388608) && (slot_neg == -8388608);
        check(ext_ok, "T01a_PCM24_SignExtension",
              "pos=" + std::to_string(pos) + " neg1=" + std::to_string(neg_one) + " min=" + std::to_string(min_neg));

        double pa_per_norm = math::compute_pa_per_norm_unit(-26.0, 94.0);
        auto sine94 = gen_sine_pcm24(94.0, 1000.0, 48000); // exact integer cycles
        double sum_sq = 0.0;
        double peak_norm = 0.0;
        for (int32_t s : sine94) {
            double xn = math::pcm24_to_norm(s);
            peak_norm = std::max(peak_norm, std::fabs(xn));
            double p = xn * pa_per_norm;
            sum_sq += p * p;
        }
        double spl = math::mean_square_pa_to_db_spl(sum_sq / static_cast<double>(sine94.size()));
        double dbfs_rms = math::norm_rms_to_dbfs_aes17(std::sqrt(sum_sq / (static_cast<double>(sine94.size()) * pa_per_norm * pa_per_norm)));
        double dbfs_pk = math::norm_peak_to_dbfs(peak_norm);
        double err_spl = std::fabs(spl - 94.0);
        double err_dbfs = std::fabs(dbfs_rms - (-26.0));
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(6) << "SPL=" << spl << " (err=" << err_spl
            << " dB), dBFS_rms=" << dbfs_rms << ", dBFS_pk=" << dbfs_pk;
        check(err_spl < 0.001 && err_dbfs < 0.001 && std::fabs(dbfs_pk - (-26.0)) < 0.001,
              "T01b_Sensitivity_PeakVsRMS_Zero3dBBug", oss.str());
    }

    // ------------------------------------------------------------------------
    // TEST 2: Analytical Leq Accuracy (<=0.01 dB), +3.0103 dB Energy Doubling, +6.0206 dB Pressure Doubling
    // ------------------------------------------------------------------------
    {
        AcousticEngine eng;
        AcousticEngineConfig cfg;
        cfg.primary_interval = IntervalId::INT_1S;
        cfg.settling_time_s = 0.5;
        eng.init(cfg);
        uint64_t seq = 0, ts = 0;

        auto s94 = gen_sine_pcm24(94.0, 1000.0, 96000); // 2 s
        feed_blocks(eng, s94, seq, ts);
        double l94_z = eng.latest_record().intervals[0].lzeq_db;
        double l94_a = eng.latest_record().intervals[0].laeq_db;
        double l94_c = eng.latest_record().intervals[0].lceq_db;

        // Pressure doubling (+6.0206 dB): 2x amplitude sine
        AcousticEngine eng2;
        eng2.init(cfg);
        uint64_t seq2 = 0, ts2 = 0;
        std::vector<int32_t> s_2x(s94.size());
        for (size_t i = 0; i < s94.size(); ++i) s_2x[i] = s94[i] * 2;
        feed_blocks(eng2, s_2x, seq2, ts2);
        double delta_p2 = eng2.latest_record().intervals[0].lzeq_db - l94_z;

        // Energy doubling (+3.0103 dB): sum of two orthogonal frequencies (1000 Hz + 2000 Hz, equal RMS)
        AcousticEngine eng3;
        eng3.init(cfg);
        uint64_t seq3 = 0, ts3 = 0;
        auto s94_2k = gen_sine_pcm24(94.0, 2000.0, 96000);
        std::vector<int32_t> s_e2(s94.size());
        for (size_t i = 0; i < s94.size(); ++i) s_e2[i] = s94[i] + s94_2k[i];
        feed_blocks(eng3, s_e2, seq3, ts3);
        double delta_e2 = eng3.latest_record().intervals[0].lzeq_db - l94_z;

        std::ostringstream oss;
        oss << std::fixed << std::setprecision(4)
            << "LZeq=" << l94_z << " LAeq=" << l94_a << " LCeq=" << l94_c
            << " dE2=" << delta_e2 << " (ref 3.0103) dP2=" << delta_p2 << " (ref 6.0206)";
        check(std::fabs(l94_z - 94.0) <= 0.01 && std::fabs(l94_a - 94.0) <= 0.01 &&
              std::fabs(l94_c - 94.0) <= 0.01 &&
              std::fabs(delta_e2 - 3.0103) <= 0.01 && std::fabs(delta_p2 - 6.0206) <= 0.01,
              "T02_AnalyticalLeq_EnergyAndPressureDoubling", oss.str());
    }

    // ------------------------------------------------------------------------
    // TEST 3: Independent A/C/Z Weighting Frequency Response vs IEC 61672-1 (20 Hz - 20 kHz)
    // ------------------------------------------------------------------------
    {
        WeightingFilterBank wfb;
        wfb.init(kFs);
        std::ofstream csv(evidence_dir + "/weighting_response_measured.csv");
        csv << "band_idx,nominal_hz,exact_fc_hz,iec_a_db,digital_a_db,err_a_db,iec_c_db,digital_c_db,err_c_db,digital_z_db,err_z_db\n";

        double max_err_a = 0.0, max_err_c = 0.0, max_err_z = 0.0;
        double max_err_a_63_8k = 0.0, max_err_c_63_8k = 0.0;
        const auto* reg = OctaveAnalyzer::band_registry();
        for (size_t b = 0; b < kOctaveBandCount; ++b) {
            double fc = reg[b].exact_fc_hz;
            double ia = ref_a_weight_db(fc);
            double ic = ref_c_weight_db(fc);
            double da = wfb.digital_weighting_db(WeightingType::A, fc, true);
            double dc = wfb.digital_weighting_db(WeightingType::C, fc, true);
            double dz = wfb.digital_weighting_db(WeightingType::Z, fc, true);
            double ea = da - ia;
            double ec = dc - ic;
            double ez = dz - 0.0;
            max_err_a = std::max(max_err_a, std::fabs(ea));
            max_err_c = std::max(max_err_c, std::fabs(ec));
            max_err_z = std::max(max_err_z, std::fabs(ez));
            if (b >= kOctaveValidatedMinIdx && b <= kOctaveValidatedMaxIdx) {
                max_err_a_63_8k = std::max(max_err_a_63_8k, std::fabs(ea));
                max_err_c_63_8k = std::max(max_err_c_63_8k, std::fabs(ec));
            }
            csv << b << "," << reg[b].nominal_hz << "," << std::fixed << std::setprecision(4) << fc << ","
                << ia << "," << da << "," << ea << ","
                << ic << "," << dc << "," << ec << ","
                << dz << "," << ez << "\n";
        }
        csv.close();

        // Also time-domain verify at 100 Hz, 1 kHz, 10 kHz, 16 kHz through AcousticEngine
        double td_max_err = 0.0;
        for (double ftest : {100.0, 1000.0, 10000.0, 16000.0}) {
            AcousticEngine eng;
            AcousticEngineConfig cfg;
            cfg.primary_interval = IntervalId::INT_1S;
            cfg.settling_time_s = 0.5;
            eng.init(cfg);
            uint64_t seq = 0, ts = 0;
            auto sig = gen_sine_pcm24(94.0, ftest, 96000);
            feed_blocks(eng, sig, seq, ts);
            double ea = std::fabs((eng.latest_record().intervals[0].laeq_db - 94.0) - ref_a_weight_db(ftest));
            double ec = std::fabs((eng.latest_record().intervals[0].lceq_db - 94.0) - ref_c_weight_db(ftest));
            td_max_err = std::max(td_max_err, std::max(ea, ec));
        }

        std::ostringstream oss;
        oss << std::fixed << std::setprecision(4)
            << "max_err_A=" << max_err_a << " dB, max_err_C=" << max_err_c
            << " dB, max_err_Z=" << max_err_z << " dB (20Hz-20kHz), TD_max_err=" << td_max_err << " dB";
        check(max_err_a < 0.05 && max_err_c < 0.05 && max_err_z < 0.05 && td_max_err < 0.05,
              "T03_Independent_ACZ_Weighting_vs_IEC61672", oss.str());
    }

    // ------------------------------------------------------------------------
    // TEST 4: Block-by-Block Streaming vs Whole-Record Equivalence, Settling, Sample Loss, Silence->NAN
    // ------------------------------------------------------------------------
    {
        auto sig = gen_sine_pcm24(82.5, 315.0, 96000); // 2 s
        // Streaming 512-sample blocks
        WeightingFilterBank w_blk, w_whole;
        w_blk.init(kFs);
        w_whole.init(kFs);
        std::vector<double> norm(sig.size());
        for (size_t i = 0; i < sig.size(); ++i) norm[i] = math::pcm24_to_norm(sig[i]);

        std::vector<double> z_blk(sig.size()), a_blk(sig.size()), c_blk(sig.size());
        uint64_t clip_tmp = 0;
        double dc_tmp = 0.0;
        for (size_t off = 0; off < sig.size(); off += kBlockSizeSamples) {
            size_t n = std::min(kBlockSizeSamples, sig.size() - off);
            w_blk.process_pcm24_block(sig.data() + off, n, z_blk.data() + off, a_blk.data() + off, c_blk.data() + off, nullptr, &clip_tmp, &dc_tmp);
        }
        std::vector<double> z_wh(sig.size()), a_wh(sig.size()), c_wh(sig.size());
        w_whole.process_pcm24_block(sig.data(), sig.size(), z_wh.data(), a_wh.data(), c_wh.data(), nullptr, &clip_tmp, &dc_tmp);

        double max_sample_diff = 0.0;
        for (size_t i = 0; i < sig.size(); ++i) {
            max_sample_diff = std::max(max_sample_diff, std::fabs(a_blk[i] - a_wh[i]));
            max_sample_diff = std::max(max_sample_diff, std::fabs(c_blk[i] - c_wh[i]));
            max_sample_diff = std::max(max_sample_diff, std::fabs(z_blk[i] - z_wh[i]));
        }

        // Settling, sample loss, and silence->NAN checks in AcousticEngine
        AcousticEngine eng;
        AcousticEngineConfig cfg;
        cfg.primary_interval = IntervalId::INT_1S;
        cfg.settling_time_s = 1.0;
        eng.init(cfg);

        // First block should set QF_FILTER_SETTLING
        std::vector<int32_t> zeros(kBlockSizeSamples, 0);
        AudioBlockMeta m0{};
        m0.sequence_number = 1;
        m0.timestamp_us = 0;
        m0.sample_rate_hz = kSampleRateHz;
        m0.sample_count = kBlockSizeSamples;
        const auto& r0 = eng.process_block(zeros.data(), m0, 0, 12);
        bool settling_flagged = (r0.quality_flags & QF_FILTER_SETTLING) != 0;
        bool silence_is_nan = std::isnan(r0.laeq_primary_db) && std::isnan(r0.lzeq_primary_db) && std::isnan(r0.lceq_primary_db);

        // Feed >1.5s of silence -> must STILL be NAN (never fake 0.0 dB or 14.91 dBZ!)
        uint64_t seq = 1, ts = 10667;
        std::vector<int32_t> silence_2s(96000, 0);
        feed_blocks(eng, silence_2s, seq, ts, 0, 0);
        const auto& r_sil = eng.latest_record();
        bool silence_never_zero_db = std::isnan(r_sil.laeq_primary_db) && std::isnan(r_sil.lzeq_primary_db) &&
                                     std::isnan(r_sil.lceq_primary_db) && std::isnan(r_sil.octave.leq_1s_z_db[17]);

        // Sample loss + DMA overrun flagging
        AudioBlockMeta ml{};
        ml.sequence_number = ++seq;
        ml.timestamp_us = ts;
        ml.sample_rate_hz = kSampleRateHz;
        ml.sample_count = kBlockSizeSamples;
        ml.dropped_samples_total = 1024;
        ml.dma_overruns_total = 2;
        const auto& r_loss = eng.process_block(zeros.data(), ml, 0, 12);
        bool loss_flagged = ((r_loss.quality_flags & QF_SAMPLE_LOSS) != 0) &&
                            ((r_loss.quality_flags & QF_DMA_OVERRUN) != 0);

        std::ostringstream oss;
        oss << std::scientific << "stream_vs_whole_diff=" << max_sample_diff
            << " settling=" << settling_flagged << " sil_nan=" << (silence_is_nan && silence_never_zero_db)
            << " loss_flag=" << loss_flagged;
        check(max_sample_diff < 1e-12 && settling_flagged && silence_is_nan && silence_never_zero_db && loss_flagged,
              "T04_StreamingEquiv_Settling_SampleLoss_SilenceNAN", oss.str());
    }

    // ------------------------------------------------------------------------
    // TEST 5: Fast (125 ms) & Slow (1 s) Time Weighting, LCpeak, LAE, LA10/50/90/95 Percentiles
    // ------------------------------------------------------------------------
    {
        AcousticEngine eng;
        AcousticEngineConfig cfg;
        cfg.primary_interval = IntervalId::INT_1S;
        cfg.settling_time_s = 0.5;
        eng.init(cfg);
        uint64_t seq = 0, ts = 0;

        // 0.5s settling + 5.0s steady 94 dB 1 kHz sine -> Fast & Slow converge to 94.0 dB,
        // LCpeak = 97.0103 dB (excluded during settling transient), LAE(5s session) = 94 + 10*log10(5) = 100.9897 dB
        auto s5 = gen_sine_pcm24(94.0, 1000.0, 48000 * 5 + 24000);
        feed_blocks(eng, s5, seq, ts);
        const auto& r = eng.latest_record();
        double laf = r.time_weighting.laf_db;
        double las = r.time_weighting.las_db;
        double lcpk = r.time_weighting.lc_peak_db;
        double lae_sess = r.intervals[static_cast<size_t>(IntervalId::INT_SESSION)].lae_db;
        double exp_lae = 94.0 + 10.0 * std::log10(5.0);

        // Statistical acoustics: feed controlled distribution (100 samples at 50 dB, 100 at 60 dB, 100 at 70 dB, 100 at 80 dB)
        StatisticalAcoustics st;
        st.set_min_sufficient_duration_s(10.0);
        for (int i = 0; i < 100; ++i) st.push_sample(50.0, 0.1);
        for (int i = 0; i < 100; ++i) st.push_sample(60.0, 0.1);
        for (int i = 0; i < 100; ++i) st.push_sample(70.0, 0.1);
        for (int i = 0; i < 100; ++i) st.push_sample(80.0, 0.1);
        auto ss = st.snapshot();
        // L10 = 90th percentile (~80 dB), L50 = 50th (~60-70 dB), L90 = 10th (~50 dB), L95 = 5th (~50 dB)
        bool pct_ok = (ss.la10_db >= ss.la50_db) && (ss.la50_db >= ss.la90_db) && (ss.la90_db >= ss.la95_db) &&
                      (std::fabs(ss.la10_db - 80.0) <= 0.2) && (std::fabs(ss.la90_db - 50.0) <= 0.2) &&
                      ss.sufficient_duration;

        std::ostringstream oss;
        oss << std::fixed << std::setprecision(4)
            << "LAF=" << laf << " LAS=" << las << " LCpk=" << lcpk
            << " LAE_5s=" << lae_sess << " (ref " << exp_lae << ")"
            << " L10/50/90/95=" << ss.la10_db << "/" << ss.la50_db << "/" << ss.la90_db << "/" << ss.la95_db;
        check(std::fabs(laf - 94.0) < 0.05 && std::fabs(las - 94.0) < 0.08 &&
              std::fabs(lcpk - 97.0103) < 0.05 && std::fabs(lae_sess - exp_lae) < 0.05 && pct_ok,
              "T05_TimeWeighting_LCpeak_LAE_Percentiles", oss.str());
    }

    // ------------------------------------------------------------------------
    // TEST 6: All 31 One-Third-Octave Bands Verification (Center, Edges, Rejection, Multirate Energy)
    // ------------------------------------------------------------------------
    {
        const auto* reg = OctaveAnalyzer::band_registry();
        std::ofstream csv(evidence_dir + "/octave_31band_measured.csv");
        csv << "band_idx,k_index,nominal_hz,exact_fc_hz,exact_f1_hz,exact_f2_hz,decim_stage,stage_fs_hz,validated_63_8k,measured_at_fc_db,center_err_db,adj_minus1_db,adj_plus1_db,oct_rejection_db,status\n";

        double worst_center_err = 0.0;
        double worst_oct_rej = 1000.0;
        bool all_fc_exact = true;
        bool all_31_pass = true;

        // Verify exact center frequencies & run time-domain sine through OctaveAnalyzer for every single one of 31 bands!
        double pa_per_norm = math::compute_pa_per_norm_unit(-26.0, 94.0);
        for (size_t b = 0; b < kOctaveBandCount; ++b) {
            int k = static_cast<int>(b) - 17;
            double ref_fc = 1000.0 * std::pow(kG10, static_cast<double>(k) / 3.0);
            double ref_f1 = ref_fc * std::pow(kG10, -1.0 / 6.0);
            double ref_f2 = ref_fc * std::pow(kG10, +1.0 / 6.0);
            if (std::fabs(reg[b].exact_fc_hz - ref_fc) > 1e-3 ||
                std::fabs(reg[b].exact_f1_hz - ref_f1) > 1e-3 ||
                std::fabs(reg[b].exact_f2_hz - ref_f2) > 1e-3) {
                all_fc_exact = false;
            }

            OctaveAnalyzer oa;
            oa.init(kFs);
            // Low-frequency bands (< 63 Hz) need slightly longer settling (3 s) for narrow Butterworth bandwidth
            size_t dur_s = (ref_fc < 50.0) ? 4 : ((ref_fc < 200.0) ? 3 : 2);
            auto sine = gen_sine_pcm24(94.0, ref_fc, static_cast<size_t>(kFs) * dur_s);
            std::vector<double> pa(kBlockSizeSamples);
            for (size_t off = 0; off < sine.size(); off += kBlockSizeSamples) {
                size_t n = std::min(kBlockSizeSamples, sine.size() - off);
                for (size_t i = 0; i < n; ++i) pa[i] = math::pcm24_to_norm(sine[off + i]) * pa_per_norm;
                oa.process_block(pa.data(), n, false);
            }
            auto snap = oa.snapshot(94.0);
            double meas = snap.leq_1s_z_db[b];
            double err = meas - 94.0;
            double adj_m1 = (b > 0) ? (snap.leq_1s_z_db[b - 1] - meas) : NAN;
            double adj_p1 = (b + 1 < kOctaveBandCount) ? (snap.leq_1s_z_db[b + 1] - meas) : NAN;
            // Attenuation at +/-1 octave (3 bands away)
            double oct_rej = 0.0;
            if (b >= 3 && std::isfinite(snap.leq_1s_z_db[b - 3])) {
                oct_rej = meas - snap.leq_1s_z_db[b - 3];
            } else if (b + 3 < kOctaveBandCount && std::isfinite(snap.leq_1s_z_db[b + 3])) {
                oct_rej = meas - snap.leq_1s_z_db[b + 3];
            }
            worst_center_err = std::max(worst_center_err, std::fabs(err));
            if (oct_rej > 0.0) worst_oct_rej = std::min(worst_oct_rej, oct_rej);
            bool b_ok = std::isfinite(meas) && std::fabs(err) < 0.25 && oct_rej > 30.0;
            if (!b_ok) all_31_pass = false;

            csv << b << "," << k << "," << reg[b].nominal_hz << ","
                << std::fixed << std::setprecision(4) << reg[b].exact_fc_hz << ","
                << reg[b].exact_f1_hz << "," << reg[b].exact_f2_hz << ","
                << static_cast<int>(reg[b].decimation_stage) << "," << reg[b].stage_fs_hz << ","
                << (reg[b].validated_hw_range ? "YES" : "EXTENDED") << ","
                << meas << "," << err << ","
                << (std::isfinite(adj_m1) ? adj_m1 : -999.0) << ","
                << (std::isfinite(adj_p1) ? adj_p1 : -999.0) << ","
                << oct_rej << "," << (b_ok ? "PASS" : "FAIL") << "\n";
        }
        csv.close();

        std::ostringstream oss;
        oss << std::fixed << std::setprecision(4)
            << "exact_fc=" << all_fc_exact << " worst_center_err=" << worst_center_err
            << " dB, min_1oct_rejection=" << worst_oct_rej << " dB";
        check(all_fc_exact && all_31_pass, "T06_All31_OneThirdOctaveBands_Multirate", oss.str());
    }

    // ------------------------------------------------------------------------
    // TEST 7: FFT Frequency Accuracy, Hann Coherent Gain, Amplitude/Power/PSD Scaling
    // ------------------------------------------------------------------------
    {
        FftAnalyzer fft;
        fft.init(4096, kFs);
        double pa_per_norm = math::compute_pa_per_norm_unit(-26.0, 94.0);
        // Off-bin frequency (1003.5 Hz, bin width = 48000/4096 = 11.71875 Hz) to test parabolic interpolation
        auto sine = gen_sine_pcm24(94.0, 1003.5, 8192);
        std::vector<double> pa(kBlockSizeSamples), xn(kBlockSizeSamples);
        for (size_t off = 0; off < sine.size(); off += kBlockSizeSamples) {
            size_t n = std::min(kBlockSizeSamples, sine.size() - off);
            for (size_t i = 0; i < n; ++i) {
                xn[i] = math::pcm24_to_norm(sine[off + i]);
                pa[i] = xn[i] * pa_per_norm;
            }
            fft.push_block(pa.data(), xn.data(), n, pa_per_norm);
        }
        auto snap = fft.snapshot();
        double f_est = snap.peak_count > 0 ? snap.peaks[0].frequency_hz : 0.0;
        double lvl_est = snap.peak_count > 0 ? snap.peaks[0].level_db_spl : NAN;
        double f_err = std::fabs(f_est - 1003.5);
        // For off-bin Hann peak, scalloping loss can be up to ~1.4 dB unless interpolated; check on-bin exact too!
        FftAnalyzer fft_onbin;
        fft_onbin.init(4096, kFs);
        double f_bin = 85.0 * (kFs / 4096.0); // exact bin 85 = 996.09375 Hz
        auto sine_bin = gen_sine_pcm24(94.0, f_bin, 8192);
        for (size_t off = 0; off < sine_bin.size(); off += kBlockSizeSamples) {
            size_t n = std::min(kBlockSizeSamples, sine_bin.size() - off);
            for (size_t i = 0; i < n; ++i) {
                xn[i] = math::pcm24_to_norm(sine_bin[off + i]);
                pa[i] = xn[i] * pa_per_norm;
            }
            fft_onbin.push_block(pa.data(), xn.data(), n, pa_per_norm);
        }
        auto snap_bin = fft_onbin.snapshot();
        double onbin_spl = snap_bin.peak_count > 0 ? snap_bin.peaks[0].level_db_spl : NAN;
        double onbin_dbfs = snap_bin.peak_count > 0 ? snap_bin.peaks[0].level_dbfs : NAN;
        double bin85_psd = fft_onbin.psd_db_spl_hz()[85];
        double exp_psd_bin85 = 94.0 - 10.0 * std::log10(snap_bin.enbw_hz);

        std::ofstream jf(evidence_dir + "/fft_measured.json");
        jf << std::fixed << std::setprecision(4)
           << "{\n"
           << "  \"fft_size\": " << snap_bin.fft_size << ",\n"
           << "  \"coherent_gain\": " << snap_bin.coherent_gain << ",\n"
           << "  \"enbw_bins\": " << snap_bin.enbw_bins << ",\n"
           << "  \"enbw_hz\": " << snap_bin.enbw_hz << ",\n"
           << "  \"offbin_target_hz\": 1003.5,\n"
           << "  \"offbin_detected_hz\": " << f_est << ",\n"
           << "  \"offbin_error_hz\": " << f_err << ",\n"
           << "  \"onbin_target_hz\": " << f_bin << ",\n"
           << "  \"onbin_spl_db\": " << onbin_spl << ",\n"
           << "  \"onbin_dbfs\": " << onbin_dbfs << ",\n"
           << "  \"onbin_psd_db_hz\": " << bin85_psd << ",\n"
           << "  \"expected_psd_db_hz\": " << exp_psd_bin85 << "\n"
           << "}\n";
        jf.close();

        std::ostringstream oss;
        oss << std::fixed << std::setprecision(4)
            << "CG=" << snap_bin.coherent_gain << " ENBW=" << snap_bin.enbw_bins
            << " offbin_err=" << f_err << "Hz onbin_SPL=" << onbin_spl
            << " onbin_dBFS=" << onbin_dbfs << " PSD=" << bin85_psd << " (ref " << exp_psd_bin85 << ")";
        check(std::fabs(snap_bin.coherent_gain - 0.5) < 1e-4 &&
              std::fabs(snap_bin.enbw_bins - 1.5) < 1e-4 &&
              f_err < 1.0 && std::fabs(onbin_spl - 94.0) < 0.05 &&
              std::fabs(onbin_dbfs - (-26.0)) < 0.05 &&
              std::fabs(bin85_psd - exp_psd_bin85) < 0.05 && std::isfinite(lvl_est),
              "T07_FFT_Accuracy_HannCG_SPL_PSD", oss.str());
    }

    // ------------------------------------------------------------------------
    // TEST 8: Mode B Automatic Sensitivity Calibration + Failure Rejection & Rollback
    // ------------------------------------------------------------------------
    {
        AcousticEngine eng;
        AcousticEngineConfig cfg;
        cfg.primary_interval = IntervalId::INT_1S;
        cfg.settling_time_s = 0.2;
        eng.init(cfg);
        uint64_t seq = 0, ts = 0;

        // Simulate mic with -29.2 dBFS sensitivity (3.2 dB quieter than nominal -26 dBFS)
        const double shifted_sens = -29.2;
        ModeBCalConfig bcfg;
        bcfg.reference_spl_db = 94.0;
        bcfg.acquisition_duration_s = 1.5;
        bcfg.validation_duration_s = 1.0;
        eng.start_mode_b_calibration(bcfg, 1700000100ULL);
        auto cal_tone = gen_sine_pcm24(94.0, 1000.0, 48000 * 3, shifted_sens);
        feed_blocks(eng, cal_tone, seq, ts);

        auto diag = eng.calibration().mode_b_diagnostics();
        auto prof = eng.calibration().active_profile();
        bool crc_valid = (prof.crc32 == math::calibration_profile_crc32(prof));

        // Verify gain is applied ONCE: feed fresh 94 dB tone with shifted mic -> must measure 94.00 +/- 0.05 dB!
        auto verify_tone = gen_sine_pcm24(94.0, 1000.0, 48000 * 2, shifted_sens);
        feed_blocks(eng, verify_tone, seq, ts);
        double post_cal_laeq = eng.latest_record().intervals[0].laeq_db;
        double recovery_err = std::fabs(post_cal_laeq - 94.0);

        // Now attempt a BAD calibration (wrong tone 440 Hz) -> MUST BE REJECTED & preserve active profile!
        uint32_t saved_prof_id = prof.profile_id;
        double saved_gain = prof.pa_per_norm_unit;
        eng.start_mode_b_calibration(bcfg, 1700000200ULL);
        auto bad_tone = gen_sine_pcm24(94.0, 440.0, 48000 * 3, shifted_sens);
        feed_blocks(eng, bad_tone, seq, ts);
        auto bad_diag = eng.calibration().mode_b_diagnostics();
        bool preserved = (!bad_diag.accepted) &&
                         (eng.calibration().active_profile().profile_id == saved_prof_id) &&
                         (std::fabs(eng.calibration().active_profile().pa_per_norm_unit - saved_gain) < 1e-12);

        // Test rollback to Mode A
        bool rb_ok = eng.rollback_calibration() &&
                     (eng.calibration().active_profile().mode == CalibrationMode::MODE_A_FACTORY_ESTIMATE);

        std::ostringstream oss;
        oss << std::fixed << std::setprecision(4)
            << "accepted=" << diag.accepted << " val_err=" << diag.validation_error_db
            << " post_cal_LAeq=" << post_cal_laeq << " (rec_err=" << recovery_err << " dB)"
            << " crc=" << crc_valid << " bad_rejected_preserved=" << preserved << " rollback=" << rb_ok;
        check(diag.accepted && crc_valid && recovery_err <= 0.05 && preserved && rb_ok,
              "T08_ModeB_AutoCal_SingleGain_Rejection_Rollback", oss.str());
    }

    // ------------------------------------------------------------------------
    // TEST 9: Mode C Automatic SOS Frequency-Compensation Optimizer
    // ------------------------------------------------------------------------
    {
        // Load independent fixture points and split train vs validation (even vs odd)
        std::vector<FreqResponsePoint> train_pts, val_pts;
        const std::vector<std::pair<double, double>> fixture = {
            {63.0, +3.2}, {80.0, +2.1}, {100.0, +1.3}, {125.0, +0.7},
            {160.0, +0.3}, {200.0, +0.1}, {250.0, 0.0}, {315.0, 0.0},
            {400.0, -0.1}, {500.0, -0.1}, {630.0, 0.0}, {800.0, 0.0},
            {1000.0, 0.0}, {1250.0, -0.2}, {1600.0, -0.4}, {2000.0, -0.8},
            {2500.0, -1.3}, {3150.0, -2.0}, {4000.0, -2.8}, {5000.0, -3.4},
            {6300.0, -3.1}, {8000.0, -1.8}
        };
        for (size_t i = 0; i < fixture.size(); ++i) {
            FreqResponsePoint pt{fixture[i].first, fixture[i].second, 1.0};
            if (i % 2 == 0) train_pts.push_back(pt);
            else val_pts.push_back(pt);
        }
        AcousticEngine eng;
        eng.init();
        OptimizerConfig ocfg;
        ocfg.num_sections = 6;
        ocfg.max_section_gain_db = 6.0;
        ocfg.max_total_gain_db = 6.0;
        ocfg.max_pole_radius = 0.995;
        auto res = eng.run_mode_c_calibration(train_pts.data(), train_pts.size(),
                                              val_pts.data(), val_pts.size(), ocfg, 1700000300ULL, "Verifier Mode C");
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(4)
            << "success=" << res.success << " stable=" << res.stability_ok
            << " rmax=" << res.max_pole_radius << " maxG=" << res.max_abs_gain_db
            << " val_rms: " << res.val_rms_before_db << " -> " << res.val_rms_after_db << " dB";
        check(res.success && res.stability_ok && res.validation_passed && res.max_pole_radius < 0.995 &&
              res.max_abs_gain_db <= 6.01 && res.val_rms_after_db < res.val_rms_before_db * 0.4,
              "T09_ModeC_SOS_Optimizer_Stability_Validation", oss.str());
    }

    // ------------------------------------------------------------------------
    // TEST 10: GUM Uncertainty Propagation & Category B Guard-Band Decision Rules
    // ------------------------------------------------------------------------
    {
        UncertaintyEngine ue;
        ue.reset();
        // Verify unknown contributor prevents silent zeroing
        ue.add_unknown_contributor("env_temp_unknown", UncertaintyType::TYPE_B_RECTANGULAR);
        auto inc = ue.evaluate(0.5);
        bool unknown_honest = (!inc.complete) && std::isnan(inc.expanded_u_db) &&
                              (inc.guard_band_status == GuardBandStatus::UNAVAILABLE);

        // Complete budget: Type A (0.15 dB) + Type B (0.35 dB, 0.25 dB, 0.20 dB)
        ue.reset();
        ue.add_contributor("repeatability", UncertaintyType::TYPE_A_REPEATABILITY, 0.15, 1.0);
        ue.add_contributor("calibrator", UncertaintyType::TYPE_B_NORMAL, 0.35, 1.0);
        ue.add_contributor("freq_residual", UncertaintyType::TYPE_B_RECTANGULAR, 0.25, 1.0);
        ue.add_contributor("temp_drift", UncertaintyType::TYPE_B_RECTANGULAR, 0.20, 1.0);
        double exp_uc = std::sqrt(0.15*0.15 + 0.35*0.35 + 0.25*0.25 + 0.20*0.20);
        double exp_U = 2.0 * exp_uc;
        auto pass_gb = ue.evaluate(1.2);  // 1.2 + ~0.995 = 2.195 <= 3.0 -> PASS
        auto ind_gb  = ue.evaluate(2.5);  // 2.5 <= 3.0, 2.5 + 0.995 > 3.0 -> INDETERMINATE
        auto fail_gb = ue.evaluate(3.4);  // 3.4 > 3.0 -> FAIL

        std::ostringstream oss;
        oss << std::fixed << std::setprecision(4)
            << "unknown_honest=" << unknown_honest << " uc=" << pass_gb.combined_u_c_db
            << " (ref " << exp_uc << ") U=" << pass_gb.expanded_u_db << " (ref " << exp_U << ")";
        check(unknown_honest && pass_gb.complete &&
              std::fabs(pass_gb.combined_u_c_db - exp_uc) < 1e-6 &&
              std::fabs(pass_gb.expanded_u_db - exp_U) < 1e-6 &&
              pass_gb.guard_band_status == GuardBandStatus::PASS_CATEGORY_B_3DB &&
              ind_gb.guard_band_status == GuardBandStatus::INDETERMINATE_GUARD_BAND &&
              fail_gb.guard_band_status == GuardBandStatus::FAIL_CATEGORY_B_3DB,
              "T10_GUM_Uncertainty_GuardBand", oss.str());
    }

    // ------------------------------------------------------------------------
    // TEST 11: Host DSP Timing Benchmark & Exact Component sizeof() Footprint
    // ------------------------------------------------------------------------
    {
        AcousticEngine eng;
        eng.init();
        auto sig = gen_sine_pcm24(88.0, 1000.0, kBlockSizeSamples);
        AudioBlockMeta meta{};
        meta.sample_rate_hz = kSampleRateHz;
        meta.sample_count = kBlockSizeSamples;
        meta.time_synchronized = true;

        // Warmup
        for (int i = 0; i < 50; ++i) {
            meta.sequence_number = i + 1;
            meta.timestamp_us = static_cast<uint64_t>(i) * 10667ULL;
            eng.process_block(sig.data(), meta, 1700000000000ULL, 12);
        }

        const int N = 1000;
        std::vector<double> times_us(N);
        for (int i = 0; i < N; ++i) {
            meta.sequence_number = 51 + i;
            meta.timestamp_us = static_cast<uint64_t>(50 + i) * 10667ULL;
            auto t0 = std::chrono::steady_clock::now();
            eng.process_block(sig.data(), meta, 1700000000000ULL, 12);
            auto t1 = std::chrono::steady_clock::now();
            times_us[i] = std::chrono::duration<double, std::micro>(t1 - t0).count();
        }
        std::sort(times_us.begin(), times_us.end());
        double sum = 0.0;
        for (double v : times_us) sum += v;
        double mean_us = sum / N;
        double p50_us = times_us[N / 2];
        double p95_us = times_us[static_cast<size_t>(N * 0.95)];
        double max_us = times_us.back();

        std::ofstream bf(evidence_dir + "/dsp_host_benchmark.json");
        bf << std::fixed << std::setprecision(2)
           << "{\n"
           << "  \"blocks_benchmarked\": " << N << ",\n"
           << "  \"block_samples\": " << kBlockSizeSamples << ",\n"
           << "  \"realtime_deadline_us\": 10666.67,\n"
           << "  \"host_mean_us\": " << mean_us << ",\n"
           << "  \"host_p50_us\": " << p50_us << ",\n"
           << "  \"host_p95_us\": " << p95_us << ",\n"
           << "  \"host_max_us\": " << max_us << ",\n"
           << "  \"sizeof_bytes\": {\n"
           << "    \"AcousticEngine\": " << sizeof(AcousticEngine) << ",\n"
           << "    \"MeasurementRecord\": " << sizeof(MeasurementRecord) << ",\n"
           << "    \"WeightingFilterBank\": " << sizeof(WeightingFilterBank) << ",\n"
           << "    \"TimeWeightingProcessor\": " << sizeof(TimeWeightingProcessor) << ",\n"
           << "    \"OctaveAnalyzer\": " << sizeof(OctaveAnalyzer) << ",\n"
           << "    \"FftAnalyzer\": " << sizeof(FftAnalyzer) << ",\n"
           << "    \"WaveformCapture\": " << sizeof(WaveformCapture) << ",\n"
           << "    \"StatisticalAcoustics\": " << sizeof(StatisticalAcoustics) << ",\n"
           << "    \"ExposureAnalyzer\": " << sizeof(ExposureAnalyzer) << ",\n"
           << "    \"CalibrationEngine\": " << sizeof(CalibrationEngine) << ",\n"
           << "    \"CalibrationProfile\": " << sizeof(CalibrationProfile) << ",\n"
           << "    \"UncertaintyEngine\": " << sizeof(UncertaintyEngine) << "\n"
           << "  }\n"
           << "}\n";
        bf.close();

        std::ostringstream oss;
        oss << std::fixed << std::setprecision(1)
            << "host_mean=" << mean_us << "us p95=" << p95_us << "us max=" << max_us
            << "us sizeof(AcousticEngine)=" << sizeof(AcousticEngine) << " B";
        check(mean_us > 0.0 && max_us < 10666.67, "T11_Host_DSP_Benchmark_And_Footprint", oss.str());
    }

    std::cout << "\nSUMMARY: " << g_pass << " PASSED, " << g_fail << " FAILED\n";
    return (g_fail == 0) ? 0 : 1;
}
