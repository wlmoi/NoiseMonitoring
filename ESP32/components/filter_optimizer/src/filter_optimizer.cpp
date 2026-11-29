#include "filter_optimizer.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace suara {

double FilterOptimizer::evaluate_cascade_db(
    const BiquadCoeffs* sos,
    size_t              count,
    double              freq_hz,
    double              fs_hz
) {
    if (!sos || count == 0 || fs_hz <= 0.0 || freq_hz <= 0.0) {
        return 0.0;
    }
    double w = 2.0 * math::kPi * freq_hz / fs_hz;
    double mag_sq = 1.0;
    for (size_t i = 0; i < count; ++i) {
        mag_sq *= math::biquad_magnitude_sq(sos[i], w);
    }
    if (mag_sq <= 1.0e-30) {
        return -300.0;
    }
    return 10.0 * std::log10(mag_sq);
}

OptimizerResult FilterOptimizer::optimize(
    const FreqResponsePoint* train_pts,
    size_t                   train_count,
    const FreqResponsePoint* val_pts,
    size_t                   val_count,
    const OptimizerConfig&   cfg
) const {
    OptimizerResult res{};
    std::memset(&res, 0, sizeof(res));

    if (!train_pts || train_count == 0) {
        std::snprintf(res.reason, sizeof(res.reason), "No training frequency points provided");
        return res;
    }

    size_t n_train = std::min(train_count, kMaxPoints);
    size_t n_val = (val_pts && val_count > 0) ? std::min(val_count, kMaxPoints) : 0;

    uint8_t n_sos = static_cast<uint8_t>(std::max<uint8_t>(4, std::min<uint8_t>(cfg.num_sections, kMaxCompSosSections)));
    double max_sec_g = std::min(6.0, std::max(0.5, cfg.max_section_gain_db));
    double max_tot_g = std::min(6.0, std::max(0.5, cfg.max_total_gain_db));
    double min_q = std::max(0.25, cfg.min_q);
    double max_q = std::min(6.0, std::max(min_q + 0.1, cfg.max_q));
    double max_r = std::min(0.995, std::max(0.80, cfg.max_pole_radius));
    double f_lo = std::max(20.0, cfg.min_freq_hz);
    double f_hi = std::min(cfg.fs_hz * 0.45, cfg.max_freq_hz);

    // Log-spaced anchor center frequencies across [f_lo, f_hi]
    double log_lo = std::log10(f_lo);
    double log_hi = std::log10(f_hi);
    double freqs[kMaxCompSosSections];
    double gains[kMaxCompSosSections];
    double qs[kMaxCompSosSections];
    BiquadCoeffs sos[kMaxCompSosSections];

    for (uint8_t i = 0; i < n_sos; ++i) {
        double frac = (n_sos > 1) ? (static_cast<double>(i) / static_cast<double>(n_sos - 1)) : 0.5;
        freqs[i] = std::pow(10.0, log_lo + frac * (log_hi - log_lo));
        gains[i] = 0.0;
        // Choose initial Q so that even at low frequencies (e.g. 63 Hz @ 48 kHz),
        // poles remain well inside max_pole_radius (< 0.995) when gain becomes non-zero.
        double w0 = 2.0 * math::kPi * freqs[i] / cfg.fs_hz;
        double safe_q_cap = std::sin(w0) / (2.0 * (1.0 - max_r) * 1.6);
        qs[i] = std::max(min_q, std::min(1.2, safe_q_cap));
        sos[i] = math::design_peaking_eq_biquad(freqs[i], gains[i], qs[i], cfg.fs_hz);
    }

    auto rebuild_sos = [&](const double* f_arr, const double* g_arr, const double* q_arr,
                           BiquadCoeffs* out_sos) -> double {
        double worst_r = 0.0;
        for (uint8_t i = 0; i < n_sos; ++i) {
            out_sos[i] = math::design_peaking_eq_biquad(f_arr[i], g_arr[i], q_arr[i], cfg.fs_hz);
            double r = math::biquad_pole_radius(out_sos[i]);
            if (r > worst_r) worst_r = r;
        }
        return worst_r;
    };

    auto eval_dataset = [&](const BiquadCoeffs* s, const FreqResponsePoint* pts, size_t n,
                            double& rms_out, double& max_out) -> double {
        double w_sum = 0.0;
        double err_sq = 0.0;
        double max_e = 0.0;
        for (size_t i = 0; i < n; ++i) {
            double resp = evaluate_cascade_db(s, n_sos, pts[i].freq_hz, cfg.fs_hz);
            double e = resp - pts[i].target_corr_db;
            double w = (pts[i].weight > 0.0) ? pts[i].weight : 1.0;
            err_sq += w * e * e;
            w_sum += w;
            if (std::fabs(e) > max_e) max_e = std::fabs(e);
        }
        rms_out = (w_sum > 0.0) ? std::sqrt(err_sq / w_sum) : 0.0;
        max_out = max_e;
        return err_sq;
    };

    // Baseline error before optimization (unity response = 0 dB)
    eval_dataset(sos, train_pts, n_train, res.train_rms_before_db, res.train_max_after_db);
    if (n_val > 0) {
        eval_dataset(sos, val_pts, n_val, res.val_rms_before_db, res.val_max_after_db);
    } else {
        res.val_rms_before_db = res.train_rms_before_db;
    }

    // Check total cascade peak gain across a dense 64-point log grid
    auto max_cascade_gain_db = [&](const BiquadCoeffs* s) -> double {
        double mg = 0.0;
        for (int k = 0; k < 64; ++k) {
            double f = std::pow(10.0, std::log10(20.0) + (static_cast<double>(k) / 63.0) * std::log10(20000.0 / 20.0));
            double g = std::fabs(evaluate_cascade_db(s, n_sos, f, cfg.fs_hz));
            if (g > mg) mg = g;
        }
        return mg;
    };

    // Objective = weighted MSE + mild L2 gain regularization (prevents wild high-Q cancellation)
    auto objective = [&](const double* f_arr, const double* g_arr, const double* q_arr,
                         BiquadCoeffs* tmp_sos) -> double {
        double r = rebuild_sos(f_arr, g_arr, q_arr, tmp_sos);
        if (r >= max_r) {
            return 1.0e12;
        }
        double peak_g = max_cascade_gain_db(tmp_sos);
        if (peak_g > max_tot_g + 0.05) {
            return 1.0e9 + (peak_g - max_tot_g) * 1.0e6;
        }
        double rms = 0.0, mx = 0.0;
        double mse = eval_dataset(tmp_sos, train_pts, n_train, rms, mx);
        double reg = 0.0;
        for (uint8_t i = 0; i < n_sos; ++i) {
            reg += 0.002 * g_arr[i] * g_arr[i];
        }
        return mse + reg;
    };

    // Deterministic bounded multi-scale coordinate pattern search on (gain, Q, log_freq)
    BiquadCoeffs trial_sos[kMaxCompSosSections];
    double cur_cost = objective(freqs, gains, qs, sos);

    double step_g = 1.5;
    double step_q = 0.4;
    double step_logf = 0.06;
    uint16_t iter = 0;

    for (; iter < cfg.max_iterations; ++iter) {
        bool improved = false;

        // 1. Optimize gains
        for (uint8_t i = 0; i < n_sos; ++i) {
            for (int dir = -1; dir <= 1; dir += 2) {
                double cand_g = std::max(-max_sec_g, std::min(max_sec_g, gains[i] + dir * step_g));
                if (std::fabs(cand_g - gains[i]) < 1e-6) continue;
                double saved = gains[i];
                gains[i] = cand_g;
                double c = objective(freqs, gains, qs, trial_sos);
                if (c < cur_cost - 1e-7) {
                    cur_cost = c;
                    std::memcpy(sos, trial_sos, sizeof(sos));
                    improved = true;
                    break;
                }
                gains[i] = saved;
            }
        }

        // 2. Optimize Q
        for (uint8_t i = 0; i < n_sos; ++i) {
            for (int dir = -1; dir <= 1; dir += 2) {
                double cand_q = std::max(min_q, std::min(max_q, qs[i] + dir * step_q));
                if (std::fabs(cand_q - qs[i]) < 1e-6) continue;
                double saved = qs[i];
                qs[i] = cand_q;
                double c = objective(freqs, gains, qs, trial_sos);
                if (c < cur_cost - 1e-7) {
                    cur_cost = c;
                    std::memcpy(sos, trial_sos, sizeof(sos));
                    improved = true;
                    break;
                }
                qs[i] = saved;
            }
        }

        // 3. Optimize center frequencies within bounded neighborhood
        for (uint8_t i = 0; i < n_sos; ++i) {
            double lf = std::log10(freqs[i]);
            for (int dir = -1; dir <= 1; dir += 2) {
                double cand_f = std::pow(10.0, lf + dir * step_logf);
                cand_f = std::max(f_lo, std::min(f_hi, cand_f));
                if (std::fabs(cand_f - freqs[i]) < 1e-3) continue;
                double saved = freqs[i];
                freqs[i] = cand_f;
                double c = objective(freqs, gains, qs, trial_sos);
                if (c < cur_cost - 1e-7) {
                    cur_cost = c;
                    std::memcpy(sos, trial_sos, sizeof(sos));
                    improved = true;
                    break;
                }
                freqs[i] = saved;
            }
        }

        if (!improved) {
            step_g *= 0.5;
            step_q *= 0.5;
            step_logf *= 0.5;
            if (step_g < 0.02) {
                ++iter;
                break;
            }
        }
    }

    // Final stability & bounds verification
    double worst_r = rebuild_sos(freqs, gains, qs, sos);
    double peak_g = max_cascade_gain_db(sos);

    res.sos_count = n_sos;
    res.iterations_run = iter;
    res.max_pole_radius = worst_r;
    res.max_abs_gain_db = peak_g;
    res.stability_ok = (worst_r < max_r);
    res.gain_bounds_ok = (peak_g <= max_tot_g + 0.05);

    for (uint8_t i = 0; i < n_sos; ++i) {
        res.sos[i] = sos[i];
        res.section_freq_hz[i] = freqs[i];
        res.section_gain_db[i] = gains[i];
        res.section_q[i] = qs[i];
    }

    eval_dataset(sos, train_pts, n_train, res.train_rms_after_db, res.train_max_after_db);
    if (n_val > 0) {
        eval_dataset(sos, val_pts, n_val, res.val_rms_after_db, res.val_max_after_db);
    } else {
        res.val_rms_after_db = res.train_rms_after_db;
        res.val_max_after_db = res.train_max_after_db;
    }

    // Independent validation gate: must be stable, within gain bounds, not worsen validation RMS,
    // and satisfy validation_max_err_db
    bool val_not_worse = (res.val_rms_after_db <= res.val_rms_before_db + 0.15);
    res.validation_passed = res.stability_ok && res.gain_bounds_ok &&
                            val_not_worse && (res.val_max_after_db <= cfg.validation_max_err_db);
    res.success = res.validation_passed;

    if (!res.stability_ok) {
        std::snprintf(res.reason, sizeof(res.reason), "Rejected: pole radius %.5f >= %.3f", worst_r, max_r);
    } else if (!res.gain_bounds_ok) {
        std::snprintf(res.reason, sizeof(res.reason), "Rejected: cascade gain %.2f dB > %.2f dB cap", peak_g, max_tot_g);
    } else if (!res.validation_passed) {
        std::snprintf(res.reason, sizeof(res.reason), "Rejected: validation max error %.2f dB > %.2f dB",
                      res.val_max_after_db, cfg.validation_max_err_db);
    } else {
        std::snprintf(res.reason, sizeof(res.reason), "OK: val RMS %.2f->%.2f dB, max %.2f dB, r=%.4f",
                      res.val_rms_before_db, res.val_rms_after_db, res.val_max_after_db, worst_r);
    }
    return res;
}

} // namespace suara
