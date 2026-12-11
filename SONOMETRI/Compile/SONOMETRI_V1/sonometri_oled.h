#pragma once

#include <Arduino.h>
#include <Wire.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sonometri_types.h"
#include "sonometri_dsp.h"
#include "sonometri_storage.h"

// ============================================================================
// SONOMETRI V1 — V7-Style Dual-Page 128x64 I2C OLED (SH1106 / SSD1306)
// ============================================================================
// Wiring on ESP32-S3 WROOM N16R8 CAM (Aux I2C):
//   VCC -> 3.3V | GND -> GND | SDA -> GPIO47 | SCL -> GPIO21
// Strictly DB units (NO dBA, NO LCeq, NO "LAEQ 1S" clutter):
//   Page 1 (4 s): SONOMETRI + live dominant Hz/kHz, BIG 2x DB hero readout,
//                 framed SPL bar meter (20..120 dB), LZeq + Battery %, Storage
//                 status + Record ID, Active IP address.
//   Page 2 (4 s): Live dB + dominant Hz/kHz header, 22-band 1/3-octave bar
//                 graph (63 Hz .. 8 kHz), and 64-point real-time oscilloscope.
// ============================================================================

namespace sonometri_oled {

class Oled128x64 {
public:
    bool begin(bool use_ssd1306 = false) {
        use_ssd1306_ = use_ssd1306;
        addr_ = 0u;
        for (uint8_t cand : {static_cast<uint8_t>(0x3C), static_cast<uint8_t>(0x3D)}) {
            Wire.beginTransmission(cand);
            if (Wire.endTransmission() == 0) {
                addr_ = cand;
                break;
            }
        }
        if (addr_ == 0u) {
            ready_ = false;
            return false;
        }
        static const uint8_t kInitCmds[] = {
            0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40,
            0x8D, 0x14, 0xAD, 0x8B, 0xA1, 0xC8, 0xDA, 0x12,
            0x81, 0x9F, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0xAF
        };
        for (size_t i = 0; i < sizeof(kInitCmds); ++i) {
            if (!sendCmd(kInitCmds[i])) {
                ready_ = false;
                return false;
            }
        }
        ready_ = true;
        err_streak_ = 0u;
        clear();
        drawTextPx(0, 4,  "SONOMETRI V1");
        drawTextPx(0, 20, "OLED 1.3 INCH OK");
        drawTextPx(0, 36, "STABIL 100KHZ...");
        flush();
        return true;
    }

    // Re-assert display ON & charge pump (recovers silently if 3.3V dipped briefly)
    void keepAlive() {
        if (!ready_ || addr_ == 0u) return;
        sendCmd(0x8D); sendCmd(0x14);
        sendCmd(0xAD); sendCmd(0x8B);
        sendCmd(0xAF);
    }

    bool isReady() const { return ready_; }
    uint8_t address() const { return addr_; }

    void clear() { memset(fb_, 0, sizeof(fb_)); }

    // FLOW[UI-001]: Tampilkan hasil ukur dan kondisi memori di layar OLED
    void renderStatus(const sonometri_dsp::LiveDisplaySnapshot& snap,
                      const sonometri_storage::StorageStats& sto,
                      uint8_t mic_profile_id,
                      const char* ip_str,
                      float battery_pct = 100.0f,
                      bool show_spectrum_page = false) {
        if (!ready_) return;
        (void)mic_profile_id;

        // Pick responsive live dominant Hz (fallback to 10s dominant if set)
        float dom_hz = snap.live_peak_hz;
        if (dom_hz < 20.0f && snap.last_dom_hz_10s != sonometri::kSentinelUnknownDomHz) {
            dom_hz = static_cast<float>(snap.last_dom_hz_10s);
        }

        if (show_spectrum_page) {
            renderAcousticLive(snap.laeq_125ms_dba, dom_hz, snap.oct22_db, snap.wave64);
            return;
        }

        // Page 1: Crisp V7 SLM Hero Page (2x DB digits + SPL bar + LZeq/Bat + Storage + IP)
        clear();
        char line[28];
        if (dom_hz >= 1000.0f) {
            snprintf(line, sizeof(line), "SONOMETRI   %4.2fKHZ", dom_hz / 1000.0f);
        } else if (dom_hz >= 20.0f) {
            snprintf(line, sizeof(line), "SONOMETRI    %4.0fHZ", dom_hz);
        } else {
            snprintf(line, sizeof(line), "SONOMETRI    ----HZ");
        }
        drawTextPx(0, 0, line);
        drawHLine(0, 127, 8);

        // Big 2x SPL readout + Big 2x "DB" unit (strictly DB, clean & readable from afar)
        snprintf(line, sizeof(line), "%5.1f", snap.laeq_125ms_dba);
        drawText2x(4, 11, line);
        drawText2x(72, 11, "DB");

        // Framed Horizontal SPL Bar Meter (20..120 dB) with ticks
        drawHLine(2, 125, 28);
        drawHLine(2, 125, 33);
        setPixel(2, 29, true); setPixel(2, 30, true); setPixel(2, 31, true); setPixel(2, 32, true);
        setPixel(125, 29, true); setPixel(125, 30, true); setPixel(125, 31, true); setPixel(125, 32, true);
        setPixel(34, 27, true); setPixel(64, 27, true); setPixel(94, 27, true);
        float frac = (snap.laeq_125ms_dba - 20.0f) / 100.0f;
        if (frac < 0.0f) frac = 0.0f;
        if (frac > 1.0f) frac = 1.0f;
        int bar_w = static_cast<int>(frac * 120.0f);
        if (bar_w > 0) fillRect(4, 29, bar_w, 4);

        // Secondary row: LZeq (DB) + Battery %
        snprintf(line, sizeof(line), "Z:%4.1fDB   BAT:%3.0f%%", snap.lzeq_125ms_dbz, battery_pct);
        drawTextPx(0, 37, line);

        // Storage Health + Record ID
        const unsigned long long rec_id = (sto.next_record_id > 0u) ? (sto.next_record_id - 1u) : 0u;
        snprintf(line, sizeof(line), "ID:%-5llu  %-8s", rec_id, sonometri::storageHealthName(sto.health));
        drawTextPx(0, 46, line);

        drawHLine(0, 127, 54);
        snprintf(line, sizeof(line), "IP:%-17s", ip_str ? ip_str : "192.168.4.1");
        drawTextPx(0, 56, line);

        flush();
    }

    // Page 2: Exact V7 Live Acoustic Spectrum View (22-band 1/3-octave 63 Hz..8 kHz + 64-pt Soundwave)
    void renderAcousticLive(float laeq_db, float dom_hz,
                            const float oct22_db[sonometri_dsp::kNumOctave22],
                            const int8_t wave64[sonometri_dsp::kWavePoints]) {
        clear();
        char hdr[28];
        if (dom_hz >= 1000.0f) {
            snprintf(hdr, sizeof(hdr), "%5.1fDB    %4.2fKHZ", laeq_db, dom_hz / 1000.0f);
        } else if (dom_hz >= 20.0f) {
            snprintf(hdr, sizeof(hdr), "%5.1fDB     %4.0fHZ", laeq_db, dom_hz);
        } else {
            snprintf(hdr, sizeof(hdr), "%5.1fDB     ----HZ", laeq_db);
        }
        drawTextPx(0, 0, hdr);
        drawHLine(0, 127, 8);

        // 22-Band 1/3-Octave Spectrum (y=10..38, max height 28 px, 30..105 dB range)
        constexpr int kSpecBottom = 38;
        constexpr int kSpecMaxH   = 28;
        drawHLine(0, 127, 39);
        for (int b = 0; b < static_cast<int>(sonometri_dsp::kNumOctave22); ++b) {
            float norm = (oct22_db[b] - 30.0f) / 75.0f;
            if (norm < 0.0f) norm = 0.0f;
            if (norm > 1.0f) norm = 1.0f;
            int h = static_cast<int>(norm * static_cast<float>(kSpecMaxH) + 0.5f);
            if (h < 1) h = 1;
            const int x = 9 + b * 5; // 22 * 5 = 110 px centered in 128 px
            fillRect(x, kSpecBottom - h + 1, 4, h);
        }

        // 64-Point Real-Time Soundwave Oscilloscope (y=41..63, center y=52, amplitude +-10 px)
        constexpr int kWaveCenter = 52;
        int prev_x = 0;
        int prev_y = kWaveCenter - (static_cast<int>(wave64[0]) * 10) / 127;
        for (int i = 1; i < static_cast<int>(sonometri_dsp::kWavePoints); ++i) {
            int x = i * 2;
            int y = kWaveCenter - (static_cast<int>(wave64[i]) * 10) / 127;
            if (y < 41) y = 41;
            if (y > 63) y = 63;
            drawLine(prev_x, prev_y, x, y);
            prev_x = x;
            prev_y = y;
        }

        flush();
    }

private:
    bool sendCmd(uint8_t cmd) {
        Wire.beginTransmission(addr_);
        Wire.write(static_cast<uint8_t>(0x00));
        Wire.write(cmd);
        return Wire.endTransmission() == 0;
    }

    inline void setPixel(int x, int y, bool on = true) {
        if (x < 0 || x >= 128 || y < 0 || y >= 64) return;
        const size_t idx = static_cast<size_t>(x) + static_cast<size_t>(y >> 3) * 128u;
        const uint8_t bit = static_cast<uint8_t>(1u << (y & 7));
        if (on) fb_[idx] |= bit;
        else    fb_[idx] &= static_cast<uint8_t>(~bit);
    }

    void drawHLine(int x0, int x1, int y) {
        if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
        for (int x = x0; x <= x1; ++x) setPixel(x, y, true);
    }

    void fillRect(int x, int y, int w, int h) {
        for (int yy = y; yy < y + h; ++yy) {
            for (int xx = x; xx < x + w; ++xx) {
                setPixel(xx, yy, true);
            }
        }
    }

    void drawLine(int x0, int y0, int x1, int y1) {
        int dx = abs(x1 - x0), sx = (x0 < x1) ? 1 : -1;
        int dy = -abs(y1 - y0), sy = (y0 < y1) ? 1 : -1;
        int err = dx + dy;
        while (true) {
            setPixel(x0, y0, true);
            if (x0 == x1 && y0 == y1) break;
            int e2 = 2 * err;
            if (e2 >= dy) { err += dy; x0 += sx; }
            if (e2 <= dx) { err += dx; y0 += sy; }
        }
    }

    void drawTextPx(int x, int y, const char* s) {
        if (!s) return;
        for (; *s && x <= 122; ++s, x += 6) {
            const uint8_t* g = glyph5x7(*s);
            for (int col = 0; col < 5; ++col) {
                const uint8_t bits = g[col];
                for (int row = 0; row < 7; ++row) {
                    if ((bits >> row) & 1u) setPixel(x + col, y + row, true);
                }
            }
        }
    }

    void drawText2x(int x, int y, const char* s) {
        if (!s) return;
        for (; *s && x <= 118; ++s, x += 12) {
            const uint8_t* g = glyph5x7(*s);
            for (int col = 0; col < 5; ++col) {
                const uint8_t bits = g[col];
                for (int row = 0; row < 7; ++row) {
                    if ((bits >> row) & 1u) fillRect(x + col * 2, y + row * 2, 2, 2);
                }
            }
        }
    }

    void flush() {
        if (addr_ == 0u || !ready_) return;
        const uint8_t col_off = use_ssd1306_ ? 0u : 2u;
        for (uint8_t page = 0u; page < 8u; ++page) {
            if (!sendCmd(static_cast<uint8_t>(0xB0u | page)) ||
                !sendCmd(static_cast<uint8_t>(0x00u | (col_off & 0x0Fu))) ||
                !sendCmd(static_cast<uint8_t>(0x10u | ((col_off >> 4) & 0x0Fu)))) {
                if (++err_streak_ >= 3u) ready_ = false;
                return;
            }
            for (int col = 0; col < 128; col += 16) {
                Wire.beginTransmission(addr_);
                Wire.write(static_cast<uint8_t>(0x40));
                Wire.write(&fb_[page * 128 + col], 16);
                if (Wire.endTransmission() != 0) {
                    if (++err_streak_ >= 3u) ready_ = false;
                    return;
                }
            }
        }
        err_streak_ = 0u;
    }

    static const uint8_t* glyph5x7(char c) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        static const uint8_t kBlank[5]   = {0, 0, 0, 0, 0};
        static const uint8_t kDash[5]    = {0x08, 0x08, 0x08, 0x08, 0x08};
        static const uint8_t kDot[5]     = {0x00, 0x60, 0x60, 0x00, 0x00};
        static const uint8_t kColon[5]   = {0x00, 0x36, 0x36, 0x00, 0x00};
        static const uint8_t kSlash[5]   = {0x20, 0x10, 0x08, 0x04, 0x02};
        static const uint8_t kPercent[5] = {0x23, 0x13, 0x08, 0x64, 0x62};
        static const uint8_t kDigits[10][5] = {
            {0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x42,0x61,0x51,0x49,0x46},
            {0x21,0x41,0x45,0x4B,0x31},{0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},
            {0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},{0x36,0x49,0x49,0x49,0x36},
            {0x06,0x49,0x49,0x29,0x1E}
        };
        static const uint8_t kAlpha[26][5] = {
            {0x7E,0x11,0x11,0x11,0x7E},{0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},
            {0x7F,0x41,0x41,0x22,0x1C},{0x7F,0x49,0x49,0x49,0x41},{0x7F,0x09,0x09,0x09,0x01},
            {0x3E,0x41,0x49,0x49,0x7A},{0x7F,0x08,0x08,0x08,0x7F},{0x00,0x41,0x7F,0x41,0x00},
            {0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},{0x7F,0x40,0x40,0x40,0x40},
            {0x7F,0x02,0x0C,0x02,0x7F},{0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},
            {0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},{0x7F,0x09,0x19,0x29,0x46},
            {0x46,0x49,0x49,0x49,0x31},{0x01,0x01,0x7F,0x01,0x01},{0x3F,0x40,0x40,0x40,0x3F},
            {0x1F,0x20,0x40,0x20,0x1F},{0x3F,0x40,0x38,0x40,0x3F},{0x63,0x14,0x08,0x14,0x63},
            {0x07,0x08,0x70,0x08,0x07},{0x61,0x51,0x49,0x45,0x43}
        };
        if (c >= '0' && c <= '9') return kDigits[c - '0'];
        if (c >= 'A' && c <= 'Z') return kAlpha[c - 'A'];
        if (c == '-') return kDash;
        if (c == '.') return kDot;
        if (c == ':') return kColon;
        if (c == '/') return kSlash;
        if (c == '%') return kPercent;
        return kBlank;
    }

    bool    ready_       = false;
    bool    use_ssd1306_ = false;
    uint8_t addr_        = 0u;
    uint8_t err_streak_  = 0u;
    uint8_t fb_[1024]{};
};

} // namespace sonometri_oled
