#pragma once

#include <Arduino.h>
#include <Wire.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "sonometri_types.h"
#include "sonometri_dsp.h"
#include "sonometri_storage.h"

// ============================================================================
// SONOMETRI V1 — Zero-Dependency 128x64 I2C OLED (SH1106 / SSD1306)
// ============================================================================
// Displays live 10 s LAeq / LZeq, dominant Hz (or "---" when UNKNOWN),
// 125 ms energy bar, storage health (SEHAT/TERTUNDA/GAGAL/OVERFLOW),
// and mic profile (MIC-0M/1M/10M) on Aux I2C (SDA=47, SCL=21).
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
            0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0xAF
        };
        for (size_t i = 0; i < sizeof(kInitCmds); ++i) {
            sendCmd(kInitCmds[i]);
        }
        ready_ = true;
        clear();
        flush();
        return true;
    }

    bool isReady() const { return ready_; }
    uint8_t address() const { return addr_; }

    void clear() { memset(fb_, 0, sizeof(fb_)); }

    // FLOW[UI-001]: Tampilkan hasil ukur dan kondisi memori di layar OLED
    void renderStatus(const sonometri_dsp::LiveDisplaySnapshot& snap,
                      const sonometri_storage::StorageStats& sto,
                      uint8_t mic_profile_id,
                      const char* ip_str) {
        if (!ready_) return;
        clear();

        char line[32];
        // Row 0: Header + Storage Health
        snprintf(line, sizeof(line), "SNM1 %s %s",
                 sonometri::micProfileName(mic_profile_id),
                 sonometri::storageHealthName(sto.health));
        drawText(0, 0, line);
        drawHLine(0, 9, 128);

        // Row 1-2: LAeq,10s & LZeq,10s (units explicitly dBA / dBZ)
        snprintf(line, sizeof(line), "LA10:%5.1f dBA", snap.last_laeq_10s_dba);
        drawText(0, 12, line);
        snprintf(line, sizeof(line), "LZ10:%5.1f dBZ", snap.last_lzeq_10s_dbz);
        drawText(0, 22, line);

        // Row 3: Dominant Hz (never 0 Hz!) + 125ms live dBA
        if (snap.last_dom_hz_10s != sonometri::kSentinelUnknownDomHz) {
            snprintf(line, sizeof(line), "DOM:%4uHz L:%4.1f",
                     static_cast<unsigned>(snap.last_dom_hz_10s), snap.laeq_125ms_dba);
        } else {
            snprintf(line, sizeof(line), "DOM:----Hz L:%4.1f", snap.laeq_125ms_dba);
        }
        drawText(0, 32, line);

        // Row 4: 125 ms level bar (30..110 dBA)
        int bar_w = static_cast<int>((snap.laeq_125ms_dba - 30.0f) * (126.0f / 80.0f));
        if (bar_w < 0) bar_w = 0;
        if (bar_w > 126) bar_w = 126;
        drawHLine(0, 42, 128);
        for (int x = 1; x <= bar_w; ++x) {
            setPixel(x, 44, true);
            setPixel(x, 45, true);
            setPixel(x, 46, true);
        }
        drawHLine(0, 48, 128);

        // Row 5: Records count + IP
        snprintf(line, sizeof(line), "ID:%llu %s",
                 static_cast<unsigned long long>(sto.next_record_id > 0u ? sto.next_record_id - 1u : 0u),
                 ip_str ? ip_str : "");
        drawText(0, 52, line);
        flush();
    }

private:
    void sendCmd(uint8_t cmd) {
        Wire.beginTransmission(addr_);
        Wire.write(static_cast<uint8_t>(0x00));
        Wire.write(cmd);
        Wire.endTransmission();
    }

    void setPixel(int x, int y, bool on) {
        if (x < 0 || x >= 128 || y < 0 || y >= 64) return;
        const size_t idx = static_cast<size_t>(x) + static_cast<size_t>(y / 8) * 128u;
        const uint8_t bit = static_cast<uint8_t>(1u << (y & 7));
        if (on) fb_[idx] |= bit;
        else    fb_[idx] &= static_cast<uint8_t>(~bit);
    }

    void drawHLine(int x0, int y, int w) {
        for (int i = 0; i < w; ++i) setPixel(x0 + i, y, true);
    }

    // Compact 5x7 ASCII glyph renderer (digits, uppercase, punctuation)
    void drawChar(int x, int y, char c) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        const uint8_t* g = glyph5x7(c);
        for (int col = 0; col < 5; ++col) {
            const uint8_t bits = g[col];
            for (int row = 0; row < 7; ++row) {
                if ((bits >> row) & 1u) setPixel(x + col, y + row, true);
            }
        }
    }

    void drawText(int x, int y, const char* s) {
        if (!s) return;
        for (; *s && x <= 122; ++s, x += 6) {
            drawChar(x, y, *s);
        }
    }

    void flush() {
        const uint8_t col_off = use_ssd1306_ ? 0u : 2u;
        for (uint8_t page = 0u; page < 8u; ++page) {
            sendCmd(static_cast<uint8_t>(0xB0u | page));
            sendCmd(static_cast<uint8_t>(0x00u | (col_off & 0x0Fu)));
            sendCmd(static_cast<uint8_t>(0x10u | ((col_off >> 4) & 0x0Fu)));
            for (int col = 0; col < 128; col += 16) {
                Wire.beginTransmission(addr_);
                Wire.write(static_cast<uint8_t>(0x40));
                Wire.write(&fb_[page * 128 + col], 16);
                Wire.endTransmission();
            }
        }
    }

    static const uint8_t* glyph5x7(char c) {
        static const uint8_t kBlank[5] = {0, 0, 0, 0, 0};
        static const uint8_t kDash[5]  = {0x08, 0x08, 0x08, 0x08, 0x08};
        static const uint8_t kDot[5]   = {0x00, 0x60, 0x60, 0x00, 0x00};
        static const uint8_t kColon[5] = {0x00, 0x36, 0x36, 0x00, 0x00};
        static const uint8_t kSlash[5] = {0x20, 0x10, 0x08, 0x04, 0x02};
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
        return kBlank;
    }

    bool    ready_       = false;
    bool    use_ssd1306_ = false;
    uint8_t addr_        = 0u;
    uint8_t fb_[1024]{};
};

} // namespace sonometri_oled
