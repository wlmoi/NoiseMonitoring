#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <math.h>

namespace sonometri_poc {
constexpr size_t kBandCount = 22;
constexpr char kNodeId[] = "Node-1";
// Clean strictly-typed 31-band (20 Hz .. 20 kHz) CSV header for direct Excel/Python/MATLAB analytics:
//   string: timestamp_utc, node_id, location, freq_char_type, time_char_type
//   int   : clips
//   float : battery_voltage_V, laeq_dBA, lzeq_dBZ, dominant_freq_Hz, band_20Hz..band_20000Hz, deltas, tonal_freq_Hz, tonal_prominence_dB
constexpr char kCsvHeader[] = "timestamp_utc,node_id,location,battery_voltage_V,laeq_dBA,lzeq_dBZ,dominant_freq_Hz,clips,band_20Hz,band_25Hz,band_31.5Hz,band_40Hz,band_50Hz,band_63Hz,band_80Hz,band_100Hz,band_125Hz,band_160Hz,band_200Hz,band_250Hz,band_315Hz,band_400Hz,band_500Hz,band_630Hz,band_800Hz,band_1000Hz,band_1250Hz,band_1600Hz,band_2000Hz,band_2500Hz,band_3150Hz,band_4000Hz,band_5000Hz,band_6300Hz,band_8000Hz,band_10000Hz,band_12500Hz,band_16000Hz,band_20000Hz,lzeq_minus_laeq_dB,lafmax_minus_laeq_dB,l10_minus_l90_dB,tonal_freq_Hz,tonal_prominence_dB,freq_char_type,time_char_type";
constexpr char kExtendedHeader[] = "timestamp_utc,node_id,location,battery_voltage_V,laeq_dBA,lzeq_dBZ,dominant_freq_Hz,clips,band_20Hz,band_25Hz,band_31.5Hz,band_40Hz,band_50Hz,band_63Hz,band_80Hz,band_100Hz,band_125Hz,band_160Hz,band_200Hz,band_250Hz,band_315Hz,band_400Hz,band_500Hz,band_630Hz,band_800Hz,band_1000Hz,band_1250Hz,band_1600Hz,band_2000Hz,band_2500Hz,band_3150Hz,band_4000Hz,band_5000Hz,band_6300Hz,band_8000Hz,band_10000Hz,band_12500Hz,band_16000Hz,band_20000Hz,lzeq_minus_laeq_dB,lafmax_minus_laeq_dB,l10_minus_l90_dB,tonal_freq_Hz,tonal_prominence_dB,freq_char_type,time_char_type";
constexpr unsigned kB200BandFreqsHz[kBandCount] = {
    63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630,
    800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000
};
// Fill from the verified fixed installation record (or set via NVS CLI 'loc'). Never fabricate coordinates.
constexpr char kVerifiedLocation[] = "";
// Auto-active when physical INA219 responds at I2C 0x40 (SDA=GPIO47, SCL=GPIO21) with valid voltage > 0.5V.
constexpr bool kIna219MeasuresBattery = true;

struct MinuteRecord {
    uint32_t sequence;
    int64_t interval_end_ms; // UTC, 0 means unsynchronized.
    uint64_t end_uptime_us;  // Monotonic; only comparable locally.
    float laeq_db, lzeq_db;
    float dominant_hz;
    int32_t boundary_error_us;
    float raw_rms_dbfs, calibration_offset_db;
    uint32_t clip_count;
    char mic_slot;
    bool user_calibrated;
    float band_db[kBandCount];
    float outside_core_db[9]; // 20, 25, 31.5, 40, 50 Hz; 10, 12.5, 16, 20 kHz.
    bool battery_voltage_valid;
    float battery_voltage_v;
    float laf_max_db;
    float l10_db;
    float l90_db;
    float lzeq_minus_laeq_db;
    float lafmax_minus_laeq_db;
    float l10_minus_l90_db;
    float tonal_freq_hz;
    float tonal_prominence_db;
    char freq_characteristics[24];
    char time_characteristics[24];
    char freq_char_type[16];
    char time_char_type[16];
};

inline bool formatUtc(int64_t utcMs, char* out, size_t capacity, bool precise) {
    if (!out || utcMs < 1700000000000LL) return false;
    const time_t sec = static_cast<time_t>(utcMs / 1000);
    struct tm utc{};
#ifdef _WIN32
    if (gmtime_s(&utc, &sec) != 0) return false;
#else
    if (!gmtime_r(&sec, &utc)) return false;
#endif
    if (!precise) return strftime(out, capacity, "%Y-%m-%dT%H:%MZ", &utc) != 0;
    char iso[24];
    if (!strftime(iso, sizeof(iso), "%Y-%m-%dT%H:%M:%S", &utc)) return false;
    const int n = snprintf(out, capacity, "%s.%03uZ", iso, static_cast<unsigned>(utcMs % 1000));
    return n >= 0 && static_cast<size_t>(n) < capacity;
}

inline bool formatStartTimestamp(const MinuteRecord& r, char* out, size_t capacity) {
    if (!out || capacity < 21u || r.interval_end_ms % 60000 != 0) return false;
    const int64_t start_ms = r.interval_end_ms - 60000;
    if (start_ms < 1700000000000LL) return false;
    if (!formatUtc(start_ms, out, capacity, false)) return false;
    out[16] = ':';
    out[17] = '0';
    out[18] = '0';
    out[19] = 'Z';
    out[20] = '\0';
    return true;
}

inline bool formatExcelUtcTimestamp(const MinuteRecord& r, char* out, size_t capacity) {
    char iso[24]{};
    if (!out || capacity < 20u || !formatStartTimestamp(r, iso, sizeof(iso))) return false;
    // Convert "YYYY-MM-DDTHH:MM:00Z" -> "YYYY-MM-DD HH:MM:00" (native Excel/Sheets/MATLAB DateTime!)
    memcpy(out, iso, 19u);
    out[10] = ' ';
    out[19] = '\0';
    return true;
}

inline bool formatRecordId(const MinuteRecord& r, char* out, size_t capacity,
                           const char* nodeIdOverride = nullptr) {
    char ts[24]{};
    if (!formatStartTimestamp(r, ts, sizeof(ts))) return false;
    const char* nid = (nodeIdOverride && nodeIdOverride[0]) ? nodeIdOverride : kNodeId;
    const int n = snprintf(out, capacity, "%s|%s", nid, ts);
    return n > 0 && static_cast<size_t>(n) < capacity;
}

inline bool formatCsv(const MinuteRecord& r, char* out, size_t capacity, bool extended = false,
                      const char* nodeIdOverride = nullptr, const char* locationOverride = nullptr) {
    char tsExcel[24]{};
    if (!out || !formatExcelUtcTimestamp(r, tsExcel, sizeof(tsExcel))) return false;
    const char* nid = (nodeIdOverride && nodeIdOverride[0]) ? nodeIdOverride : kNodeId;
    const char* locRaw = (locationOverride != nullptr) ? locationOverride : kVerifiedLocation;

    char location[256] = {};
    if (locRaw && locRaw[0]) {
        size_t pos = 0;
        if (pos + 2 >= sizeof(location)) return false;
        location[pos++] = '"';
        for (const char* c = locRaw; *c; ++c) {
            if (*c == '\r' || *c == '\n') return false;
            if (*c == '"') {
                if (pos + 2 >= sizeof(location)) return false;
                location[pos++] = '"';
            }
            if (pos + 2 >= sizeof(location)) return false;
            location[pos++] = *c;
        }
        location[pos++] = '"';
        location[pos] = '\0';
    }

    char battery[24] = {};
    if (r.battery_voltage_valid && isfinite(r.battery_voltage_v)) snprintf(battery, sizeof(battery), "%.3f", r.battery_voltage_v);
    char dominant[24] = {};
    if (isfinite(r.dominant_hz) && r.dominant_hz > 0.0f) snprintf(dominant, sizeof(dominant), "%.1f", r.dominant_hz);
    const float safeLa = isfinite(r.laeq_db) ? r.laeq_db : 0.0f;
    const float safeLz = isfinite(r.lzeq_db) ? r.lzeq_db : 0.0f;
    int n = snprintf(out, capacity, "%s,%s,%s,%s,%.2f,%.2f,%s,%lu", tsExcel,
                     nid, location, battery,
                     safeLa, safeLz, dominant,
                     static_cast<unsigned long>(r.clip_count));
    if (n < 0 || static_cast<size_t>(n) >= capacity) return false;
    size_t used = static_cast<size_t>(n);
    auto append = [&](float band) {
        const int added = isfinite(band)
            ? snprintf(out + used, capacity - used, ",%.2f", band)
            : snprintf(out + used, capacity - used, ",");
        if (added < 0 || static_cast<size_t>(added) >= capacity - used) return false;
        used += static_cast<size_t>(added);
        return true;
    };
    (void)extended;
    // Always output all 31 bands (20 Hz .. 20 kHz) as clean fixed-decimal floats
    for (size_t j = 0; j < 5; ++j) if (!append(r.outside_core_db[j])) return false;
    for (float band : r.band_db) if (!append(band)) return false;
    for (size_t j = 5; j < 9; ++j) if (!append(r.outside_core_db[j])) return false;

    const char* fType = r.freq_char_type[0] ? r.freq_char_type : "BROADBAND";
    const char* tType = r.time_char_type[0] ? r.time_char_type : "STEADY";
    const float safeLzLa = isfinite(r.lzeq_minus_laeq_db) ? r.lzeq_minus_laeq_db : 0.0f;
    const float safePeak = isfinite(r.lafmax_minus_laeq_db) ? r.lafmax_minus_laeq_db : 0.0f;
    const float safeSpr  = isfinite(r.l10_minus_l90_db) ? r.l10_minus_l90_db : 0.0f;
    const float safeTF   = isfinite(r.tonal_freq_hz) ? r.tonal_freq_hz : 0.0f;
    const float safeTP   = isfinite(r.tonal_prominence_db) ? r.tonal_prominence_db : 0.0f;
    const int extra = snprintf(out + used, capacity - used, ",%.2f,%.2f,%.2f,%.1f,%.2f,%s,%s",
                               safeLzLa, safePeak, safeSpr, safeTF, safeTP, fType, tType);
    if (extra < 0 || static_cast<size_t>(extra) >= capacity - used) return false;
    used += static_cast<size_t>(extra);
    return true;
}

inline bool formatPreviewJson(const MinuteRecord& r, char* out, size_t capacity,
                              const char* nodeIdOverride = nullptr,
                              const char* locationOverride = nullptr,
                              bool hasCoords = false, double lat = 0.0, double lon = 0.0) {
    char ts[24]{}, endIso[32]{}, recId[64]{};
    if (!out || !formatStartTimestamp(r, ts, sizeof(ts))) return false;
    if (!formatUtc(r.interval_end_ms, endIso, sizeof(endIso), true)) return false;
    if (!formatRecordId(r, recId, sizeof(recId), nodeIdOverride)) return false;
    const char* nid = (nodeIdOverride && nodeIdOverride[0]) ? nodeIdOverride : kNodeId;
    const char* locRaw = (locationOverride != nullptr) ? locationOverride : kVerifiedLocation;

    char locJson[200] = "null";
    if (locRaw && locRaw[0]) {
        size_t pos = 0;
        locJson[pos++] = '"';
        for (const char* c = locRaw; *c && pos + 3 < sizeof(locJson); ++c) {
            if (*c == '\r' || *c == '\n') return false;
            if (*c == '"' || *c == '\\') locJson[pos++] = '\\';
            locJson[pos++] = *c;
        }
        locJson[pos++] = '"';
        locJson[pos] = '\0';
    }

    char batJson[24] = "null";
    if (r.battery_voltage_valid && isfinite(r.battery_voltage_v)) {
        snprintf(batJson, sizeof(batJson), "%.3f", r.battery_voltage_v);
    }
    char domJson[24] = "null";
    if (isfinite(r.dominant_hz) && r.dominant_hz > 0.0f) {
        snprintf(domJson, sizeof(domJson), "%.1f", r.dominant_hz);
    }

    int n = snprintf(
        out, capacity,
        "{\"record_id\":\"%s\",\"Timestamp\":\"%s\",\"end_utc\":\"%s\",\"node_id\":\"%s\","
        "\"location\":%s,\"battery_voltage_V\":%s,\"LAeq\":%.2f,\"LZeq\":%.2f,"
        "\"dominant_frequency_Hz\":%s,\"clipping\":%s,\"clips\":%lu",
        recId, ts, endIso, nid, locJson, batJson, r.laeq_db, r.lzeq_db, domJson,
        r.clip_count > 0 ? "true" : "false", static_cast<unsigned long>(r.clip_count));
    if (n < 0 || static_cast<size_t>(n) >= capacity) return false;
    size_t used = static_cast<size_t>(n);

    if (hasCoords && isfinite(lat) && isfinite(lon)) {
        const int added = snprintf(out + used, capacity - used, ",\"lat\":%.5f,\"lon\":%.5f", lat, lon);
        if (added < 0 || static_cast<size_t>(added) >= capacity - used) return false;
        used += static_cast<size_t>(added);
    }

    for (size_t i = 0; i < kBandCount; ++i) {
        int added = 0;
        if (isfinite(r.band_db[i])) {
            added = snprintf(out + used, capacity - used, ",\"band%uHz\":%.2f",
                             kB200BandFreqsHz[i], r.band_db[i]);
        } else {
            added = snprintf(out + used, capacity - used, ",\"band%uHz\":null",
                             kB200BandFreqsHz[i]);
        }
        if (added < 0 || static_cast<size_t>(added) >= capacity - used) return false;
        used += static_cast<size_t>(added);
    }
    if (capacity - used < 2u) return false;
    out[used++] = '}';
    out[used] = '\0';
    return true;
}

inline bool responseMatchesAck(const char* body, const char* expectedRecordId) {
    if (!body || !expectedRecordId || !expectedRecordId[0]) return false;
    if (strstr(body, "\"ok\":true") == nullptr) return false;
    if (strstr(body, "\"ack\":true") == nullptr) return false;
    char needle[96]{};
    snprintf(needle, sizeof(needle), "\"record_id\":\"%s\"", expectedRecordId);
    return strstr(body, needle) != nullptr;
}
}
