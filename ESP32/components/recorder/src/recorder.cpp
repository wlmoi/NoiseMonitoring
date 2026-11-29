#include "recorder.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <sstream>

namespace suara {
namespace recorder {

namespace {
void writeLE16(uint8_t* p, uint16_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
}

void writeLE32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    p[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    p[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        if (c == '"' || c == '\\') {
            out.push_back('\\');
            out.push_back(c);
        } else if (c == '\n') {
            out += "\\n";
        } else {
            out.push_back(c);
        }
    }
    return out;
}
} // namespace

WavHeader buildPcm24WavHeader(uint32_t sample_rate_hz, uint32_t num_samples) {
    WavHeader hdr{};
    const uint32_t data_bytes = num_samples * kWavBytesPerSample * kWavNumChannels;
    const uint32_t riff_size  = 36u + data_bytes;
    const uint32_t byte_rate  = sample_rate_hz * kWavNumChannels * kWavBytesPerSample;
    const uint16_t block_align = static_cast<uint16_t>(kWavNumChannels * kWavBytesPerSample);

    std::memcpy(hdr.bytes + 0, "RIFF", 4);
    writeLE32(hdr.bytes + 4, riff_size);
    std::memcpy(hdr.bytes + 8, "WAVE", 4);
    std::memcpy(hdr.bytes + 12, "fmt ", 4);
    writeLE32(hdr.bytes + 16, 16u);               // PCM subchunk size
    writeLE16(hdr.bytes + 20, 1u);                // AudioFormat = 1 (PCM)
    writeLE16(hdr.bytes + 22, kWavNumChannels);   // Channels = 1
    writeLE32(hdr.bytes + 24, sample_rate_hz);    // SampleRate = 48000
    writeLE32(hdr.bytes + 28, byte_rate);         // ByteRate = 144000
    writeLE16(hdr.bytes + 32, block_align);       // BlockAlign = 3
    writeLE16(hdr.bytes + 34, kWavBitsPerSample); // BitsPerSample = 24
    std::memcpy(hdr.bytes + 36, "data", 4);
    writeLE32(hdr.bytes + 40, data_bytes);
    return hdr;
}

WavRecorder::WavRecorder(size_t max_psram_bytes, size_t ring_samples)
    : max_psram_bytes_(max_psram_bytes),
      ring_capacity_(ring_samples > 1024 ? ring_samples : 1024),
      ring_(ring_capacity_, 0) {}

WavRecorder::~WavRecorder() {
    if (file_handle_) {
        std::fclose(file_handle_);
        file_handle_ = nullptr;
    }
}

bool WavRecorder::start(const RecordingStartRequest& req) {
    if (state_.load() == RecorderState::RECORDING) {
        return false;
    }

    ring_head_.store(0, std::memory_order_relaxed);
    ring_tail_.store(0, std::memory_order_relaxed);

    meta_ = RecordingMetadata{};
    meta_.id = req.id.empty() ? ("rec_" + std::to_string(req.start_timestamp_ms)) : req.id;
    meta_.cal_profile_id = req.cal_profile_id;
    meta_.operating_mode = req.operating_mode;
    meta_.sample_rate_hz = kWavSampleRateHz;
    meta_.bits_per_sample = kWavBitsPerSample;
    meta_.channels = kWavNumChannels;
    meta_.start_timestamp_ms = req.start_timestamp_ms;
    meta_.quality_flags = req.quality_flags;
    meta_.target = req.target;

    uint32_t clamped_dur = req.max_duration_s > 0 ? req.max_duration_s : 10u;
    if (req.target == StorageTarget::PSRAM_BUFFER) {
        const size_t avail_data = (max_psram_bytes_ > kWavHeaderBytes)
                                      ? (max_psram_bytes_ - kWavHeaderBytes)
                                      : 0;
        const uint32_t max_psram_dur = static_cast<uint32_t>(avail_data / kWavByteRate);
        if (max_psram_dur == 0) {
            state_.store(RecorderState::ERROR);
            return false;
        }
        if (clamped_dur > max_psram_dur) clamped_dur = max_psram_dur;
        max_samples_ = static_cast<uint64_t>(clamped_dur) * kWavSampleRateHz;

        psram_wav_.clear();
        psram_wav_.reserve(kWavHeaderBytes + static_cast<size_t>(max_samples_) * kWavBytesPerSample);
        WavHeader placeholder = buildPcm24WavHeader(kWavSampleRateHz, 0);
        psram_wav_.insert(psram_wav_.end(), placeholder.bytes, placeholder.bytes + kWavHeaderBytes);
        meta_.file_path = "psram://" + meta_.id + ".wav";
        meta_.sidecar_path = "psram://" + meta_.id + ".json";
    } else if (req.target == StorageTarget::FILESYSTEM_SD) {
        max_samples_ = static_cast<uint64_t>(clamped_dur) * kWavSampleRateHz;
        std::string dir = req.directory.empty() ? "." : req.directory;
        if (!dir.empty() && dir.back() != '/' && dir.back() != '\\') {
            dir.push_back('/');
        }
        meta_.file_path = dir + meta_.id + ".wav";
        meta_.sidecar_path = dir + meta_.id + ".json";
        file_handle_ = std::fopen(meta_.file_path.c_str(), "wb");
        if (!file_handle_) {
            state_.store(RecorderState::ERROR);
            return false;
        }
        WavHeader placeholder = buildPcm24WavHeader(kWavSampleRateHz, 0);
        if (std::fwrite(placeholder.bytes, 1, kWavHeaderBytes, file_handle_) != kWavHeaderBytes) {
            std::fclose(file_handle_);
            file_handle_ = nullptr;
            state_.store(RecorderState::ERROR);
            return false;
        }
    } else {
        // HTTP_STREAM target: bounded duration, streamed via flushPending callback
        max_samples_ = static_cast<uint64_t>(clamped_dur) * kWavSampleRateHz;
        meta_.file_path = "stream://" + meta_.id + ".wav";
    }

    state_.store(RecorderState::RECORDING, std::memory_order_release);
    return true;
}

size_t WavRecorder::pushSamplesNonBlocking(const int32_t* samples, size_t count) {
    if (state_.load(std::memory_order_acquire) != RecorderState::RECORDING || !samples || count == 0) {
        return 0;
    }

    size_t head = ring_head_.load(std::memory_order_relaxed);
    const size_t tail = ring_tail_.load(std::memory_order_acquire);
    size_t accepted = 0;

    for (size_t i = 0; i < count; ++i) {
        const size_t next = (head + 1u) % ring_capacity_;
        if (next == tail) {
            meta_.samples_dropped += (count - i);
            break;
        }
        ring_[head] = samples[i];
        head = next;
        accepted++;
    }
    ring_head_.store(head, std::memory_order_release);
    return accepted;
}

size_t WavRecorder::flushPending(const std::function<bool(const uint8_t*, size_t)>& stream_cb) {
    const RecorderState st = state_.load(std::memory_order_acquire);
    if (st != RecorderState::RECORDING && st != RecorderState::FINALIZING) {
        return 0;
    }

    size_t tail = ring_tail_.load(std::memory_order_relaxed);
    const size_t head = ring_head_.load(std::memory_order_acquire);
    if (tail == head) {
        return 0;
    }

    uint8_t chunk[3 * 256];
    size_t chunk_bytes = 0;
    size_t drained = 0;

    auto emitChunk = [&]() -> bool {
        if (chunk_bytes == 0) return true;
        bool ok = true;
        if (meta_.target == StorageTarget::PSRAM_BUFFER) {
            if (psram_wav_.size() + chunk_bytes <= max_psram_bytes_) {
                psram_wav_.insert(psram_wav_.end(), chunk, chunk + chunk_bytes);
            } else {
                ok = false;
            }
        } else if (meta_.target == StorageTarget::FILESYSTEM_SD) {
            if (file_handle_) {
                ok = (std::fwrite(chunk, 1, chunk_bytes, file_handle_) == chunk_bytes);
            } else {
                ok = false;
            }
        } else if (meta_.target == StorageTarget::HTTP_STREAM) {
            if (stream_cb) {
                ok = stream_cb(chunk, chunk_bytes);
            }
        }
        chunk_bytes = 0;
        return ok;
    };

    while (tail != head) {
        if (meta_.samples_written >= max_samples_) {
            tail = head; // Discard excess past bounded max duration
            break;
        }
        const int32_t sample = ring_[tail];
        tail = (tail + 1u) % ring_capacity_;

        encodePcm24LE(sample, chunk + chunk_bytes);
        chunk_bytes += kWavBytesPerSample;
        meta_.samples_written++;
        drained++;

        if (chunk_bytes >= sizeof(chunk)) {
            if (!emitChunk()) {
                state_.store(RecorderState::ERROR, std::memory_order_release);
                break;
            }
        }
    }

    if (chunk_bytes > 0 && state_.load(std::memory_order_relaxed) != RecorderState::ERROR) {
        if (!emitChunk()) {
            state_.store(RecorderState::ERROR, std::memory_order_release);
        }
    }

    ring_tail_.store(tail, std::memory_order_release);
    meta_.duration_s = static_cast<double>(meta_.samples_written) /
                       static_cast<double>(meta_.sample_rate_hz);
    meta_.file_size_bytes = kWavHeaderBytes +
                            static_cast<size_t>(meta_.samples_written) * kWavBytesPerSample;

    if (meta_.samples_written >= max_samples_ &&
        state_.load(std::memory_order_relaxed) == RecorderState::RECORDING) {
        stop(nullptr);
    }
    return drained;
}

void WavRecorder::finalizePsramHeader() {
    if (psram_wav_.size() < kWavHeaderBytes) return;
    const uint32_t num_samples = static_cast<uint32_t>(
        (psram_wav_.size() - kWavHeaderBytes) / kWavBytesPerSample);
    WavHeader hdr = buildPcm24WavHeader(meta_.sample_rate_hz, num_samples);
    std::memcpy(psram_wav_.data(), hdr.bytes, kWavHeaderBytes);
    meta_.samples_written = num_samples;
    meta_.duration_s = static_cast<double>(num_samples) / static_cast<double>(meta_.sample_rate_hz);
    meta_.file_size_bytes = psram_wav_.size();
}

bool WavRecorder::writeSidecarFile(const RecordingMetadata& meta) {
    if (meta.target != StorageTarget::FILESYSTEM_SD || meta.sidecar_path.empty()) {
        return true;
    }
    std::FILE* f = std::fopen(meta.sidecar_path.c_str(), "wb");
    if (!f) return false;
    const std::string json = serializeMetadataJson(meta);
    const bool ok = (std::fwrite(json.data(), 1, json.size(), f) == json.size());
    std::fclose(f);
    return ok;
}

bool WavRecorder::stop(RecordingMetadata* out_meta) {
    const RecorderState prev = state_.load(std::memory_order_acquire);
    if (prev != RecorderState::RECORDING && prev != RecorderState::FINALIZING) {
        return false;
    }
    state_.store(RecorderState::FINALIZING, std::memory_order_release);

    // Drain any remaining samples in ring buffer
    flushPending(nullptr);

    if (meta_.target == StorageTarget::PSRAM_BUFFER) {
        finalizePsramHeader();
    } else if (meta_.target == StorageTarget::FILESYSTEM_SD && file_handle_) {
        const uint32_t num_samples = static_cast<uint32_t>(meta_.samples_written);
        WavHeader hdr = buildPcm24WavHeader(meta_.sample_rate_hz, num_samples);
        std::fseek(file_handle_, 0, SEEK_SET);
        std::fwrite(hdr.bytes, 1, kWavHeaderBytes, file_handle_);
        std::fflush(file_handle_);
        std::fclose(file_handle_);
        file_handle_ = nullptr;
        meta_.file_size_bytes = kWavHeaderBytes +
                                static_cast<size_t>(meta_.samples_written) * kWavBytesPerSample;
        writeSidecarFile(meta_);
    }

    // Keep bounded history of last 32 recordings
    if (history_.size() >= 32) {
        history_.erase(history_.begin());
    }
    history_.push_back(meta_);
    if (out_meta) {
        *out_meta = meta_;
    }

    state_.store(RecorderState::IDLE, std::memory_order_release);
    return true;
}

bool WavRecorder::deleteRecording(const std::string& id) {
    for (auto it = history_.begin(); it != history_.end(); ++it) {
        if (it->id == id) {
            if (it->target == StorageTarget::FILESYSTEM_SD) {
                std::remove(it->file_path.c_str());
                std::remove(it->sidecar_path.c_str());
            } else if (it->target == StorageTarget::PSRAM_BUFFER && meta_.id == id) {
                psram_wav_.clear();
            }
            history_.erase(it);
            return true;
        }
    }
    return false;
}

StorageCapacityInfo WavRecorder::computeCapacity(uint64_t free_bytes, uint64_t total_bytes, bool sd_mounted) {
    StorageCapacityInfo info{};
    info.free_bytes = free_bytes;
    info.total_bytes = total_bytes;
    info.byte_rate_bps = kWavByteRate;
    info.sd_mounted = sd_mounted;
    // Reserve 64 KiB safety margin
    const uint64_t usable = (free_bytes > 65536u) ? (free_bytes - 65536u) : 0u;
    info.max_duration_s = static_cast<uint32_t>(usable / kWavByteRate);
    return info;
}

std::string WavRecorder::serializeMetadataJson(const RecordingMetadata& meta) {
    std::ostringstream oss;
    oss << "{"
        << "\"id\":\"" << jsonEscape(meta.id) << "\","
        << "\"file_path\":\"" << jsonEscape(meta.file_path) << "\","
        << "\"sample_rate_hz\":" << meta.sample_rate_hz << ","
        << "\"bits_per_sample\":" << meta.bits_per_sample << ","
        << "\"channels\":" << meta.channels << ","
        << "\"byte_rate_bps\":" << kWavByteRate << ","
        << "\"start_timestamp_ms\":" << meta.start_timestamp_ms << ","
        << "\"samples_written\":" << meta.samples_written << ","
        << "\"samples_dropped\":" << meta.samples_dropped << ","
        << "\"duration_s\":" << meta.duration_s << ","
        << "\"size_bytes\":" << meta.file_size_bytes << ","
        << "\"cal_profile_id\":\"" << jsonEscape(meta.cal_profile_id) << "\","
        << "\"operating_mode\":\"" << jsonEscape(meta.operating_mode) << "\","
        << "\"quality_flags\":" << meta.quality_flags
        << "}";
    return oss.str();
}

std::string WavRecorder::listRecordingsJson(const StorageCapacityInfo& cap) const {
    std::ostringstream oss;
    oss << "{"
        << "\"recording\":" << (isRecording() ? "true" : "false") << ","
        << "\"active\":" << serializeMetadataJson(meta_) << ","
        << "\"storage\":{"
        << "\"sd_mounted\":" << (cap.sd_mounted ? "true" : "false") << ","
        << "\"free_bytes\":" << cap.free_bytes << ","
        << "\"total_bytes\":" << cap.total_bytes << ","
        << "\"max_duration_s\":" << cap.max_duration_s << ","
        << "\"byte_rate_bps\":" << cap.byte_rate_bps << "},"
        << "\"recordings\":[";
    for (size_t i = 0; i < history_.size(); ++i) {
        if (i > 0) oss << ",";
        oss << serializeMetadataJson(history_[i]);
    }
    oss << "]}";
    return oss.str();
}

} // namespace recorder
} // namespace suara
