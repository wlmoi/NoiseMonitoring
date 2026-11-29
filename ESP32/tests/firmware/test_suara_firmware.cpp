// SUARA On-Target ESP32-S3 Unity Firmware Verification Tests
// Run on ESP32-S3 WROOM N16R8 CAM hardware via ESP-IDF Unity test runner.

#ifdef ESP_PLATFORM

#include "unity.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "board_config.h"
#include "acoustic_engine.h"
#include "audio_driver.h"
#include "recorder.h"
#include "data_logger.h"
#include "system_health.h"
#include "selftest.h"

#include <cmath>
#include <new>

using namespace suara;

TEST_CASE("SUARA ESP32-S3 Octal PSRAM and Internal DMA Heap Availability", "[suara][hardware]") {
    size_t psram_total = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
    size_t dma_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(4u * 1024u * 1024u, psram_total);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(32u * 1024u, dma_free);
}

TEST_CASE("SUARA On-Target Built-In Self-Test Suite (8/8)", "[suara][selftest]") {
    auto rep = selftest::runAllSelfTests();
    TEST_ASSERT_TRUE(rep.all_passed);
    TEST_ASSERT_EQUAL_UINT32(rep.total, rep.passed);
}

TEST_CASE("SUARA Core-1 DSP 512-Sample Block Real-Time Deadline (< 10.667 ms)", "[suara][dsp][realtime]") {
    void* mem = heap_caps_calloc(1, sizeof(AcousticEngine), MALLOC_CAP_SPIRAM);
    TEST_ASSERT_NOT_NULL(mem);
    auto* eng = new (mem) AcousticEngine();
    eng->init();

    int32_t pcm[kBlockSizeSamples];
    const double peak = std::pow(10.0, -26.0 / 20.0) * kPcm24FullScalePeak;
    for (size_t i = 0; i < kBlockSizeSamples; ++i) {
        pcm[i] = static_cast<int32_t>(peak * std::sin(2.0 * 3.14159265358979323846 * 1000.0 * i / 48000.0));
    }

    AudioBlockMeta meta{};
    meta.sample_rate_hz = kSampleRateHz;
    meta.sample_count = kBlockSizeSamples;
    meta.time_synchronized = true;

    int64_t worst_us = 0;
    for (int i = 0; i < 100; ++i) {
        meta.sequence_number = i + 1;
        meta.timestamp_us = static_cast<uint64_t>(i) * 10667ULL;
        int64_t t0 = esp_timer_get_time();
        eng->process_block(pcm, meta, 1700000000000ULL, 12);
        int64_t dt = esp_timer_get_time() - t0;
        if (dt > worst_us) worst_us = dt;
    }

    eng->~AcousticEngine();
    heap_caps_free(mem);

    // Must remain strictly below 10.667 ms (10667 us) real-time block deadline
    TEST_ASSERT_LESS_THAN_INT64(10667, worst_us);
}

#endif // ESP_PLATFORM
