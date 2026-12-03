#pragma once

#include <stdint.h>
#include <stddef.h>
#include <math.h>
#include "acoustic_dsp.h"

// ============================================================================
// SUARA-AVNet-Tiny V7 — Single-Model Audio-Visual Inference Interface
// ============================================================================
// Mandatory 4-class Vehicle Taxonomy:
//   0: motorcycle     (Motorcycles, scooters, mopeds)
//   1: car            (Passenger cars, SUVs, MPVs, passenger vans)
//   2: truck          (Pickups, light and medium cargo trucks)
//   3: heavy_vehicle  (Large buses, heavy/articulated/container/construction)
// Separate acoustic source outputs:
//   motorcycle, car, truck, heavy_vehicle, background, unknown_residual
//
// Deployment Contract:
//   - Single TFLite Micro INT8 FlatBuffer slot (/models/suara_avnet_v7_int8.tflite)
//   - While the trained INT8 FlatBuffer is not yet flashed to LittleFS, this module
//     provides a deterministic lightweight audio-visual baseline so hardware bring-up,
//     FPS benchmarking (>=15 FPS target), and telemetry pipelines can be verified
//     immediately on ESP32-S3 without external dependencies.
// ============================================================================

namespace suara_ai {

static constexpr int kImgW            = 96;   // Section 10: [1, 96, 96, 1] INT8 grayscale
static constexpr int kImgH            = 96;
static constexpr int kFftSize         = 2048; // 48 kHz, hop=512
static constexpr int kHopSize         = 512;
static constexpr int kNumFftBins      = 1025; // N_fft/2 + 1
static constexpr int kNumFreqGroups   = 129;  // 64 indiv (0..63) + 64x15 (64..1023) + 1 (1024)
static constexpr int kAudioCtxFrames  = 24;   // [1, 24, 129, 1]
static constexpr int kNumHeatmapCh    = 5;    // [1, 12, 12, 5]: bg + 4 vehicle classes
static constexpr int kNumAcousticSrcs = 6;    // moto, car, truck, heavy, background, unknown_residual

enum VehicleClass : uint8_t {
    kMotorcycle   = 0,
    kCar          = 1,
    kTruck        = 2,
    kHeavyVehicle = 3,
    kNumVehicleClasses = 4
};

// Section 13: Deterministic 1025 -> 129 frequency grouping (parity with suara_avnet_v7.py)
inline void groupFft1025To129(const float mag_1025[kNumFftBins], float out_129[kNumFreqGroups]) {
    for (int i = 0; i < 64; ++i) {
        out_129[i] = mag_1025[i];
    }
    for (int g = 0; g < 64; ++g) {
        float sum = 0.0f;
        const int base = 64 + g * 15;
        for (int k = 0; k < 15; ++k) sum += mag_1025[base + k];
        out_129[64 + g] = sum * (1.0f / 15.0f);
    }
    out_129[128] = mag_1025[1024];
}

// Section 13: Deterministic 129 -> 1025 mask expansion (preserves mixture consistency)
inline void expandMask129To1025(const float mask_129[kNumFreqGroups], float out_1025[kNumFftBins]) {
    for (int i = 0; i < 64; ++i) {
        out_1025[i] = mask_129[i];
    }
    for (int g = 0; g < 64; ++g) {
        const float val = mask_129[64 + g];
        const int base = 64 + g * 15;
        for (int k = 0; k < 15; ++k) out_1025[base + k] = val;
    }
    out_1025[1024] = mask_129[128];
}

inline const char* vehicleClassName(uint8_t id) {
    switch (id) {
        case kMotorcycle:   return "motorcycle";
        case kCar:          return "car";
        case kTruck:        return "truck";
        case kHeavyVehicle: return "heavy_vehicle";
        default:            return "unknown";
    }
}

struct CentroidDetection {
    uint8_t class_id = 0;
    uint8_t cx_grid  = 0; // FOMO-style 12x12 centroid grid X
    uint8_t cy_grid  = 0; // FOMO-style 12x12 centroid grid Y
    float confidence = 0.0f;
    uint16_t area_px = 0;
};

struct AvNetV7Output {
    static constexpr size_t kMaxDetections = 12;

    // 1. Visual detection head (FOMO-inspired centroid grid)
    uint8_t detection_count = 0;
    CentroidDetection detections[kMaxDetections]{};
    uint16_t class_counts[kNumVehicleClasses]{};

    // 2. Multi-label acoustic source probabilities (6 sources)
    float prob_motorcycle = 0.0f;
    float prob_car        = 0.0f;
    float prob_truck      = 0.0f;
    float prob_heavy      = 0.0f;
    float prob_background = 1.0f;
    float prob_unknown    = 0.0f;
    uint8_t active_acoustic_mask = 0; // bit0=moto, bit1=car, bit2=truck, bit3=heavy

    // 3. Class-conditioned selective reconstruction estimates (LAeq with source muted)
    float laeq_muted_motorcycle_db = 0.0f;
    float laeq_muted_car_db        = 0.0f;
    float laeq_muted_truck_db      = 0.0f;
    float laeq_muted_heavy_db      = 0.0f;

    // Runtime diagnostics
    uint32_t inference_us = 0;
    float measured_fps    = 0.0f;
    bool tflite_loaded    = false; // true once INT8 FlatBuffer is mounted & verified
};

class SuaraAvNetTinyV7 {
public:
    static constexpr int kGridW = 12;
    static constexpr int kGridH = 12;

    void reset() {
        bg_ready_ = false;
        frame_count_ = 0;
        last_frame_us_ = 0;
        ema_fps_ = 0.0f;
    }

    // Fast RGB565 direct inference (zero full-frame grayscale copy overhead, >=25-35 FPS)
    AvNetV7Output inferRgb565(const uint8_t* rgb565, int w, int h,
                              const suara_dsp::AcousticSnapshot& ac,
                              uint64_t now_us) {
        AvNetV7Output out{};
        out.tflite_loaded = false;

        if (last_frame_us_ > 0 && now_us > last_frame_us_) {
            const float inst_fps = 1e6f / static_cast<float>(now_us - last_frame_us_);
            ema_fps_ = (ema_fps_ <= 0.0f) ? inst_fps : (0.85f * ema_fps_ + 0.15f * inst_fps);
        }
        last_frame_us_ = now_us;
        out.measured_fps = ema_fps_;

        // --- Visual 12x12 FOMO-grid cell energy directly from big-endian RGB565 ---
        if (rgb565 && w >= kGridW && h >= kGridH) {
            const int cell_w = w / kGridW;
            const int cell_h = h / kGridH;
            const int step = (w >= 320) ? 4 : 2; // Stride 4 for QVGA -> <0.4 ms per frame

            for (int gy = 0; gy < kGridH; ++gy) {
                for (int gx = 0; gx < kGridW; ++gx) {
                    uint32_t sum = 0;
                    uint32_t cnt = 0;
                    const int y0 = gy * cell_h;
                    const int x0 = gx * cell_w;
                    for (int dy = 0; dy < cell_h; dy += step) {
                        const uint8_t* row = rgb565 + ((y0 + dy) * w + x0) * 2;
                        for (int dx = 0; dx < cell_w; dx += step) {
                            const uint8_t b0 = row[dx * 2];
                            const uint8_t b1 = row[dx * 2 + 1];
                            // RGB565 big-endian: R5(b0>>3), G6(((b0&7)<<3)|(b1>>5)), B5(b1&31)
                            const uint32_t r = (b0 & 0xF8u);
                            const uint32_t g = ((static_cast<uint32_t>(b0 & 0x07u) << 5) | ((b1 & 0xE0u) >> 3));
                            const uint32_t b = ((b1 & 0x1Fu) << 3);
                            sum += (r * 77u + g * 150u + b * 29u) >> 8;
                            ++cnt;
                        }
                    }
                    const uint8_t mean_luma = static_cast<uint8_t>(sum / (cnt ? cnt : 1u));
                    const int idx = gy * kGridW + gx;

                    if (!bg_ready_) {
                        bg_grid_[idx] = mean_luma;
                    } else {
                        const int diff = abs(static_cast<int>(mean_luma) - static_cast<int>(bg_grid_[idx]));
                        bg_grid_[idx] = static_cast<uint8_t>((bg_grid_[idx] * 15 + mean_luma) / 16);
                        if (diff > 20) {
                            if (out.detection_count < AvNetV7Output::kMaxDetections) {
                                uint8_t cls = kCar;
                                if (ac.lf_ratio_db > 7.0f && ac.laeq_1s_db > 68.0f) {
                                    cls = kHeavyVehicle;
                                } else if (ac.lf_ratio_db > 4.5f && ac.laeq_1s_db > 63.0f) {
                                    cls = kTruck;
                                } else if (ac.crest_db > 13.0f && ac.laeq_1s_db > 60.0f) {
                                    cls = kMotorcycle;
                                }
                                auto& det = out.detections[out.detection_count++];
                                det.class_id = cls;
                                det.cx_grid = static_cast<uint8_t>(gx);
                                det.cy_grid = static_cast<uint8_t>(gy);
                                det.confidence = fminf(0.95f, static_cast<float>(diff) / 64.0f);
                                det.area_px = static_cast<uint16_t>(cell_w * cell_h);
                                out.class_counts[cls]++;
                            }
                        }
                    }
                }
            }
            bg_ready_ = true;
            ++frame_count_;
        }

        fillAcousticHeads(out, ac);
        return out;
    }

    // Run lightweight FOMO-style 12x12 grid motion + audio-visual fusion step
    // Input: grayscale frame (width x height, e.g. 160x120 or 96x96) + acoustic snapshot
    AvNetV7Output infer(const uint8_t* gray, int w, int h,
                        const suara_dsp::AcousticSnapshot& ac,
                        uint64_t now_us) {
        AvNetV7Output out{};
        out.tflite_loaded = false;

        if (last_frame_us_ > 0 && now_us > last_frame_us_) {
            const float inst_fps = 1e6f / static_cast<float>(now_us - last_frame_us_);
            ema_fps_ = (ema_fps_ <= 0.0f) ? inst_fps : (0.85f * ema_fps_ + 0.15f * inst_fps);
        }
        last_frame_us_ = now_us;
        out.measured_fps = ema_fps_;

        // --- Visual 12x12 FOMO-grid cell energy ---
        if (gray && w >= kGridW && h >= kGridH) {
            const int cell_w = w / kGridW;
            const int cell_h = h / kGridH;
            uint16_t active_cells = 0;

            for (int gy = 0; gy < kGridH; ++gy) {
                for (int gx = 0; gx < kGridW; ++gx) {
                    uint32_t sum = 0;
                    const int y0 = gy * cell_h;
                    const int x0 = gx * cell_w;
                    for (int dy = 0; dy < cell_h; dy += 2) {
                        const uint8_t* row = gray + (y0 + dy) * w + x0;
                        for (int dx = 0; dx < cell_w; dx += 2) {
                            sum += row[dx];
                        }
                    }
                    const uint32_t samples = static_cast<uint32_t>(((cell_h + 1) / 2) * ((cell_w + 1) / 2));
                    const uint8_t mean_luma = static_cast<uint8_t>(sum / (samples ? samples : 1u));
                    const int idx = gy * kGridW + gx;

                    if (!bg_ready_) {
                        bg_grid_[idx] = mean_luma;
                    } else {
                        const int diff = abs(static_cast<int>(mean_luma) - static_cast<int>(bg_grid_[idx]));
                        // Slow background adaptation
                        bg_grid_[idx] = static_cast<uint8_t>((bg_grid_[idx] * 15 + mean_luma) / 16);
                        if (diff > 20) {
                            ++active_cells;
                            if (out.detection_count < AvNetV7Output::kMaxDetections) {
                                // Combine visual cell activity with acoustic spectral cues (not pixel size alone)
                                uint8_t cls = kCar;
                                if (ac.lf_ratio_db > 7.0f && ac.laeq_1s_db > 68.0f) {
                                    cls = kHeavyVehicle;
                                } else if (ac.lf_ratio_db > 4.5f && ac.laeq_1s_db > 63.0f) {
                                    cls = kTruck;
                                } else if (ac.crest_db > 13.0f && ac.laeq_1s_db > 60.0f) {
                                    cls = kMotorcycle;
                                }
                                auto& det = out.detections[out.detection_count++];
                                det.class_id = cls;
                                det.cx_grid = static_cast<uint8_t>(gx);
                                det.cy_grid = static_cast<uint8_t>(gy);
                                det.confidence = fminf(0.95f, static_cast<float>(diff) / 64.0f);
                                det.area_px = static_cast<uint16_t>(cell_w * cell_h);
                                out.class_counts[cls]++;
                            }
                        }
                    }
                }
            }
            bg_ready_ = true;
            ++frame_count_;
            (void)active_cells;
        }

        fillAcousticHeads(out, ac);
        return out;
    }

private:
    static void fillAcousticHeads(AvNetV7Output& out, const suara_dsp::AcousticSnapshot& ac) {
        // --- Acoustic multi-label activity & mixture-consistent selective LAeq estimate ---
        if (ac.valid && ac.signal_ok && ac.laeq_1s_db > 48.0f) {
            const float excess = fminf(1.0f, (ac.laeq_1s_db - 48.0f) / 35.0f);
            const float lf_norm = fminf(1.0f, fmaxf(0.0f, (ac.lf_ratio_db - 1.5f) / 10.0f));
            const float crest_norm = fminf(1.0f, fmaxf(0.0f, (ac.crest_db - 8.0f) / 12.0f));

            out.prob_heavy      = excess * lf_norm * 0.85f;
            out.prob_truck      = excess * lf_norm * 0.55f * (1.0f - 0.3f * lf_norm);
            out.prob_motorcycle = excess * crest_norm * 0.80f;
            out.prob_car        = excess * (1.0f - 0.4f * lf_norm) * 0.70f;
            out.prob_background = fmaxf(0.05f, 1.0f - excess);
            out.prob_unknown    = 0.08f * excess;
        } else {
            out.prob_background = 0.95f;
            out.prob_unknown    = 0.05f;
        }

        if (out.prob_motorcycle >= 0.35f) out.active_acoustic_mask |= (1u << kMotorcycle);
        if (out.prob_car        >= 0.35f) out.active_acoustic_mask |= (1u << kCar);
        if (out.prob_truck      >= 0.35f) out.active_acoustic_mask |= (1u << kTruck);
        if (out.prob_heavy      >= 0.35f) out.active_acoustic_mask |= (1u << kHeavyVehicle);

        // Mixture-consistent energy-ratio reconstruction estimates
        const float sum_p = out.prob_motorcycle + out.prob_car + out.prob_truck +
                            out.prob_heavy + out.prob_background + out.prob_unknown + 1e-6f;
        auto mutedLaeq = [&](float p_cls) -> float {
            const float frac_rem = fmaxf(0.05f, 1.0f - (p_cls / sum_p));
            return ac.laeq_1s_db + 10.0f * log10f(frac_rem);
        };
        out.laeq_muted_motorcycle_db = mutedLaeq(out.prob_motorcycle);
        out.laeq_muted_car_db        = mutedLaeq(out.prob_car);
        out.laeq_muted_truck_db      = mutedLaeq(out.prob_truck);
        out.laeq_muted_heavy_db      = mutedLaeq(out.prob_heavy);
    }
    uint8_t bg_grid_[kGridW * kGridH]{};
    bool bg_ready_ = false;
    uint32_t frame_count_ = 0;
    uint64_t last_frame_us_ = 0;
    float ema_fps_ = 0.0f;
};

} // namespace suara_ai
