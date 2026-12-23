#pragma once

#ifndef SONOMETRI_IDMT_INT8
#define SONOMETRI_IDMT_INT8 0
#endif
#if defined(ARDUINO_ARCH_ESP32) && SONOMETRI_IDMT_INT8
#include <esp_timer.h>
#include "tinyml_model_data.h"
#include <Chirale_TensorFlowLite.h>
#include <tensorflow/lite/micro/micro_interpreter.h>
#include <tensorflow/lite/micro/micro_mutable_op_resolver.h>
#define SUARA_HAS_TFLITE_MICRO 1
#elif defined(ARDUINO_ARCH_ESP32) && defined(__has_include)
#if __has_include(<Chirale_TensorFlowLite.h>)
#include <Chirale_TensorFlowLite.h>
#include <tensorflow/lite/micro/micro_interpreter.h>
#include <tensorflow/lite/micro/micro_mutable_op_resolver.h>
#define SUARA_HAS_TFLITE_MICRO 1
#endif
#endif

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// Plug-and-play TinyML sound classification contract for SUARA V7 PoC.
// Consumes ONLY the frozen 31-band calibrated DSP features (2s = 96,000 samples).
// Do NOT add extra FFT, MFCC, or I2S reads here; drop TFLite Micro INT8 inference
// directly inside dspStep7_ClassifySoundTinyMl().

namespace suara_tinyml {

static constexpr bool   kDefaultTinyMlEnabled = false; // Default OFF (OLED 40-59s: Rekap 60s); toggle via BOOT button, Web UI, /api/tinyml, or CLI
static constexpr size_t kNumInputBands = 31u; // 20 Hz .. 20 kHz calibrated 1/3-octave dB

struct TinyMlInputFrame {
    float oct31_db[kNumInputBands]{};
    float laeq_2s_db  = 0.0f;
    float lzeq_2s_db  = 0.0f;
    float dominant_hz = 0.0f;
    float lf_ratio_db = 0.0f;
    float crest_db    = NAN; // The separate 10 s OLED caller omits this field.
};

struct TinyMlResult {
    char     label[20]      = "MENUNGGU DATA";
    float    confidence_pct = 0.0f;
    uint32_t infer_us       = 0u;
    bool     model_loaded   = false; // Set true once TFLite Micro INT8 weights are active
    bool     valid          = false;
};

// Step 7: Klasifikasi jenis suara berbasis fitur 31 pita terkalibrasi (jendela 2 detik / 96.000 sampel)
#if SONOMETRI_IDMT_INT8 && defined(SUARA_HAS_TFLITE_MICRO)
inline bool classifyVehicle(const TinyMlInputFrame& in, TinyMlResult& out) {
    if (!isfinite(in.crest_db)) return false;
    alignas(16) static uint8_t arena[12 * 1024];
    static tflite::MicroMutableOpResolver<2> resolver;
    static auto* interpreter = []() -> tflite::MicroInterpreter* {
        flatbuffers::Verifier verifier(g_model_tflite, sizeof(g_model_tflite));
        if (!tflite::VerifyModelBuffer(verifier)) return nullptr;
        const auto* model = tflite::GetModel(g_model_tflite);
        if (model->version() != TFLITE_SCHEMA_VERSION ||
            resolver.AddFullyConnected() != kTfLiteOk || resolver.AddSoftmax() != kTfLiteOk)
            return nullptr;
        static tflite::MicroInterpreter engine(model, resolver, arena, sizeof(arena));
        if (engine.AllocateTensors() != kTfLiteOk) return nullptr;
        return &engine;
    }();
    if (!interpreter) return false;
    auto* input = interpreter->input(0);
    auto* output = interpreter->output(0);
    if (!input || !output || input->type != kTfLiteInt8 || output->type != kTfLiteInt8 ||
        input->bytes != 31 || output->bytes != 4 || !(input->params.scale > 0.0f) ||
        !(output->params.scale > 0.0f)) return false;
    for (size_t i = 0; i < 31; ++i) {
        float z = (in.oct31_db[i] - feature_mean[i]) / feature_std[i];
        if (!isfinite(z)) return false;
        float q = nearbyintf(z / input->params.scale) + input->params.zero_point;
        input->data.int8[i] = static_cast<int8_t>(fmaxf(-128.0f, fminf(127.0f, q)));
    }
    if (interpreter->Invoke() != kTfLiteOk) return false;
    static constexpr const char* labels[] = {"MOTOR", "MOBIL", "TRUK", "BUS"};
    int best = 0;
    for (int i = 1; i < 4; ++i) {
        if (output->data.int8[i] > output->data.int8[best]) best = i;
    }
    float score = (output->data.int8[best] - output->params.zero_point) * output->params.scale;
    snprintf(out.label, sizeof(out.label), "%s", labels[best]);
    out.confidence_pct = fmaxf(0.0f, fminf(100.0f, 100.0f * score));
    out.model_loaded = true;
    out.valid = true;
    return true;
}
#endif

inline void dspStep7_ClassifySoundTinyMl(const TinyMlInputFrame& in, TinyMlResult& out) {
#if SONOMETRI_IDMT_INT8 && defined(SUARA_HAS_TFLITE_MICRO)
    const int64_t start = esp_timer_get_time();
    if (classifyVehicle(in, out)) {
        out.infer_us = static_cast<uint32_t>(esp_timer_get_time() - start);
        return;
    }
#endif
    out.valid = true;
    out.model_loaded = false;
    out.infer_us = 0u;

    // Hitung energi rata-rata pita rendah (63..250 Hz), tengah (315..2000 Hz), tinggi (2500..8000 Hz)
    float low_avg = 0.0f, mid_avg = 0.0f, hi_avg = 0.0f;
    for (size_t i = 5u; i <= 11u; ++i) low_avg += in.oct31_db[i];
    low_avg /= 7.0f;
    for (size_t i = 12u; i <= 20u; ++i) mid_avg += in.oct31_db[i];
    mid_avg /= 9.0f;
    for (size_t i = 21u; i <= 26u; ++i) hi_avg += in.oct31_db[i];
    hi_avg /= 6.0f;

    // Cek tonalitas: apakah ada 1 pita di 63..8000 Hz yang menonjol >= 7 dB di atas rata-rata tetangganya
    float max_prominence = 0.0f;
    for (size_t i = 6u; i <= 25u; ++i) {
        const float nbr = 0.5f * (in.oct31_db[i - 1u] + in.oct31_db[i + 1u]);
        const float prom = in.oct31_db[i] - nbr;
        if (prom > max_prominence) max_prominence = prom;
    }

    // Klasifikasi dasar deterministik dari fitur DSP murni (placeholder sebelum model .tflite di-embed)
    if (max_prominence >= 7.0f) {
        snprintf(out.label, sizeof(out.label), "NADA TONAL");
        float conf = 65.0f + (max_prominence - 7.0f) * 3.0f;
        out.confidence_pct = (conf > 98.0f) ? 98.0f : conf;
    } else if (in.laeq_2s_db < 48.0f) {
        snprintf(out.label, sizeof(out.label), "LATAR TENANG");
        float conf = 70.0f + (48.0f - in.laeq_2s_db) * 1.5f;
        out.confidence_pct = (conf > 95.0f) ? 95.0f : conf;
    } else if ((in.lzeq_2s_db - in.laeq_2s_db) >= 6.0f || (low_avg - mid_avg) >= 5.0f) {
        snprintf(out.label, sizeof(out.label), "MESIN / DENGUNG");
        out.confidence_pct = 78.0f;
    } else if (in.laeq_2s_db >= 65.0f) {
        snprintf(out.label, sizeof(out.label), "LALU LINTAS");
        out.confidence_pct = 82.0f;
    } else if ((hi_avg - mid_avg) >= 4.0f) {
        snprintf(out.label, sizeof(out.label), "SUARA TINGGI");
        out.confidence_pct = 74.0f;
    } else {
        snprintf(out.label, sizeof(out.label), "AMBIEN / BICARA");
        out.confidence_pct = 72.0f;
    }
}

} // namespace suara_tinyml
