#include "vision_classifier.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef ESP_PLATFORM
#include "esp_attr.h"
#include "esp_timer.h"
#else
#include <chrono>
#endif

#include "suara_vision_rf_model.h"

namespace suara {

namespace {

constexpr std::size_t kMaxUnionLabels = VisionWorkingBuffers::kMaxUnionLabels;
constexpr int kBackgroundScale = 64;  // Six fractional bits preserve subpixel-luma updates.

inline uint64_t vision_time_us() noexcept {
#ifdef ESP_PLATFORM
    return static_cast<uint64_t>(esp_timer_get_time());
#else
    using clock = std::chrono::steady_clock;
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(clock::now().time_since_epoch()).count());
#endif
}

inline uint8_t sobel_mag_u8(const uint8_t* img, uint16_t w, uint16_t x, uint16_t y) noexcept {
    const int r0 = static_cast<int>(y - 1) * w;
    const int r1 = static_cast<int>(y) * w;
    const int r2 = static_cast<int>(y + 1) * w;
    const int gx = -static_cast<int>(img[r0 + x - 1]) + static_cast<int>(img[r0 + x + 1])
                   - 2 * static_cast<int>(img[r1 + x - 1]) + 2 * static_cast<int>(img[r1 + x + 1])
                   - static_cast<int>(img[r2 + x - 1]) + static_cast<int>(img[r2 + x + 1]);
    const int gy = -static_cast<int>(img[r0 + x - 1]) - 2 * static_cast<int>(img[r0 + x]) - static_cast<int>(img[r0 + x + 1])
                   + static_cast<int>(img[r2 + x - 1]) + 2 * static_cast<int>(img[r2 + x]) + static_cast<int>(img[r2 + x + 1]);
    const int m = (std::abs(gx) + std::abs(gy)) >> 2;
    return static_cast<uint8_t>(m > 255 ? 255 : m);
}

void compute_edge_map(const uint8_t* gray, uint8_t* edge_out, uint16_t w, uint16_t h) noexcept {
    std::memset(edge_out, 0, static_cast<std::size_t>(w) * h);
    for (uint16_t y = 1; y + 1 < h; ++y) {
        for (uint16_t x = 1; x + 1 < w; ++x) {
            edge_out[static_cast<std::size_t>(y) * w + x] = sobel_mag_u8(gray, w, x, y);
        }
    }
}

void morph_erode_3x3(const uint8_t* src, uint8_t* dst, uint16_t w, uint16_t h, const VisionRoi& roi) noexcept {
    std::memset(dst, 0, static_cast<std::size_t>(w) * h);
    const uint16_t y0 = std::max<uint16_t>(1, roi.y);
    const uint16_t y1 = std::min<uint16_t>(static_cast<uint16_t>(h - 1), static_cast<uint16_t>(roi.y + roi.h));
    const uint16_t x0 = std::max<uint16_t>(1, roi.x);
    const uint16_t x1 = std::min<uint16_t>(static_cast<uint16_t>(w - 1), static_cast<uint16_t>(roi.x + roi.w));
    for (uint16_t y = y0; y < y1; ++y) {
        for (uint16_t x = x0; x < x1; ++x) {
            bool all_on = true;
            for (int dy = -1; dy <= 1 && all_on; ++dy) {
                const uint8_t* row = src + static_cast<std::size_t>(y + dy) * w;
                if (!row[x - 1] || !row[x] || !row[x + 1]) all_on = false;
            }
            dst[static_cast<std::size_t>(y) * w + x] = all_on ? 255u : 0u;
        }
    }
}

void morph_dilate_3x3(const uint8_t* src, uint8_t* dst, uint16_t w, uint16_t h, const VisionRoi& roi) noexcept {
    std::memset(dst, 0, static_cast<std::size_t>(w) * h);
    const uint16_t y0 = std::max<uint16_t>(1, roi.y);
    const uint16_t y1 = std::min<uint16_t>(static_cast<uint16_t>(h - 1), static_cast<uint16_t>(roi.y + roi.h));
    const uint16_t x0 = std::max<uint16_t>(1, roi.x);
    const uint16_t x1 = std::min<uint16_t>(static_cast<uint16_t>(w - 1), static_cast<uint16_t>(roi.x + roi.w));
    for (uint16_t y = y0; y < y1; ++y) {
        for (uint16_t x = x0; x < x1; ++x) {
            bool any_on = false;
            for (int dy = -1; dy <= 1 && !any_on; ++dy) {
                const uint8_t* row = src + static_cast<std::size_t>(y + dy) * w;
                if (row[x - 1] || row[x] || row[x + 1]) any_on = true;
            }
            dst[static_cast<std::size_t>(y) * w + x] = any_on ? 255u : 0u;
        }
    }
}

uint16_t uf_find(uint16_t* parent, uint16_t x) noexcept {
    while (parent[x] != x) {
        parent[x] = parent[parent[x]];
        x = parent[x];
    }
    return x;
}

void uf_union(uint16_t* parent, uint16_t a, uint16_t b) noexcept {
    const uint16_t ra = uf_find(parent, a);
    const uint16_t rb = uf_find(parent, b);
    if (ra != rb) {
        if (ra < rb) parent[rb] = ra;
        else parent[ra] = rb;
    }
}

}  // namespace

const VisionRfModelDescriptor* suara_get_default_vision_rf_model() noexcept {
    return &vision_model_data::kDescriptor;
}

static VisionWorkingBuffers* get_fallback_working_buffers() noexcept {
#ifdef ESP_PLATFORM
    static EXT_RAM_BSS_ATTR VisionWorkingBuffers s_fallback_buf{};
#else
    static VisionWorkingBuffers s_fallback_buf{};
#endif
    return &s_fallback_buf;
}

VisionClassifier::VisionClassifier(VisionWorkingBuffers* external_buffers) noexcept
    : buf_(external_buffers ? external_buffers : get_fallback_working_buffers()) {
    load_default_prototype_model();
    reset_background();
}

void VisionClassifier::set_model(const VisionRfModelDescriptor* model) noexcept {
    model_ = model;
}

void VisionClassifier::load_default_prototype_model() noexcept {
    model_ = suara_get_default_vision_rf_model();
}

void VisionClassifier::set_config(const VisionConfig& cfg) noexcept {
    config_ = cfg;
    if (config_.edge_scan_interval == 0) config_.edge_scan_interval = 1;
    config_.bg_alpha_num = std::min<uint8_t>(config_.bg_alpha_num, kBackgroundScale);
}

void VisionClassifier::reset_background() noexcept {
    VisionWorkingBuffers* b = buffers();
    std::memset(b->bg_model_q6, 0, sizeof(b->bg_model_q6));
    std::memset(b->bg_edge, 0, sizeof(b->bg_edge));
    std::memset(b->prev_frame, 0, sizeof(b->prev_frame));
    std::memset(b->fg_mask, 0, sizeof(b->fg_mask));
    std::memset(b->morph_tmp, 0, sizeof(b->morph_tmp));
    std::memset(b->label_map, 0, sizeof(b->label_map));
    bg_w_ = 0;
    bg_h_ = 0;
    bg_ready_ = false;
    frame_counter_ = 0;
}

bool VisionClassifier::initialize_background(const uint8_t* gray_frame, uint16_t width, uint16_t height) noexcept {
    if (!gray_frame || width == 0 || height == 0 || width > kVisionMaxWidth || height > kVisionMaxHeight) {
        return false;
    }
    VisionWorkingBuffers* b = buffers();
    const std::size_t n = static_cast<std::size_t>(width) * height;
    for (std::size_t i = 0; i < n; ++i) {
        b->bg_model_q6[i] = static_cast<uint16_t>(gray_frame[i] * kBackgroundScale);
    }
    std::memcpy(b->prev_frame, gray_frame, n);
    compute_edge_map(gray_frame, b->bg_edge, width, height);
    bg_w_ = width;
    bg_h_ = height;
    bg_ready_ = true;
    frame_counter_ = 0;
    return true;
}

bool VisionClassifier::downsample_2x2(const uint8_t* src_gray, uint16_t src_w, uint16_t src_h,
                                      uint8_t* dst_gray, uint16_t dst_w, uint16_t dst_h) noexcept {
    if (!src_gray || !dst_gray || src_w < 2 || src_h < 2) return false;
    if (dst_w != src_w / 2 || dst_h != src_h / 2) return false;
    for (uint16_t y = 0; y < dst_h; ++y) {
        const uint8_t* r0 = src_gray + static_cast<std::size_t>(2 * y) * src_w;
        const uint8_t* r1 = src_gray + static_cast<std::size_t>(2 * y + 1) * src_w;
        uint8_t* out = dst_gray + static_cast<std::size_t>(y) * dst_w;
        for (uint16_t x = 0; x < dst_w; ++x) {
            const uint32_t sx = static_cast<uint32_t>(2 * x);
            const uint32_t sum = r0[sx] + r0[sx + 1] + r1[sx] + r1[sx + 1];
            out[x] = static_cast<uint8_t>((sum + 2u) >> 2);
        }
    }
    return true;
}

bool VisionClassifier::extract_roi_features(const uint8_t* gray_frame,
                                            const uint8_t* fg_mask,
                                            uint16_t frame_w, uint16_t frame_h,
                                            const VisionRoi& roi,
                                            uint16_t bx, uint16_t by, uint16_t bw, uint16_t bh,
                                            uint32_t blob_area_px,
                                            float out_features[kVisionNumFeatures]) noexcept {
    if (!gray_frame || !fg_mask || !out_features || bw == 0 || bh == 0 || frame_w == 0 || frame_h == 0) {
        return false;
    }
    const uint16_t rw = roi.w > 0 ? roi.w : frame_w;
    const uint16_t rh = roi.h > 0 ? roi.h : frame_h;

    const float norm_w = static_cast<float>(bw) / static_cast<float>(rw);
    const float norm_h = static_cast<float>(bh) / static_cast<float>(rh);
    const float norm_a = (static_cast<float>(bw) * static_cast<float>(bh)) / (static_cast<float>(rw) * static_cast<float>(rh));
    const float aspect = std::min(static_cast<float>(bw) / static_cast<float>(bh), 6.0f);
    const float fill = std::min(static_cast<float>(blob_area_px) / static_cast<float>(static_cast<uint32_t>(bw) * bh), 1.0f);

    const uint16_t y_end = std::min<uint16_t>(frame_h, static_cast<uint16_t>(by + bh));
    const uint16_t x_end = std::min<uint16_t>(frame_w, static_cast<uint16_t>(bx + bw));
    const uint16_t mid_y = static_cast<uint16_t>(by + bh / 2);
    const uint16_t top_band_end = static_cast<uint16_t>(by + std::max<int>(1, static_cast<int>(bh * 0.35f)));
    const uint16_t bot_band_start = static_cast<uint16_t>(by + static_cast<int>(bh * 0.65f));

    uint32_t upper_fg = 0, lower_fg = 0;
    float top_w_sum = 0.0f, bot_w_sum = 0.0f;
    uint32_t top_rows = 0, bot_rows = 0;
    double int_sum = 0.0, int_sq_sum = 0.0;
    uint32_t int_cnt = 0;

    for (uint16_t y = by; y < y_end; ++y) {
        const uint8_t* mrow = fg_mask + static_cast<std::size_t>(y) * frame_w;
        const uint8_t* grow = gray_frame + static_cast<std::size_t>(y) * frame_w;
        uint32_t row_fg = 0;
        for (uint16_t x = bx; x < x_end; ++x) {
            if (mrow[x]) ++row_fg;
            const double pv = static_cast<double>(grow[x]);
            int_sum += pv;
            int_sq_sum += pv * pv;
            ++int_cnt;
        }
        if (y < mid_y) upper_fg += row_fg;
        else lower_fg += row_fg;
        if (y < top_band_end) { top_w_sum += static_cast<float>(row_fg); ++top_rows; }
        if (y >= bot_band_start) { bot_w_sum += static_cast<float>(row_fg); ++bot_rows; }
    }

    const uint32_t upper_tot = std::max<uint32_t>(1u, static_cast<uint32_t>(bw) * std::max<uint32_t>(1u, static_cast<uint32_t>(mid_y - by)));
    const uint32_t lower_tot = std::max<uint32_t>(1u, static_cast<uint32_t>(bw) * std::max<uint32_t>(1u, static_cast<uint32_t>(by + bh - mid_y)));
    const float upper_fill = static_cast<float>(upper_fg) / static_cast<float>(upper_tot);
    const float lower_fill = static_cast<float>(lower_fg) / static_cast<float>(lower_tot);
    const float mean_top_w = top_w_sum / static_cast<float>(std::max<uint32_t>(1u, top_rows));
    const float mean_bot_w = bot_w_sum / static_cast<float>(std::max<uint32_t>(1u, bot_rows));
    const float u2l_ratio = std::min(mean_top_w / (mean_bot_w + 1.0f), 2.0f);
    const float cy_norm = ((static_cast<float>(by) + 0.5f * static_cast<float>(bh)) - static_cast<float>(roi.y)) / static_cast<float>(rh);

    const double mean_px = int_cnt > 0 ? (int_sum / static_cast<double>(int_cnt)) : 0.0;
    const double var_px = int_cnt > 0 ? std::max(0.0, (int_sq_sum / static_cast<double>(int_cnt)) - mean_px * mean_px) : 0.0;
    const float mean_int = static_cast<float>(mean_px / 255.0);
    const float std_int = static_cast<float>(std::sqrt(var_px) / 255.0);

    // Exact Sobel + 6-bin HOG-lite matching train_vision_classifier.py
    double hog[6] = {};
    double mag_sum = 0.0, gx_sum = 0.0, gy_sum = 0.0;
    uint32_t edge_cnt = 0, pix_cnt = 0;

    const uint16_t sy0 = std::max<uint16_t>(1, by);
    const uint16_t sy1 = std::min<uint16_t>(static_cast<uint16_t>(frame_h - 1), y_end);
    const uint16_t sx0 = std::max<uint16_t>(1, bx);
    const uint16_t sx1 = std::min<uint16_t>(static_cast<uint16_t>(frame_w - 1), x_end);

    constexpr double kRadToDeg = 180.0 / 3.14159265358979323846;
    for (uint16_t y = sy0; y < sy1; ++y) {
        const uint8_t* r0 = gray_frame + static_cast<std::size_t>(y - 1) * frame_w;
        const uint8_t* r1 = gray_frame + static_cast<std::size_t>(y) * frame_w;
        const uint8_t* r2 = gray_frame + static_cast<std::size_t>(y + 1) * frame_w;
        for (uint16_t x = sx0; x < sx1; ++x) {
            const double gx = -static_cast<double>(r0[x - 1]) + static_cast<double>(r0[x + 1])
                              - 2.0 * static_cast<double>(r1[x - 1]) + 2.0 * static_cast<double>(r1[x + 1])
                              - static_cast<double>(r2[x - 1]) + static_cast<double>(r2[x + 1]);
            const double gy = -static_cast<double>(r0[x - 1]) - 2.0 * static_cast<double>(r0[x]) - static_cast<double>(r0[x + 1])
                              + static_cast<double>(r2[x - 1]) + 2.0 * static_cast<double>(r2[x]) + static_cast<double>(r2[x + 1]);
            double mag = std::sqrt(gx * gx + gy * gy) * 0.25;
            if (mag > 255.0) mag = 255.0;
            mag_sum += mag;
            if (mag > 36.0) ++edge_cnt;
            gx_sum += std::fabs(gx);
            gy_sum += std::fabs(gy);
            ++pix_cnt;

            double ang = std::atan2(gy, gx) * kRadToDeg;
            if (ang < 0.0) ang += 180.0;
            if (ang >= 180.0) ang -= 180.0;
            int bin = static_cast<int>(ang / 30.0);
            if (bin < 0) bin = 0;
            if (bin > 5) bin = 5;
            hog[bin] += mag;
        }
    }

    const float mean_mag = static_cast<float>((mag_sum / static_cast<double>(std::max<uint32_t>(1u, pix_cnt))) / 255.0);
    const float edge_dens = static_cast<float>(edge_cnt) / static_cast<float>(std::max<uint32_t>(1u, pix_cnt));
    const float horiz_frac = static_cast<float>(gy_sum / (gx_sum + gy_sum + 1e-6));

    double hog_sq = 1e-6;
    for (int b = 0; b < 6; ++b) hog_sq += hog[b] * hog[b];
    const double hog_inv = 1.0 / std::sqrt(hog_sq);

    out_features[0] = norm_w;
    out_features[1] = norm_h;
    out_features[2] = norm_a;
    out_features[3] = aspect;
    out_features[4] = fill;
    out_features[5] = upper_fill;
    out_features[6] = lower_fill;
    out_features[7] = u2l_ratio;
    out_features[8] = cy_norm;
    out_features[9] = mean_int;
    out_features[10] = std_int;
    out_features[11] = mean_mag;
    out_features[12] = edge_dens;
    out_features[13] = horiz_frac;
    for (int b = 0; b < 6; ++b) {
        out_features[14 + b] = static_cast<float>(hog[b] * hog_inv);
    }
    return true;
}

VehicleClass VisionClassifier::classify_features(const float features[kVisionNumFeatures],
                                                 float out_probs[kVisionNumClasses],
                                                 float& out_confidence) const noexcept {
    std::memset(out_probs, 0, sizeof(float) * kVisionNumClasses);
    out_confidence = 0.0f;

    if (!model_ || !model_->trees || !model_->nodes || !model_->leaf_probs_q8 || model_->num_trees == 0) {
        return VehicleClass::UNKNOWN;
    }

    const uint16_t n_trees = model_->num_trees;
    for (uint16_t t = 0; t < n_trees; ++t) {
        const VisionRfTreeSlice& slice = model_->trees[t];
        const VisionRfNode* nodes = model_->nodes + slice.node_offset;
        int32_t idx = 0;
        uint16_t guard = 0;
        while (idx >= 0 && static_cast<uint16_t>(idx) < slice.node_count && guard < 64) {
            const VisionRfNode& nd = nodes[idx];
            if (nd.feature_idx < 0) {
                if (nd.leaf_idx >= 0 && static_cast<uint32_t>(nd.leaf_idx) < model_->total_leaves) {
                    const uint8_t* q8 = model_->leaf_probs_q8 + static_cast<std::size_t>(nd.leaf_idx) * model_->num_classes;
                    for (std::size_t c = 0; c < kVisionNumClasses; ++c) {
                        out_probs[c] += static_cast<float>(q8[c]) * (1.0f / 255.0f);
                    }
                }
                break;
            }
            if (nd.feature_idx < static_cast<int16_t>(kVisionNumFeatures) && features[nd.feature_idx] <= nd.threshold) {
                idx = nd.left_child;
            } else {
                idx = nd.right_child;
            }
            ++guard;
        }
    }

    float sum = 0.0f;
    for (std::size_t c = 0; c < kVisionNumClasses; ++c) {
        out_probs[c] /= static_cast<float>(n_trees);
        sum += out_probs[c];
    }
    if (sum <= 1e-6f) {
        return VehicleClass::UNKNOWN;
    }

    std::size_t best_c = 0;
    float best_p = -1.0f;
    for (std::size_t c = 0; c < kVisionNumClasses; ++c) {
        out_probs[c] /= sum;
        if (out_probs[c] > best_p) {
            best_p = out_probs[c];
            best_c = c;
        }
    }
    out_confidence = best_p;
    if (best_p < config_.confidence_threshold) {
        return VehicleClass::UNKNOWN;
    }
    return static_cast<VehicleClass>(best_c);
}

std::size_t VisionClassifier::model_flash_bytes() const noexcept {
    return model_ ? static_cast<std::size_t>(model_->flash_bytes) : 0u;
}

VisionFrameResult VisionClassifier::process_frame(const uint8_t* gray_frame,
                                                  uint16_t width, uint16_t height,
                                                  uint64_t timestamp_us) noexcept {
    const uint64_t t_start = vision_time_us();
    VisionFrameResult res{};
    res.timestamp_us = timestamp_us;
    res.width = width;
    res.height = height;
    res.mode = config_.mode;
    res.model_status = model_ ? model_->provenance : VisionModelStatus::MODEL_NOT_INSTALLED;

    if (config_.mode == VisionOperatingMode::DISABLED ||
        !gray_frame || width == 0 || height == 0 ||
        width > kVisionMaxWidth || height > kVisionMaxHeight) {
        res.frame_valid = false;
        res.total_us = static_cast<uint32_t>(vision_time_us() - t_start);
        return res;
    }

    VisionWorkingBuffers* b = buffers();
    if (!bg_ready_ || bg_w_ != width || bg_h_ != height) {
        initialize_background(gray_frame, width, height);
        res.frame_valid = true;
        res.bg_initialized = true;
        res.total_us = static_cast<uint32_t>(vision_time_us() - t_start);
        return res;
    }

    ++frame_counter_;
    res.frame_valid = true;
    res.bg_initialized = true;

    // Clamp ROI safely inside frame bounds
    VisionRoi roi = config_.roi;
    if (roi.x >= width) roi.x = 0;
    if (roi.y >= height) roi.y = 0;
    if (roi.w == 0 || roi.x + roi.w > width) roi.w = static_cast<uint16_t>(width - roi.x);
    if (roi.h == 0 || roi.y + roi.h > height) roi.h = static_cast<uint16_t>(height - roi.y);

    // Stage 1: Hybrid Foreground Mask (BgSub + FrameDiff + Periodic Stationary Edge Scan)
    const bool run_edge_scan = (frame_counter_ % config_.edge_scan_interval) == 0;
    res.edge_scan_executed = run_edge_scan;

    std::memset(b->fg_mask, 0, static_cast<std::size_t>(width) * height);
    const uint16_t y_end = static_cast<uint16_t>(roi.y + roi.h);
    const uint16_t x_end = static_cast<uint16_t>(roi.x + roi.w);

    for (uint16_t y = roi.y; y < y_end; ++y) {
        const std::size_t row_off = static_cast<std::size_t>(y) * width;
        for (uint16_t x = roi.x; x < x_end; ++x) {
            const std::size_t p = row_off + x;
            const int cur = static_cast<int>(gray_frame[p]);
            const int background = b->bg_model_q6[p];
            const int bg = background / kBackgroundScale;
            const int prev = static_cast<int>(b->prev_frame[p]);

            const int d_bg = std::abs(cur - bg);
            const int d_prev = std::abs(cur - prev);
            bool is_fg = (d_bg > config_.bg_diff_threshold) || (d_prev > config_.frame_diff_threshold);

            if (!is_fg && run_edge_scan && y > 0 && y + 1 < height && x > 0 && x + 1 < width) {
                const uint8_t cur_e = sobel_mag_u8(gray_frame, width, x, y);
                const int d_edge = static_cast<int>(cur_e) - static_cast<int>(b->bg_edge[p]);
                if (d_edge > config_.edge_diff_threshold) {
                    is_fg = true;
                    // Bridge thin 1-2 px Sobel edge contours into 3x3 support so opening preserves stationary objects
                    for (int dy = -1; dy <= 1; ++dy) {
                        const std::size_t nr = static_cast<std::size_t>(static_cast<int>(y) + dy) * width;
                        b->fg_mask[nr + x - 1] = 255u;
                        b->fg_mask[nr + x] = 255u;
                        b->fg_mask[nr + x + 1] = 255u;
                    }
                }
            }

            if (is_fg) {
                b->fg_mask[p] = 255u;
            } else if (!b->fg_mask[p]) {
                // Slow background adaptation ONLY on non-foreground pixels (preserves stationary vehicles!)
                const int error = cur * kBackgroundScale - background;
                b->bg_model_q6[p] = static_cast<uint16_t>(background + error * config_.bg_alpha_num / kBackgroundScale);
            }
        }
    }
    std::memcpy(b->prev_frame, gray_frame, static_cast<std::size_t>(width) * height);
    const uint64_t t_pre = vision_time_us();
    res.preprocess_us = static_cast<uint32_t>(t_pre - t_start);

    // Stage 2: Morphological Opening + Closing to suppress salt-and-pepper noise & bridge gaps
    if (config_.enable_morphology) {
        morph_erode_3x3(b->fg_mask, b->morph_tmp, width, height, roi);
        morph_dilate_3x3(b->morph_tmp, b->fg_mask, width, height, roi);
        morph_dilate_3x3(b->fg_mask, b->morph_tmp, width, height, roi);
        morph_erode_3x3(b->morph_tmp, b->fg_mask, width, height, roi);
    }

    // Stage 3: 4-Connected Component Labeling (Union-Find, bounded static table)
    std::memset(b->label_map, 0, static_cast<std::size_t>(width) * height * sizeof(uint16_t));
    auto& parent = b->parent;
    for (std::size_t i = 0; i < kMaxUnionLabels; ++i) parent[i] = static_cast<uint16_t>(i);
    uint16_t next_label = 1;

    for (uint16_t y = roi.y; y < y_end; ++y) {
        const std::size_t row = static_cast<std::size_t>(y) * width;
        const std::size_t prow = y > 0 ? static_cast<std::size_t>(y - 1) * width : 0;
        for (uint16_t x = roi.x; x < x_end; ++x) {
            if (!b->fg_mask[row + x]) continue;
            const uint16_t left_l = (x > roi.x) ? b->label_map[row + x - 1] : 0;
            const uint16_t up_l = (y > roi.y) ? b->label_map[prow + x] : 0;
            if (left_l == 0 && up_l == 0) {
                if (next_label < kMaxUnionLabels) {
                    b->label_map[row + x] = next_label++;
                }
            } else if (left_l != 0 && up_l == 0) {
                b->label_map[row + x] = left_l;
            } else if (left_l == 0 && up_l != 0) {
                b->label_map[row + x] = up_l;
            } else {
                const uint16_t mn = left_l < up_l ? left_l : up_l;
                b->label_map[row + x] = mn;
                uf_union(parent, left_l, up_l);
            }
        }
    }

    using BlobAccum = VisionWorkingBuffers::BlobAccum;
    auto& blobs = b->blobs;
    std::fill_n(blobs, next_label, BlobAccum{0xFFFF, 0xFFFF, 0, 0, 0, 0});
    for (uint16_t y = roi.y; y < y_end; ++y) {
        const std::size_t row = static_cast<std::size_t>(y) * width;
        for (uint16_t x = roi.x; x < x_end; ++x) {
            const uint16_t lbl = b->label_map[row + x];
            if (lbl == 0) continue;
            const uint16_t root = uf_find(parent, lbl);
            BlobAccum& ba = blobs[root];
            if (x < ba.min_x) ba.min_x = x;
            if (x > ba.max_x) ba.max_x = x;
            if (y < ba.min_y) ba.min_y = y;
            if (y > ba.max_y) ba.max_y = y;
            ba.area++;
            if (std::abs(static_cast<int>(gray_frame[row + x]) - b->bg_model_q6[row + x] / kBackgroundScale) > config_.bg_diff_threshold) {
                ba.moving_px++;
            }
        }
    }

    // Collect valid candidate blobs sorted by area descending (cap at kVisionMaxDetections)
    auto& valid_roots = b->valid_roots;
    std::size_t valid_cnt = 0;
    for (uint16_t i = 1; i < next_label; ++i) {
        const BlobAccum& ba = blobs[i];
        if (ba.area < config_.min_blob_area_px || ba.area > config_.max_blob_area_px) continue;
        const uint16_t bw = static_cast<uint16_t>(ba.max_x - ba.min_x + 1);
        const uint16_t bh = static_cast<uint16_t>(ba.max_y - ba.min_y + 1);
        if (bw < 4 || bh < 4) continue;
        const float asp = static_cast<float>(bw) / static_cast<float>(bh);
        if (asp < config_.min_aspect_ratio || asp > config_.max_aspect_ratio) continue;
        valid_roots[valid_cnt++] = i;
    }
    std::sort(valid_roots, valid_roots + valid_cnt, [&](uint16_t a, uint16_t c) {
        return blobs[a].area > blobs[c].area;
    });
    const uint64_t t_det = vision_time_us();
    res.detect_us = static_cast<uint32_t>(t_det - t_pre);

    // Stage 4: Feature Extraction + Native C++ 4-Class RF Classification (or PRESENCE_COUNT_ONLY fallback)
    const bool allow_classify = (config_.mode == VisionOperatingMode::HYBRID_CLASSIFIED) && (model_ != nullptr);
    const std::size_t emit_cnt = std::min(valid_cnt, kVisionMaxDetections);

    for (std::size_t k = 0; k < emit_cnt; ++k) {
        const BlobAccum& ba = blobs[valid_roots[k]];
        VisionDetection det{};
        det.x = ba.min_x;
        det.y = ba.min_y;
        det.w = static_cast<uint16_t>(ba.max_x - ba.min_x + 1);
        det.h = static_cast<uint16_t>(ba.max_y - ba.min_y + 1);
        det.cx = static_cast<float>(det.x) + 0.5f * static_cast<float>(det.w);
        det.cy = static_cast<float>(det.y) + 0.5f * static_cast<float>(det.h);
        det.area_px = ba.area;
        det.fill_ratio = static_cast<float>(ba.area) / static_cast<float>(static_cast<uint32_t>(det.w) * det.h);
        det.stationary_candidate = run_edge_scan && (ba.moving_px < (ba.area / 2));

        float feats[kVisionNumFeatures] = {};
        if (extract_roi_features(gray_frame, b->fg_mask, width, height, roi, det.x, det.y, det.w, det.h, det.area_px, feats)) {
            det.edge_density = feats[12];
            if (allow_classify) {
                det.label = classify_features(feats, det.class_probs, det.confidence);
                det.classified = true;
            } else {
                // Explicit PRESENCE_COUNT_ONLY or MODEL_NOT_INSTALLED fallback
                det.label = VehicleClass::UNKNOWN;
                det.confidence = 0.0f;
                det.classified = false;
            }
        }
        res.detections[res.detection_count++] = det;
    }

    const uint64_t t_end = vision_time_us();
    res.classify_us = static_cast<uint32_t>(t_end - t_det);
    res.total_us = static_cast<uint32_t>(t_end - t_start);
    return res;
}

}  // namespace suara
