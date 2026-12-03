#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace suara {
namespace health {

enum class GovernorState : uint8_t {
    NORMAL = 0,
    RESOURCE_WARNING = 1,
    RESOURCE_CONSTRAINED = 2,
    PRECISION_PROTECTION = 3,
    RECOVERY = 4,
};

enum class EvidenceState : uint8_t {
    NOT_IMPLEMENTED = 0,
    IMPLEMENTED_UNVERIFIED = 1,
    UNIT_TESTED = 2,
    NUMERICALLY_VERIFIED = 3,
    SIMULATED_ONLY = 4,
    SOFTWARE_BUILT_HARDWARE_PENDING = 5,
    HARDWARE_TESTED = 6,
    PHYSICALLY_CALIBRATED = 7,
    STANDARDS_CONFORMITY_VERIFIED = 8,
    NOT_APPLICABLE = 9,
};

const char* governorStateToString(GovernorState s);
const char* evidenceStateToString(EvidenceState s);

struct TaskStackMetric {
    std::string name;
    uint32_t stack_size_bytes = 0;
    uint32_t stack_hwm_bytes = 0;
    int core_id = -1;
    uint32_t priority = 0;
};

struct ResourceSnapshot {
    uint64_t uptime_ms = 0;

    // Memory metrics (bytes)
    uint32_t flash_total_bytes = 16u * 1024u * 1024u;
    uint32_t flash_used_est_bytes = 1850u * 1024u;

    uint32_t internal_sram_total = 512u * 1024u;
    uint32_t internal_sram_free = 180u * 1024u;
    uint32_t internal_sram_min_free = 160u * 1024u;
    uint32_t internal_largest_block = 96u * 1024u;

    uint32_t dma_free_bytes = 110u * 1024u;
    uint32_t dma_largest_block = 64u * 1024u;

    uint32_t psram_total = 8u * 1024u * 1024u;
    uint32_t psram_free = 5200u * 1024u;
    uint32_t psram_min_free = 5000u * 1024u;
    uint32_t psram_largest_block = 4096u * 1024u;

    // CPU & DSP timing
    float cpu_core0_pct = 25.0f;
    float cpu_core1_pct = 35.0f;
    float cpu_busy_core0_pct = -1.0f;
    float cpu_busy_core1_pct = -1.0f;
    float dsp_block_exec_ms = 2.1f;
    float dsp_block_peak_ms = 2.8f;
    float dsp_deadline_ms = 10.6667f;
    uint64_t dsp_deadline_misses = 0;

    // Queue depths
    uint32_t audio_queue_depth = 0;
    uint32_t audio_queue_capacity = 8;
    uint32_t recorder_queue_depth = 0;
    uint32_t mqtt_queue_depth = 0;
    uint32_t camera_queue_depth = 0;

    std::vector<TaskStackMetric> tasks;
};

struct GovernorPolicy {
    bool allow_camera = true;
    bool allow_vision_cv = true;
    bool allow_audio_ai = true;
    bool allow_ws_binary_fast = true;
    bool allow_recording = true;
    bool allow_mqtt_publish = true;
    bool core_metrology_protected = true;
};

struct PostCheckItem {
    std::string id;
    std::string description;
    bool passed = false;
    bool skipped = false;
    std::string detail;
};

struct PostReport {
    bool overall_ok = false;
    uint64_t timestamp_ms = 0;
    std::vector<PostCheckItem> checks;
};

struct StandardStatusEntry {
    std::string code;
    std::string title;
    std::string scope;
    EvidenceState state = EvidenceState::IMPLEMENTED_UNVERIFIED;
    std::string notes;
};

struct RequirementStatusEntry {
    std::string id;
    std::string category;
    std::string summary;
    EvidenceState state = EvidenceState::IMPLEMENTED_UNVERIFIED;
    std::string verification_ref;
};

class ResourceGovernor {
public:
    struct Thresholds {
        uint32_t warn_internal_free_bytes = 64u * 1024u;
        uint32_t constrained_internal_free_bytes = 40u * 1024u;
        uint32_t critical_internal_free_bytes = 24u * 1024u;

        uint32_t warn_psram_free_bytes = 1024u * 1024u;
        uint32_t constrained_psram_free_bytes = 512u * 1024u;

        float warn_dsp_ms = 6.5f;         // > 60% of 10.667 ms
        float constrained_dsp_ms = 8.2f;  // > 77% of 10.667 ms
        float critical_dsp_ms = 9.5f;     // > 89% of 10.667 ms

        float warn_cpu_core1_pct = 75.0f;
        float critical_cpu_core1_pct = 90.0f;

        uint32_t escalate_hysteresis_ticks = 2;
        uint32_t recover_hysteresis_ticks = 4;
    };

    ResourceGovernor();
    explicit ResourceGovernor(const Thresholds& thresh);

    void reset();

    // Update governor state machine from latest hardware/host resource snapshot
    GovernorState update(const ResourceSnapshot& snap);

    // Sample actual ESP-IDF heap/PSRAM/DMA/uptime (or deterministic baseline on host)
    ResourceSnapshot captureSystemSnapshot(float dsp_exec_ms, float dsp_peak_ms,
                                           uint64_t dsp_misses,
                                           uint32_t audio_q, uint32_t rec_q, uint32_t mqtt_q) const;

    GovernorState state() const { return state_; }
    GovernorPolicy policy() const { return policyForState(state_); }
    const ResourceSnapshot& lastSnapshot() const { return last_snap_; }
    uint32_t transitionCount() const { return transitions_; }

    static GovernorPolicy policyForState(GovernorState s);

    // Run Power-On Self-Test (POST)
    PostReport runPost(bool audio_ok, bool psram_ok, bool storage_ok, bool camera_ok) const;
    static std::string postReportJson(const PostReport& r);

    // Embedded Standards & Requirements status registries
    const std::vector<StandardStatusEntry>& standardsRegistry() const { return standards_; }
    const std::vector<RequirementStatusEntry>& requirementsRegistry() const { return requirements_; }

    std::string resourcesJson() const;
    std::string standardsJson() const;
    std::string requirementsJson() const;

private:
    GovernorState classifyInstant(const ResourceSnapshot& snap) const;
    void initRegistries();

    Thresholds thresh_;
    GovernorState state_ = GovernorState::NORMAL;
    GovernorState pending_target_ = GovernorState::NORMAL;
    uint32_t pending_ticks_ = 0;
    uint32_t recovery_ticks_ = 0;
    uint32_t transitions_ = 0;
    ResourceSnapshot last_snap_{};

    std::vector<StandardStatusEntry> standards_;
    std::vector<RequirementStatusEntry> requirements_;
};

} // namespace health
} // namespace suara
