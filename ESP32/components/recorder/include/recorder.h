#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace suara {
namespace recorder {

static constexpr uint32_t kWavSampleRateHz   = 48000u;
static constexpr uint16_t kWavNumChannels    = 1u;
static constexpr uint16_t kWavBitsPerSample  = 24u;
static constexpr uint16_t kWavBytesPerSample = 3u;
static constexpr uint32_t kWavByteRate       = kWavSampleRateHz * kWavNumChannels * kWavBytesPerSample; // 144,000 B/s
static constexpr size_t   kWavHeaderBytes    = 44u;

enum class StorageTarget : uint8_t {
    PSRAM_BUFFER = 0,
    FILESYSTEM_SD = 1,
    HTTP_STREAM = 2,
};

enum class RecorderState : uint8_t {
    IDLE = 0,
    RECORDING = 1,
    FINALIZING = 2,
    ERROR = 3,
};

struct WavHeader {
    uint8_t bytes[kWavHeaderBytes] = {};
};

// Build standard 44-byte RIFF/WAVE PCM header (24-bit little-endian signed mono, 48 kHz)
WavHeader buildPcm24WavHeader(uint32_t sample_rate_hz, uint32_t num_samples);

// Encode 24-bit signed sample into 3 little-endian bytes
inline void encodePcm24LE(int32_t sample, uint8_t out[3]) {
    if (sample > 8388607) sample = 8388607;
    if (sample < -8388608) sample = -8388608;
    const uint32_t u = static_cast<uint32_t>(sample);
    out[0] = static_cast<uint8_t>(u & 0xFFu);
    out[1] = static_cast<uint8_t>((u >> 8) & 0xFFu);
    out[2] = static_cast<uint8_t>((u >> 16) & 0xFFu);
}

// Decode 3 little-endian bytes back to sign-extended int32_t
inline int32_t decodePcm24LE(const uint8_t in[3]) {
    uint32_t u = static_cast<uint32_t>(in[0]) |
                 (static_cast<uint32_t>(in[1]) << 8) |
                 (static_cast<uint32_t>(in[2]) << 16);
    if (u & 0x00800000u) {
        u |= 0xFF000000u;
    }
    return static_cast<int32_t>(u);
}

struct RecordingMetadata {
    std::string id;
    std::string file_path;
    std::string sidecar_path;
    std::string cal_profile_id = "UNVERIFIED_DEFAULT";
    std::string operating_mode = "FULL_MULTIMODAL";
    uint32_t sample_rate_hz = kWavSampleRateHz;
    uint16_t bits_per_sample = kWavBitsPerSample;
    uint16_t channels = kWavNumChannels;
    uint64_t start_timestamp_ms = 0;
    uint64_t samples_written = 0;
    uint64_t samples_dropped = 0;
    uint32_t quality_flags = 0;
    double duration_s = 0.0;
    size_t file_size_bytes = 0;
    StorageTarget target = StorageTarget::PSRAM_BUFFER;
};

struct RecordingStartRequest {
    std::string id;
    std::string directory;        // Used when target == FILESYSTEM_SD
    uint32_t max_duration_s = 10; // Bounded duration
    StorageTarget target = StorageTarget::PSRAM_BUFFER;
    std::string cal_profile_id = "UNVERIFIED_DEFAULT";
    std::string operating_mode = "FULL_MULTIMODAL";
    uint64_t start_timestamp_ms = 0;
    uint32_t quality_flags = 0;
};

struct StorageCapacityInfo {
    uint64_t free_bytes = 0;
    uint64_t total_bytes = 0;
    uint32_t max_duration_s = 0;
    uint32_t byte_rate_bps = kWavByteRate;
    bool sd_mounted = false;
};

class WavRecorder {
public:
    // Default bounded PSRAM buffer: 1.5 MiB (~10.4 seconds of 24-bit 48 kHz mono)
    // Plus 32 KiB non-blocking ring buffer between DSP core and writer task.
    explicit WavRecorder(size_t max_psram_bytes = 1536u * 1024u,
                         size_t ring_samples = 16384u);
    ~WavRecorder();

    bool start(const RecordingStartRequest& req);
    bool stop(RecordingMetadata* out_meta = nullptr);

    // Non-blocking producer called from audio/DSP path: NEVER blocks on flash/SD I/O.
    // Returns number of samples accepted into ring buffer.
    size_t pushSamplesNonBlocking(const int32_t* samples, size_t count);

    // Consumer pump called from low-priority storage/HTTP task (or host test loop).
    // Drains ring buffer into PSRAM buffer, SD file, or HTTP stream callback.
    size_t flushPending(const std::function<bool(const uint8_t*, size_t)>& stream_cb = nullptr);

    RecorderState state() const { return state_.load(); }
    bool isRecording() const { return state_.load() == RecorderState::RECORDING; }

    const RecordingMetadata& activeMetadata() const { return meta_; }
    const std::vector<RecordingMetadata>& completedRecordings() const { return history_; }

    // Access finalized in-memory WAV bytes (for PSRAM_BUFFER target download/playback)
    const std::vector<uint8_t>& psramWavData() const { return psram_wav_; }

    // Delete a recording entry (and file if on filesystem)
    bool deleteRecording(const std::string& id);

    // Storage capacity estimator
    static StorageCapacityInfo computeCapacity(uint64_t free_bytes, uint64_t total_bytes, bool sd_mounted);

    // Serialize metadata sidecar JSON
    static std::string serializeMetadataJson(const RecordingMetadata& meta);

    // Serialize list of recordings as JSON for /api/recordings
    std::string listRecordingsJson(const StorageCapacityInfo& cap) const;

private:
    bool writeSidecarFile(const RecordingMetadata& meta);
    void finalizePsramHeader();

    size_t max_psram_bytes_;
    size_t ring_capacity_;
    std::vector<int32_t> ring_;
    std::atomic<size_t> ring_head_{0};
    std::atomic<size_t> ring_tail_{0};

    std::atomic<RecorderState> state_{RecorderState::IDLE};
    uint64_t max_samples_ = 0;
    RecordingMetadata meta_{};
    std::vector<uint8_t> psram_wav_;
    std::FILE* file_handle_ = nullptr;
    std::vector<RecordingMetadata> history_;
};

} // namespace recorder
} // namespace suara
