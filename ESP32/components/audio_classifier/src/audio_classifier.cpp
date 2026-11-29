#include "audio_classifier.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef ESP_PLATFORM
#include "esp_timer.h"
#else
#include <chrono>
#endif

#include "suara_audio_rf_model.h"

namespace suara {

namespace {

inline uint64_t monotonic_time_us() noexcept {
#ifdef ESP_PLATFORM
    return static_cast<uint64_t>(esp_timer_get_time());
#else
    using clock = std::chrono::steady_clock;
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(clock::now().time_since_epoch()).count());
#endif
}

inline float clampf(float v, float lo, float hi) noexcept {
    if (!std::isfinite(v)) return lo;
    return v < lo ? lo : (v > hi ? hi : v);
}

inline float safe_band_mean(const float band_db[kAudioNumOctaveBands],
                            const bool band_valid[kAudioNumOctaveBands],
                            std::size_t a,
                            std::size_t b,
                            float fallback) noexcept {
    float sum = 0.0f;
    std::size_t cnt = 0;
    for (std::size_t i = a; i <= b && i < kAudioNumOctaveBands; ++i) {
        if (band_valid[i] && std::isfinite(band_db[i])) {
            sum += band_db[i];
            ++cnt;
        }
    }
    return cnt > 0 ? (sum / static_cast<float>(cnt)) : fallback;
}

}  // namespace

const AudioRfModelDescriptor* suara_get_default_audio_rf_model() noexcept {
    return &audio_model_data::kDescriptor;
}

AudioClassifier::AudioClassifier() noexcept {
    load_default_prototype_model();
}

void AudioClassifier::set_model(const AudioRfModelDescriptor* model) noexcept {
    model_ = model;
    reset_smoothing();
}

void AudioClassifier::load_default_prototype_model() noexcept {
    model_ = suara_get_default_audio_rf_model();
    reset_smoothing();
}

void AudioClassifier::set_config(const AudioClassifierConfig& cfg) noexcept {
    config_ = cfg;
    config_.smoothing_alpha = clampf(config_.smoothing_alpha, 0.05f, 1.0f);
    config_.confidence_threshold = clampf(config_.confidence_threshold, 0.05f, 0.99f);
    config_.ambiguity_margin = clampf(config_.ambiguity_margin, 0.01f, 0.50f);
    config_.multilabel_threshold = clampf(config_.multilabel_threshold, 0.05f, 0.90f);
}

void AudioClassifier::reset_smoothing() noexcept {
    std::memset(smoothed_probs_, 0, sizeof(smoothed_probs_));
    smoothing_initialized_ = false;
}

std::size_t AudioClassifier::model_flash_bytes() const noexcept {
    return model_ ? static_cast<std::size_t>(model_->flash_bytes) : 0u;
}

bool AudioClassifier::extract_features(const AudioFeatureInput& input,
                                       float out_features[kAudioNumFeatures]) noexcept {
    if (!input.valid || !out_features) {
        return false;
    }
    if (!std::isfinite(input.laeq_1s) || !std::isfinite(input.lzeq_1s) || !std::isfinite(input.lceq_1s)) {
        return false;
    }

    // Core reference mean across validated 63 Hz .. 8 kHz bands (indices 5..26)
    float core_sum = 0.0f;
    float core_max = -200.0f;
    std::size_t core_cnt = 0;
    for (std::size_t i = 5; i <= 26; ++i) {
        if (input.band_valid[i] && std::isfinite(input.band_db[i])) {
            const float v = input.band_db[i];
            core_sum += v;
            if (v > core_max) core_max = v;
            ++core_cnt;
        }
    }
    if (core_cnt < 8) {
        return false;
    }
    const float core_mean = core_sum / static_cast<float>(core_cnt);

    float core_var = 0.0f;
    for (std::size_t i = 5; i <= 26; ++i) {
        if (input.band_valid[i] && std::isfinite(input.band_db[i])) {
            const float d = input.band_db[i] - core_mean;
            core_var += d * d;
        }
    }
    const float core_std = std::sqrt(core_var / static_cast<float>(core_cnt));

    auto rel_band = [&](std::size_t a, std::size_t b) noexcept -> float {
        const float m = safe_band_mean(input.band_db, input.band_valid, a, b, core_mean);
        return clampf(m - core_mean, -40.0f, 40.0f);
    };

    const float hi_mid = safe_band_mean(input.band_db, input.band_valid, 16, 26, core_mean);
    const float lo_bass = safe_band_mean(input.band_db, input.band_valid, 5, 11, core_mean);

    // Exact 1-to-1 match with train_audio_classifiers.py FEATURE_NAMES_AB[0..23]
    out_features[0] = rel_band(0, 4);
    out_features[1] = rel_band(5, 8);
    out_features[2] = rel_band(9, 11);
    out_features[3] = rel_band(12, 14);
    out_features[4] = rel_band(15, 17);
    out_features[5] = rel_band(18, 20);
    out_features[6] = rel_band(21, 23);
    out_features[7] = rel_band(24, 26);
    out_features[8] = rel_band(27, 30);
    out_features[9] = clampf(hi_mid - lo_bass, -50.0f, 50.0f);
    out_features[10] = clampf(core_max - core_mean, 0.0f, 45.0f);
    out_features[11] = clampf(core_std, 0.0f, 35.0f);

    const float lf_ratio = std::isfinite(input.lf_ratio_db) ? input.lf_ratio_db : (input.lceq_1s - input.laeq_1s);
    const float crest = std::isfinite(input.crest_factor_db) ? input.crest_factor_db : (input.lc_peak - input.lceq_1s);
    out_features[12] = clampf(lf_ratio, -15.0f, 35.0f);
    out_features[13] = clampf(crest, 0.0f, 35.0f);
    out_features[14] = clampf(input.temporal_modulation_db, 0.0f, 25.0f);
    out_features[15] = clampf(input.laf_max - input.laeq_1s, -5.0f, 30.0f);

    out_features[16] = std::log10(std::max(input.spectral_centroid_hz, 20.0f));
    out_features[17] = std::log10(std::max(input.spectral_bandwidth_hz, 10.0f));
    out_features[18] = std::log10(std::max(input.spectral_rolloff85_hz, 20.0f));
    out_features[19] = clampf(input.spectral_flatness, 0.0f, 1.0f);
    out_features[20] = clampf(input.spectral_flux, 0.0f, 10.0f);
    out_features[21] = clampf(input.spectral_entropy, 0.0f, 1.0f);
    out_features[22] = clampf(input.tonal_prominence_db, 0.0f, 40.0f);
    out_features[23] = clampf(input.harmonic_ratio, 0.0f, 1.0f);

    for (std::size_t i = 0; i < kAudioNumFeatures; ++i) {
        if (!std::isfinite(out_features[i])) {
            return false;
        }
    }
    return true;
}

void AudioClassifier::run_rf_inference(const float features[kAudioNumFeatures],
                                       float out_probs[kAudioNumClasses]) const noexcept {
    std::memset(out_probs, 0, sizeof(float) * kAudioNumClasses);
    if (!model_ || !model_->trees || !model_->nodes || !model_->leaf_probs_q8 || model_->num_trees == 0) {
        out_probs[static_cast<std::size_t>(AudioClass::UNKNOWN)] = 1.0f;
        return;
    }

    const uint16_t n_trees = model_->num_trees;
    const uint16_t n_cls = model_->num_classes <= kAudioNumClasses ? model_->num_classes : static_cast<uint16_t>(kAudioNumClasses);

    for (uint16_t t = 0; t < n_trees; ++t) {
        const AudioRfTreeSlice& slice = model_->trees[t];
        const AudioRfNode* tree_nodes = model_->nodes + slice.node_offset;
        int32_t idx = 0;
        uint16_t guard = 0;
        while (idx >= 0 && static_cast<uint16_t>(idx) < slice.node_count && guard < 64) {
            const AudioRfNode& nd = tree_nodes[idx];
            if (nd.feature_idx < 0) {
                if (nd.leaf_idx >= 0 && static_cast<uint32_t>(nd.leaf_idx) < model_->total_leaves) {
                    const uint8_t* q8 = model_->leaf_probs_q8 + static_cast<std::size_t>(nd.leaf_idx) * model_->num_classes;
                    for (uint16_t c = 0; c < n_cls; ++c) {
                        out_probs[c] += static_cast<float>(q8[c]) * (1.0f / 255.0f);
                    }
                }
                break;
            }
            const int16_t f = nd.feature_idx;
            if (f < static_cast<int16_t>(kAudioNumFeatures) && features[f] <= nd.threshold) {
                idx = nd.left_child;
            } else {
                idx = nd.right_child;
            }
            ++guard;
        }
    }

    float sum = 0.0f;
    for (std::size_t c = 0; c < kAudioNumClasses; ++c) {
        out_probs[c] /= static_cast<float>(n_trees);
        sum += out_probs[c];
    }
    if (sum > 1e-6f) {
        for (std::size_t c = 0; c < kAudioNumClasses; ++c) {
            out_probs[c] /= sum;
        }
    } else {
        out_probs[static_cast<std::size_t>(AudioClass::UNKNOWN)] = 1.0f;
    }
}

void AudioClassifier::run_rule_inference(const AudioFeatureInput&,
                                         const float f[kAudioNumFeatures],
                                         float out_probs[kAudioNumClasses]) const noexcept {
    for (std::size_t c = 0; c < kAudioNumClasses; ++c) {
        out_probs[c] = 0.05f;
    }
    const float sub = f[0], low = f[1], upb = f[2], lmid = f[3], mid = f[4], umid = f[5];
    const float brill = f[7], slope = f[9], lf_rat = f[12], crest = f[13], tmod = f[14], burst = f[15];
    const float lcent = f[16], lroll = f[18], flat = f[19], flux = f[20], tonal = f[22], harm = f[23];

    if (sub > 6.0f && lf_rat > 8.5f && lroll < 2.9f) out_probs[static_cast<std::size_t>(AudioClass::WIND)] += 2.6f;
    if (low > 5.0f && lf_rat > 4.0f && sub > 1.0f) out_probs[static_cast<std::size_t>(AudioClass::HEAVY_VEHICLE)] += 2.1f;
    if (brill > 2.0f && lcent > 3.2f && lf_rat < 2.5f && tmod < 2.2f) out_probs[static_cast<std::size_t>(AudioClass::RAIN)] += 2.6f;
    if (tonal > 12.0f && flux > 0.14f && (mid > 3.0f || umid > 3.0f)) out_probs[static_cast<std::size_t>(AudioClass::SIREN)] += 2.5f;
    if (tonal > 12.0f && (lmid > 3.0f || mid > 3.0f) && flat < 0.08f && harm > 0.35f) out_probs[static_cast<std::size_t>(AudioClass::VEHICLE_HORN)] += 2.3f;
    if (crest > 16.5f && burst > 2.2f) out_probs[static_cast<std::size_t>(AudioClass::CONSTRUCTION)] += 2.7f;
    if (tmod < 1.1f && tonal > 10.0f && crest < 14.0f && lf_rat > 1.5f) out_probs[static_cast<std::size_t>(AudioClass::MACHINERY)] += 2.2f;
    if (tmod > 2.4f && (lmid > 2.0f || mid > 2.0f || umid > 2.0f) && lf_rat < 4.5f && tonal < 16.0f) out_probs[static_cast<std::size_t>(AudioClass::HUMAN_SPEECH)] += 2.2f;
    if ((upb > 3.0f || lmid > 3.0f) && harm > 0.25f && tmod > 0.9f && lf_rat < 6.5f) out_probs[static_cast<std::size_t>(AudioClass::MOTORCYCLE)] += 1.8f;
    if ((mid > 2.0f || umid > 2.0f) && tonal < 12.0f && tmod > 0.7f && lf_rat < 5.0f) out_probs[static_cast<std::size_t>(AudioClass::CAR)] += 1.9f;
    if (tmod < 0.9f && tonal < 10.0f && slope < -2.0f && crest < 14.5f) out_probs[static_cast<std::size_t>(AudioClass::BACKGROUND_NOISE)] += 2.2f;

    float sum = 0.0f;
    for (std::size_t c = 0; c < kAudioNumClasses; ++c) sum += out_probs[c];
    for (std::size_t c = 0; c < kAudioNumClasses; ++c) out_probs[c] /= sum;
}

AudioClassificationResult AudioClassifier::classify(const AudioFeatureInput& input) noexcept {
    const uint64_t t0 = monotonic_time_us();
    AudioClassificationResult res{};
    res.timestamp_us = input.timestamp_us;
    res.quality_flags_passthrough = input.quality_flags;
    res.per_class_spl_estimated = false;
    res.backend_used = config_.backend;

    if (config_.backend == AudioClassifierBackend::DISABLED) {
        res.valid = false;
        res.model_status = model_ ? model_->provenance : AudioModelStatus::MODEL_NOT_INSTALLED;
        res.predicted_class = AudioClass::UNKNOWN;
        res.inference_time_us = static_cast<uint32_t>(monotonic_time_us() - t0);
        return res;
    }

    if (config_.backend == AudioClassifierBackend::RANDOM_FOREST_NATIVE && model_ == nullptr) {
        res.valid = false;
        res.model_status = AudioModelStatus::MODEL_NOT_INSTALLED;
        res.predicted_class = AudioClass::UNKNOWN;
        res.low_confidence = true;
        res.inference_time_us = static_cast<uint32_t>(monotonic_time_us() - t0);
        return res;
    }

    float features[kAudioNumFeatures] = {};
    if (!extract_features(input, features)) {
        res.valid = false;
        res.model_status = model_ ? model_->provenance : AudioModelStatus::MODEL_NOT_INSTALLED;
        res.predicted_class = AudioClass::UNKNOWN;
        res.low_confidence = true;
        res.inference_time_us = static_cast<uint32_t>(monotonic_time_us() - t0);
        return res;
    }

    float raw_probs[kAudioNumClasses] = {};
    if (config_.backend == AudioClassifierBackend::RANDOM_FOREST_NATIVE) {
        run_rf_inference(features, raw_probs);
        res.model_status = model_->provenance;
    } else {
        run_rule_inference(input, features, raw_probs);
        res.model_status = AudioModelStatus::SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED;
    }

    // Temporal smoothing (exponential moving average over probability simplex)
    if (config_.enable_temporal_smoothing && smoothing_initialized_) {
        const float a = config_.smoothing_alpha;
        const float b = 1.0f - a;
        float sum = 0.0f;
        for (std::size_t c = 0; c < kAudioNumClasses; ++c) {
            smoothed_probs_[c] = a * raw_probs[c] + b * smoothed_probs_[c];
            sum += smoothed_probs_[c];
        }
        if (sum > 1e-6f) {
            for (std::size_t c = 0; c < kAudioNumClasses; ++c) smoothed_probs_[c] /= sum;
        }
    } else {
        std::memcpy(smoothed_probs_, raw_probs, sizeof(smoothed_probs_));
        smoothing_initialized_ = true;
    }

    std::memcpy(res.class_probs, smoothed_probs_, sizeof(res.class_probs));

    // Rank top-3 classes
    std::size_t order[kAudioNumClasses];
    for (std::size_t i = 0; i < kAudioNumClasses; ++i) order[i] = i;
    std::sort(order, order + kAudioNumClasses, [&](std::size_t lhs, std::size_t rhs) {
        return res.class_probs[lhs] > res.class_probs[rhs];
    });

    for (std::size_t k = 0; k < 3; ++k) {
        res.top3[k].label = static_cast<AudioClass>(order[k]);
        res.top3[k].probability = res.class_probs[order[k]];
    }

    float raw_best = 0.0f;
    for (std::size_t c = 0; c < kAudioNumClasses; ++c) {
        if (raw_probs[c] > raw_best) raw_best = raw_probs[c];
    }
    res.raw_confidence = raw_best;
    res.confidence = res.top3[0].probability;

    // Multilabel / overlapping source mask
    uint16_t mask = 0;
    std::size_t active_known = 0;
    for (std::size_t c = 0; c < kAudioNumClasses; ++c) {
        if (res.class_probs[c] >= config_.multilabel_threshold) {
            mask |= static_cast<uint16_t>(1u << c);
            if (c != static_cast<std::size_t>(AudioClass::UNKNOWN)) {
                ++active_known;
            }
        }
    }
    res.active_classes_mask = mask;

    // Low-confidence / unknown-class rejection & ambiguity flag
    const float margin = res.top3[0].probability - res.top3[1].probability;
    res.ambiguous = (margin < config_.ambiguity_margin) || (active_known >= 2);
    if (res.confidence < config_.confidence_threshold) {
        res.predicted_class = AudioClass::UNKNOWN;
        res.low_confidence = true;
    } else {
        res.predicted_class = res.top3[0].label;
        res.low_confidence = (res.predicted_class == AudioClass::UNKNOWN);
    }

    res.valid = true;
    res.inference_time_us = static_cast<uint32_t>(monotonic_time_us() - t0);
    return res;
}

}  // namespace suara
