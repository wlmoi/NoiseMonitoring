#pragma once

#include <cstddef>
#include <cstdint>

namespace suara {

constexpr std::size_t kVisionNumClasses = 4;
constexpr std::size_t kVisionNumClassesWithUnknown = 5;
constexpr std::size_t kVisionNumFeatures = 20;
constexpr std::size_t kVisionMaxWidth = 160;
constexpr std::size_t kVisionMaxHeight = 120;
constexpr std::size_t kVisionMaxPixels = kVisionMaxWidth * kVisionMaxHeight;
constexpr std::size_t kVisionMaxDetections = 16;

// Target 4-class traffic vehicle schema (+ explicit UNKNOWN for fallback/low-confidence)
enum class VehicleClass : uint8_t {
    MOTORCYCLE = 0,
    CAR = 1,
    VAN = 2,
    HEAVY_VEHICLE = 3,
    UNKNOWN = 4
};

enum class VisionOperatingMode : uint8_t {
    HYBRID_CLASSIFIED = 0,     // BgSub + FrameDiff + EdgeScan + Blob + Native RF Classifier
    PRESENCE_COUNT_ONLY = 1,   // Uncalibrated/untrained fallback: presence & blob count only
    DISABLED = 2
};

enum class VisionModelStatus : uint8_t {
    MODEL_NOT_INSTALLED = 0,
    SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED = 1,
    FIELD_TRAINED_PROVISIONAL = 2,
    FIELD_VALIDATED = 3
};

inline const char* vehicle_class_name(VehicleClass c) noexcept {
    switch (c) {
        case VehicleClass::MOTORCYCLE: return "motorcycle";
        case VehicleClass::CAR: return "car";
        case VehicleClass::VAN: return "van";
        case VehicleClass::HEAVY_VEHICLE: return "heavy_vehicle";
        case VehicleClass::UNKNOWN:
        default: return "unknown";
    }
}

inline const char* vision_mode_name(VisionOperatingMode m) noexcept {
    switch (m) {
        case VisionOperatingMode::HYBRID_CLASSIFIED: return "HYBRID_CLASSIFIED";
        case VisionOperatingMode::PRESENCE_COUNT_ONLY: return "PRESENCE_COUNT_ONLY";
        case VisionOperatingMode::DISABLED: return "DISABLED";
        default: return "DISABLED";
    }
}

inline const char* vision_model_status_name(VisionModelStatus s) noexcept {
    switch (s) {
        case VisionModelStatus::MODEL_NOT_INSTALLED: return "MODEL_NOT_INSTALLED";
        case VisionModelStatus::SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED: return "SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED";
        case VisionModelStatus::FIELD_TRAINED_PROVISIONAL: return "FIELD_TRAINED_PROVISIONAL";
        case VisionModelStatus::FIELD_VALIDATED: return "FIELD_VALIDATED";
        default: return "MODEL_NOT_INSTALLED";
    }
}

struct VisionRoi {
    uint16_t x = 0;
    uint16_t y = 0;
    uint16_t w = kVisionMaxWidth;
    uint16_t h = kVisionMaxHeight;
};

// Compact Flash-resident RF node for 4-class vehicle ROI classifier (12 bytes)
struct VisionRfNode {
    int16_t feature_idx;  // >= 0 split; -1 leaf
    int16_t left_child;
    int16_t right_child;
    int16_t leaf_idx;
    float threshold;
};

struct VisionRfTreeSlice {
    uint32_t node_offset;
    uint16_t node_count;
    uint16_t max_depth;
};

struct VisionRfModelDescriptor {
    const char* model_id;
    const char* version;
    VisionModelStatus provenance;
    uint16_t num_trees;
    uint16_t num_features;
    uint16_t num_classes;
    uint32_t total_nodes;
    uint32_t total_leaves;
    const VisionRfTreeSlice* trees;
    const VisionRfNode* nodes;
    const uint8_t* leaf_probs_q8;  // leaf_probs_q8[leaf_idx * 4 + c] in [0..255]
    uint32_t flash_bytes;
};

struct VisionConfig {
    VisionOperatingMode mode = VisionOperatingMode::HYBRID_CLASSIFIED;
    VisionRoi roi{8, 12, 144, 100};
    uint8_t bg_diff_threshold = 22;        // |I - BG| threshold
    uint8_t frame_diff_threshold = 18;     // |I - prev| threshold
    uint8_t edge_diff_threshold = 28;      // Periodic stationary-vehicle gradient diff threshold
    uint8_t bg_alpha_num = 1;              // Running average alpha = num / 64 (slow adaptation)
    uint8_t edge_scan_interval = 5;        // Run full-region Sobel edge scan every N frames
    uint16_t min_blob_area_px = 45;        // Noise floor rejection
    uint16_t max_blob_area_px = 9600;      // Reject global lighting flash (>50% frame)
    float min_aspect_ratio = 0.25f;
    float max_aspect_ratio = 5.0f;
    float confidence_threshold = 0.45f;    // Below this -> UNKNOWN
    bool enable_morphology = true;
};

struct VisionDetection {
    uint16_t x = 0;
    uint16_t y = 0;
    uint16_t w = 0;
    uint16_t h = 0;
    float cx = 0.0f;
    float cy = 0.0f;
    uint32_t area_px = 0;
    float fill_ratio = 0.0f;
    float edge_density = 0.0f;
    VehicleClass label = VehicleClass::UNKNOWN;
    float confidence = 0.0f;
    float class_probs[kVisionNumClasses] = {};
    bool stationary_candidate = false;
    bool classified = false;
};

struct VisionFrameResult {
    uint64_t timestamp_us = 0;
    uint16_t width = 0;
    uint16_t height = 0;
    bool frame_valid = false;
    bool bg_initialized = false;
    bool edge_scan_executed = false;
    VisionOperatingMode mode = VisionOperatingMode::DISABLED;
    VisionModelStatus model_status = VisionModelStatus::MODEL_NOT_INSTALLED;
    uint8_t detection_count = 0;
    VisionDetection detections[kVisionMaxDetections] = {};
    uint32_t preprocess_us = 0;
    uint32_t detect_us = 0;
    uint32_t classify_us = 0;
    uint32_t total_us = 0;
};

// Reused across frames. Keep this in PSRAM on ESP32-S3.
struct VisionWorkingBuffers {
    static constexpr std::size_t kMaxUnionLabels = 512;
    struct BlobAccum {
        uint16_t min_x, min_y, max_x, max_y;
        uint32_t area;
        uint32_t moving_px;
    };
    uint16_t bg_model_q6[kVisionMaxPixels] = {};
    uint8_t bg_edge[kVisionMaxPixels] = {};
    uint8_t prev_frame[kVisionMaxPixels] = {};
    uint8_t fg_mask[kVisionMaxPixels] = {};
    uint8_t morph_tmp[kVisionMaxPixels] = {};
    uint16_t label_map[kVisionMaxPixels] = {};
    uint16_t parent[kMaxUnionLabels] = {};
    BlobAccum blobs[kMaxUnionLabels] = {};
    uint16_t valid_roots[kMaxUnionLabels] = {};
};

class VisionClassifier {
public:
    // Caller may pass a PSRAM-allocated VisionWorkingBuffers pointer, or nullptr to use internal buffer.
    explicit VisionClassifier(VisionWorkingBuffers* external_buffers = nullptr) noexcept;

    void set_model(const VisionRfModelDescriptor* model) noexcept;
    void load_default_prototype_model() noexcept;
    const VisionRfModelDescriptor* model() const noexcept { return model_; }

    void set_config(const VisionConfig& cfg) noexcept;
    const VisionConfig& config() const noexcept { return config_; }

    void reset_background() noexcept;

    // Seed background directly (useful for unit tests & fast startup after static calibration frame)
    bool initialize_background(const uint8_t* gray_frame, uint16_t width, uint16_t height) noexcept;

    // Fast 2x2 integer box downsample: QVGA 320x240 grayscale -> 160x120 grayscale
    static bool downsample_2x2(const uint8_t* src_gray, uint16_t src_w, uint16_t src_h,
                               uint8_t* dst_gray, uint16_t dst_w, uint16_t dst_h) noexcept;

    // Extract 20-dim geometric + edge + 6-bin HOG-lite feature vector for a single candidate ROI.
    static bool extract_roi_features(const uint8_t* gray_frame,
                                     const uint8_t* fg_mask,
                                     uint16_t frame_w, uint16_t frame_h,
                                     const VisionRoi& roi,
                                     uint16_t bx, uint16_t by, uint16_t bw, uint16_t bh,
                                     uint32_t blob_area_px,
                                     float out_features[kVisionNumFeatures]) noexcept;

    // Classify a pre-extracted 20-dim feature vector directly (useful for benchmarking & tests)
    VehicleClass classify_features(const float features[kVisionNumFeatures],
                                   float out_probs[kVisionNumClasses],
                                   float& out_confidence) const noexcept;

    // Full hybrid frame pipeline: bg-sub + frame-diff + periodic edge scan + morph + CC + RF classify
    VisionFrameResult process_frame(const uint8_t* gray_frame,
                                    uint16_t width, uint16_t height,
                                    uint64_t timestamp_us) noexcept;

    std::size_t model_flash_bytes() const noexcept;
    std::size_t working_buffer_bytes() const noexcept { return sizeof(VisionWorkingBuffers); }

private:
    VisionWorkingBuffers* buffers() noexcept { return buf_; }
    const VisionWorkingBuffers* buffers() const noexcept { return buf_; }

    const VisionRfModelDescriptor* model_ = nullptr;
    VisionConfig config_{};
    VisionWorkingBuffers* buf_ = nullptr;
    uint16_t bg_w_ = 0;
    uint16_t bg_h_ = 0;
    bool bg_ready_ = false;
    uint32_t frame_counter_ = 0;
};

const VisionRfModelDescriptor* suara_get_default_vision_rf_model() noexcept;

}  // namespace suara
