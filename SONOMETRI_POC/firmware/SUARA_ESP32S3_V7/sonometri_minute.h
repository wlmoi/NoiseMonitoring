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
constexpr char kCsvHeader[] = "Timestamp,node_id,location,battery_voltage_V,LAeq,LZeq,dominant_frequency_Hz,band63Hz,band80Hz,band100Hz,band125Hz,band160Hz,band200Hz,band250Hz,band315Hz,band400Hz,band500Hz,band630Hz,band800Hz,band1000Hz,band1250Hz,band1600Hz,band2000Hz,band2500Hz,band3150Hz,band4000Hz,band5000Hz,band6300Hz,band8000Hz";
constexpr char kExtendedHeader[] = "Timestamp,node_id,location,battery_voltage_V,LAeq,LZeq,dominant_frequency_Hz,band20Hz,band25Hz,band31.5Hz,band40Hz,band50Hz,band63Hz,band80Hz,band100Hz,band125Hz,band160Hz,band200Hz,band250Hz,band315Hz,band400Hz,band500Hz,band630Hz,band800Hz,band1000Hz,band1250Hz,band1600Hz,band2000Hz,band2500Hz,band3150Hz,band4000Hz,band5000Hz,band6300Hz,band8000Hz,band10000Hz,band12500Hz,band16000Hz,band20000Hz";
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
    char iso[24]{};
    if (!out || !formatStartTimestamp(r, iso, sizeof(iso))) return false;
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
    if (r.battery_voltage_valid) snprintf(battery, sizeof(battery), "%.3f", r.battery_voltage_v);
    char dominant[24] = {};
    if (isfinite(r.dominant_hz) && r.dominant_hz > 0.0f) snprintf(dominant, sizeof(dominant), "%.1f", r.dominant_hz);
    int n = snprintf(out, capacity, "%s,%s,%s,%s,%.2f,%.2f,%s", iso,
                     nid, location, battery,
                     r.laeq_db, r.lzeq_db, dominant);
    if (n < 0 || static_cast<size_t>(n) >= capacity) return false;
    size_t used = static_cast<size_t>(n);
    auto append = [&](float band) {
        const int added = snprintf(out + used, capacity - used, ",%.2f", band);
        if (added < 0 || static_cast<size_t>(added) >= capacity - used) return false;
        used += static_cast<size_t>(added);
        return true;
    };
    if (extended) for (size_t j = 0; j < 5; ++j) if (!append(r.outside_core_db[j])) return false;
    for (float band : r.band_db) if (!append(band)) return false;
    if (extended) {
        for (size_t j = 5; j < 9; ++j) if (!append(r.outside_core_db[j])) return false;
    }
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
