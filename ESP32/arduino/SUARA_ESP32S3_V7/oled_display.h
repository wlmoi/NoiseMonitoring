#pragma once

#include <Arduino.h>
#include <Wire.h>
#include <stdint.h>
#include <string.h>

// ============================================================================
// SUARA V7 — Zero-Dependency OLED 1.3" 128x64 I2C Driver (SH1106 / SSD1306)
// ============================================================================
// Wiring on ESP32-S3 WROOM N16R8 CAM (Aux I2C, isolated from OV5640 camera):
//   VCC -> 3.3V | GND -> GND | SDA -> GPIO47 | SCL -> GPIO21
// Default controller: SH1106 (standard for 1.3" 128x64 I2C OLED, col offset +2)
// Set use_ssd1306=true if using a 0.96" SSD1306 module (col offset 0).
// ============================================================================

namespace suara_oled {

class Oled128x64 {
public:
    bool begin(bool use_ssd1306 = false) {
        use_ssd1306_ = use_ssd1306;
        addr_ = 0;

        // Guard against stuck-LOW SDA (e.g. unpowered/swapped OLED clamping SDA to GND):
        // if reserved dummy addresses 0x03 & 0x04 both ACK, the bus is shorted LOW, not a real OLED!
        auto probeAddr = [](uint8_t a) -> bool {
            Wire.beginTransmission(a);
            return Wire.endTransmission() == 0;
        };
        if (probeAddr(0x03) && probeAddr(0x04)) {
            ready_ = false;
            return false;
        }

        for (uint8_t candidate : {static_cast<uint8_t>(0x3C), static_cast<uint8_t>(0x3D)}) {
            if (probeAddr(candidate)) {
                addr_ = candidate;
                break;
            }
        }
        if (addr_ == 0) {
            ready_ = false;
            return false;
        }

        // Standard SH1106 / SSD1306 init sequence
        static const uint8_t kInitCmds[] = {
            0xAE,       // Display OFF
            0xD5, 0x80, // Display clock divide
            0xA8, 0x3F, // Multiplex ratio 64 (1/64 duty)
            0xD3, 0x00, // Display offset = 0
            0x40,       // Start line = 0
            0x8D, 0x14, // Charge pump ON (SSD1306)
            0xAD, 0x8B, // DC-DC ON (SH1106)
            0xA1,       // Segment remap (col 127 -> SEG0)
            0xC8,       // COM scan direction remapped
            0xDA, 0x12, // COM pins hardware config
            0x81, 0xCF, // Crisp bright contrast (readable indoors & outdoors)
            0xD9, 0xF1, // Pre-charge period
            0xDB, 0x40, // VCOMH deselect level
            0xA4,       // Resume RAM content display
            0xA6,       // Normal (non-inverted) display
            0xAF        // Display ON
        };

        for (size_t i = 0; i < sizeof(kInitCmds); ++i) {
            if (!sendCmd(kInitCmds[i])) {
                ready_ = false;
                return false;
            }
        }

        clear();
        drawText(0, 0, "SUARA V7 ESP32-S3");
        drawText(0, 2, "OLED 1.3 INCH OK");
        drawText(0, 4, "INITIALIZING...");
        ready_ = flush();
        return ready_;
    }

    // Re-assert display ON & charge pump (recovers screen automatically after VCC glitch/replug)
    bool ensureDisplayOn() {
        if (addr_ == 0) return false;
        // Detect stuck-LOW bus before sending commands
        Wire.beginTransmission(0x03);
        const bool ghost1 = (Wire.endTransmission() == 0);
        Wire.beginTransmission(0x04);
        const bool ghost2 = (Wire.endTransmission() == 0);
        if (ghost1 && ghost2) {
            ready_ = false;
            return false;
        }
        bool ok = true;
        ok = ok && sendCmd(0x8D) && sendCmd(0x14);
        ok = ok && sendCmd(0xAD) && sendCmd(0x8B);
        ok = ok && sendCmd(0xAF);
        if (!ok) ready_ = false;
        return ok;
    }

    bool ready() const { return ready_; }
    uint8_t address() const { return addr_; }

    // Hardware display + DC-DC charge-pump power toggle (for EMI diagnostics & low-noise mode)
    void setDisplayPower(bool on) {
        if (addr_ == 0) return;
        if (on) {
            sendCmd(0x8D); sendCmd(0x14); // SSD1306 charge pump ON
            sendCmd(0xAD); sendCmd(0x8B); // SH1106 DC-DC ON
            sendCmd(0xAF);                // Display ON
        } else {
            sendCmd(0xAE);                // Display OFF
            sendCmd(0xAD); sendCmd(0x8A); // SH1106 DC-DC OFF
            sendCmd(0x8D); sendCmd(0x10); // SSD1306 charge pump OFF
        }
    }

    void clear() {
        memset(fb_, 0, sizeof(fb_));
    }

    // Draw ASCII text at pixel X (0..122), page row (0..7, each row = 8 px high)
    void drawText(int x, int page, const char* text) {
        if (!text || page < 0 || page >= 8) return;
        while (*text && x <= 122) {
            drawChar(x, page, *text++);
            x += 6;
        }
    }

    // Draw crisp 2x scaled large text (10x14 px per char) at pixel (x, y) for big LAeq readout
    void drawText2x(int x, int y, const char* text) {
        if (!text) return;
        uint8_t g[5];
        while (*text && x <= 118) {
            getGlyph5x7(*text++, g);
            for (int col = 0; col < 5; ++col) {
                for (int row = 0; row < 7; ++row) {
                    if (g[col] & (1u << row)) {
                        fillRect(x + col * 2, y + row * 2, 2, 2);
                    }
                }
            }
            x += 12;
        }
    }

    inline void setPixel(int x, int y, bool on = true) {
        if (x < 0 || x >= 128 || y < 0 || y >= 64) return;
        const size_t idx = static_cast<size_t>(y >> 3) * 128u + static_cast<size_t>(x);
        const uint8_t mask = static_cast<uint8_t>(1u << (y & 7));
        if (on) fb_[idx] |= mask;
        else    fb_[idx] &= static_cast<uint8_t>(~mask);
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

    // Live Acoustic Instrument View:
    //   Row 0 (y=0..7)   : LAeq (dBA) + Dominant Frequency (Hz)
    //   Mid   (y=10..39) : 22-band 1/3-Octave real-time bar graph (63 Hz .. 8 kHz)
    //   Bot   (y=42..63) : 64-point real-time Soundwave (Oscilloscope)
    void renderAcousticLive(float laeq_db, float dom_hz,
                            const float oct22_db[22], const int8_t wave64[64]) {
        clear();

        // 1. Header: LAeq + Dominant Freq
        char hdr[24];
        if (dom_hz >= 1000.0f) {
            snprintf(hdr, sizeof(hdr), "%4.1fDB F:%4.1fKHZ", laeq_db, dom_hz / 1000.0f);
        } else {
            snprintf(hdr, sizeof(hdr), "%4.1fDB F:%4.0fHZ", laeq_db, dom_hz);
        }
        drawText(0, 0, hdr);
        drawHLine(0, 127, 8);

        // 2. 22-Band 1/3-Octave Spectrum (y=10..39, max height 29 px, 35..100 dB range)
        constexpr int kSpecBottom = 39;
        constexpr int kSpecMaxH   = 29;
        drawHLine(0, 127, 40);
        for (int b = 0; b < 22; ++b) {
            float norm = (oct22_db[b] - 35.0f) / 65.0f; // 35 dB -> 0 px, 100 dB -> 29 px
            if (norm < 0.0f) norm = 0.0f;
            if (norm > 1.0f) norm = 1.0f;
            int h = static_cast<int>(norm * static_cast<float>(kSpecMaxH) + 0.5f);
            if (h < 1) h = 1;
            const int x = 9 + b * 5; // 22 * 5 = 110 px centered in 128 px
            fillRect(x, kSpecBottom - h + 1, 4, h);
        }

        // 3. Live Soundwave (y=42..63, center y=52, amplitude +-10 px)
        constexpr int kWaveCenter = 52;
        int prev_x = 0;
        int prev_y = kWaveCenter - (static_cast<int>(wave64[0]) * 10) / 127;
        for (int i = 1; i < 64; ++i) {
            int x = i * 2;
            int y = kWaveCenter - (static_cast<int>(wave64[i]) * 10) / 127;
            if (y < 42) y = 42;
            if (y > 63) y = 63;
            drawLine(prev_x, prev_y, x, y);
            prev_x = x;
            prev_y = y;
        }

        flush();
    }

    // Live Computer Vision + Audio-Visual V7 Status Page:
    //   Row 0: Camera status (OV5640 / NOCAM) + Measured AI FPS
    //   Row 2: LAeq (dBA) + Inference latency (ms)
    //   Row 3: Visual detections + Motorcycle / Car counts
    //   Row 4: Truck / Heavy Vehicle counts
    //   Row 5: Dominant active acoustic source + TFLite/Base tag
    //   Row 7: Active IP address for Web UI
    void renderVisionCvLive(bool cam_ok, float ai_fps, uint32_t infer_us,
                            float laeq_db, uint8_t det_count,
                            uint16_t cnt_m, uint16_t cnt_c,
                            uint16_t cnt_t, uint16_t cnt_h,
                            const char* top_src, bool tflite_ok,
                            const char* ip_str) {
        clear();
        char line[24];

        snprintf(line, sizeof(line), "%s %4.1fFPS", cam_ok ? "OV5640 OK" : "CAM:NONE ", ai_fps);
        drawText(0, 0, line);
        drawHLine(0, 127, 9);

        snprintf(line, sizeof(line), "LAEQ:%4.1F AI:%2.0FMS", laeq_db, static_cast<float>(infer_us) / 1000.0f);
        drawText(0, 2, line);

        snprintf(line, sizeof(line), "DET:%2u M:%2u C:%2u", det_count, cnt_m % 100u, cnt_c % 100u);
        drawText(0, 3, line);

        snprintf(line, sizeof(line), "       T:%2u H:%2u", cnt_t % 100u, cnt_h % 100u);
        drawText(0, 4, line);

        snprintf(line, sizeof(line), "SRC:%-8s %s", top_src ? top_src : "BG", tflite_ok ? "INT8" : "BASE");
        drawText(0, 5, line);

        drawHLine(0, 127, 54);
        snprintf(line, sizeof(line), "IP:%-17s", ip_str ? ip_str : "192.168.4.1");
        drawText(0, 7, line);

        flush();
    }

    // Live IEC 61672 Class 1 Design-Target SLM Hero Page (128x64, crystal-clear 2x Big LAeq!):
    //   y=0..7   : SUARA SLM + Dominant Frequency (Hz / kHz)
    //   y=11..25 : BIG 2x LAeq Readout (e.g. "58.4") + "DBA"
    //   y=28..33 : Live Horizontal SPL Bar Meter (20..110 dBA)
    //   y=37..44 : LCeq + LZeq
    //   y=46..53 : L10 + L50 + L90
    //   y=56..63 : Active Wi-Fi IP Address
    void renderSlmMetricsLive(float laeq_1s, float laeq_sess,
                              float lceq, float lzeq,
                              float laf, float las,
                              float l10, float l50, float l90,
                              float dom_hz, const char* ip_str) {
        clear();
        char line[24];
        (void)laeq_sess; (void)laf; (void)las;

        if (dom_hz >= 1000.0f) {
            snprintf(line, sizeof(line), "SUARA SLM  %4.1FKHZ", dom_hz / 1000.0f);
        } else {
            snprintf(line, sizeof(line), "SUARA SLM   %4.0FHZ", dom_hz);
        }
        drawText(0, 0, line);
        drawHLine(0, 127, 9);

        // Big 2x LAeq readout (10x14 px per character -> super legible from afar!)
        snprintf(line, sizeof(line), "%5.1F", laeq_1s);
        drawText2x(2, 12, line);
        drawText(68, 2, "DBA LAEQ");

        // Horizontal SPL bar meter (20..110 dBA)
        drawHLine(2, 125, 29);
        drawHLine(2, 125, 34);
        setPixel(2, 30); setPixel(2, 31); setPixel(2, 32); setPixel(2, 33);
        setPixel(125, 30); setPixel(125, 31); setPixel(125, 32); setPixel(125, 33);
        float frac = (laeq_1s - 20.0f) / 90.0f;
        if (frac < 0.0f) frac = 0.0f;
        if (frac > 1.0f) frac = 1.0f;
        int bar_w = static_cast<int>(frac * 120.0f);
        if (bar_w > 0) fillRect(4, 30, bar_w, 4);

        snprintf(line, sizeof(line), "C:%4.1F Z:%4.1F L90:%2.0F", lceq, lzeq, l90);
        drawText(0, 5, line);

        snprintf(line, sizeof(line), "L10:%2.0F L50:%2.0F", l10, l50);
        drawText(0, 6, line);

        snprintf(line, sizeof(line), "IP:%-17s", ip_str ? ip_str : "192.168.4.1");
        drawText(0, 7, line);

        flush();
    }

    // Push 128x64 framebuffer (8 pages x 128 bytes) over I2C; returns false if disconnected/NACK
    bool flush() {
        if (addr_ == 0) {
            ready_ = false;
            return false;
        }
        const uint8_t col_low = use_ssd1306_ ? 0x00 : 0x02; // SH1106 1.3" uses +2 col offset
        for (uint8_t page = 0; page < 8; ++page) {
            if (!sendCmd(static_cast<uint8_t>(0xB0 + page)) ||
                !sendCmd(col_low) ||
                !sendCmd(0x10)) {
                ready_ = false;
                return false;
            }

            const uint8_t* row = fb_ + static_cast<size_t>(page) * 128u;
            // Send in 16-byte chunks to stay within Wire buffer
            for (size_t off = 0; off < 128u; off += 16u) {
                Wire.beginTransmission(addr_);
                Wire.write(0x40); // Data stream control byte
                Wire.write(row + off, 16u);
                if (Wire.endTransmission() != 0) {
                    ready_ = false;
                    return false;
                }
            }
        }
        return true;
    }

private:
    bool sendCmd(uint8_t cmd) {
        Wire.beginTransmission(addr_);
        Wire.write(0x00); // Command control byte
        Wire.write(cmd);
        return Wire.endTransmission() == 0;
    }

    static void getGlyph5x7(char c, uint8_t out[5]) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        switch (c) {
            case '0': { const uint8_t g[5]={0x3E,0x51,0x49,0x45,0x3E}; memcpy(out,g,5); return; }
            case '1': { const uint8_t g[5]={0x00,0x42,0x7F,0x40,0x00}; memcpy(out,g,5); return; }
            case '2': { const uint8_t g[5]={0x42,0x61,0x51,0x49,0x46}; memcpy(out,g,5); return; }
            case '3': { const uint8_t g[5]={0x21,0x41,0x45,0x4B,0x31}; memcpy(out,g,5); return; }
            case '4': { const uint8_t g[5]={0x18,0x14,0x12,0x7F,0x10}; memcpy(out,g,5); return; }
            case '5': { const uint8_t g[5]={0x27,0x45,0x45,0x45,0x39}; memcpy(out,g,5); return; }
            case '6': { const uint8_t g[5]={0x3C,0x4A,0x49,0x49,0x30}; memcpy(out,g,5); return; }
            case '7': { const uint8_t g[5]={0x01,0x71,0x09,0x05,0x03}; memcpy(out,g,5); return; }
            case '8': { const uint8_t g[5]={0x36,0x49,0x49,0x49,0x36}; memcpy(out,g,5); return; }
            case '9': { const uint8_t g[5]={0x06,0x49,0x49,0x29,0x1E}; memcpy(out,g,5); return; }
            case 'A': { const uint8_t g[5]={0x7E,0x11,0x11,0x11,0x7E}; memcpy(out,g,5); return; }
            case 'B': { const uint8_t g[5]={0x7F,0x49,0x49,0x49,0x36}; memcpy(out,g,5); return; }
            case 'C': { const uint8_t g[5]={0x3E,0x41,0x41,0x41,0x22}; memcpy(out,g,5); return; }
            case 'D': { const uint8_t g[5]={0x7F,0x41,0x41,0x22,0x1C}; memcpy(out,g,5); return; }
            case 'E': { const uint8_t g[5]={0x7F,0x49,0x49,0x49,0x41}; memcpy(out,g,5); return; }
            case 'F': { const uint8_t g[5]={0x7F,0x09,0x09,0x09,0x01}; memcpy(out,g,5); return; }
            case 'G': { const uint8_t g[5]={0x3E,0x41,0x49,0x49,0x7A}; memcpy(out,g,5); return; }
            case 'H': { const uint8_t g[5]={0x7F,0x08,0x08,0x08,0x7F}; memcpy(out,g,5); return; }
            case 'I': { const uint8_t g[5]={0x00,0x41,0x7F,0x41,0x00}; memcpy(out,g,5); return; }
            case 'J': { const uint8_t g[5]={0x20,0x40,0x41,0x3F,0x01}; memcpy(out,g,5); return; }
            case 'K': { const uint8_t g[5]={0x7F,0x08,0x14,0x22,0x41}; memcpy(out,g,5); return; }
            case 'L': { const uint8_t g[5]={0x7F,0x40,0x40,0x40,0x40}; memcpy(out,g,5); return; }
            case 'M': { const uint8_t g[5]={0x7F,0x02,0x0C,0x02,0x7F}; memcpy(out,g,5); return; }
            case 'N': { const uint8_t g[5]={0x7F,0x04,0x08,0x10,0x7F}; memcpy(out,g,5); return; }
            case 'O': { const uint8_t g[5]={0x3E,0x41,0x41,0x41,0x3E}; memcpy(out,g,5); return; }
            case 'P': { const uint8_t g[5]={0x7F,0x09,0x09,0x09,0x06}; memcpy(out,g,5); return; }
            case 'Q': { const uint8_t g[5]={0x3E,0x41,0x51,0x21,0x5E}; memcpy(out,g,5); return; }
            case 'R': { const uint8_t g[5]={0x7F,0x09,0x19,0x29,0x46}; memcpy(out,g,5); return; }
            case 'S': { const uint8_t g[5]={0x46,0x49,0x49,0x49,0x31}; memcpy(out,g,5); return; }
            case 'T': { const uint8_t g[5]={0x01,0x01,0x7F,0x01,0x01}; memcpy(out,g,5); return; }
            case 'U': { const uint8_t g[5]={0x3F,0x40,0x40,0x40,0x3F}; memcpy(out,g,5); return; }
            case 'V': { const uint8_t g[5]={0x1F,0x20,0x40,0x20,0x1F}; memcpy(out,g,5); return; }
            case 'W': { const uint8_t g[5]={0x3F,0x40,0x38,0x40,0x3F}; memcpy(out,g,5); return; }
            case 'X': { const uint8_t g[5]={0x63,0x14,0x08,0x14,0x63}; memcpy(out,g,5); return; }
            case 'Y': { const uint8_t g[5]={0x07,0x08,0x70,0x08,0x07}; memcpy(out,g,5); return; }
            case 'Z': { const uint8_t g[5]={0x61,0x51,0x49,0x45,0x43}; memcpy(out,g,5); return; }
            case ':': { const uint8_t g[5]={0x00,0x36,0x36,0x00,0x00}; memcpy(out,g,5); return; }
            case '.': { const uint8_t g[5]={0x00,0x60,0x60,0x00,0x00}; memcpy(out,g,5); return; }
            case '-': { const uint8_t g[5]={0x08,0x08,0x08,0x08,0x08}; memcpy(out,g,5); return; }
            case '/': { const uint8_t g[5]={0x20,0x10,0x08,0x04,0x02}; memcpy(out,g,5); return; }
            case '%': { const uint8_t g[5]={0x23,0x13,0x08,0x64,0x62}; memcpy(out,g,5); return; }
            case '|': { const uint8_t g[5]={0x00,0x00,0x7F,0x00,0x00}; memcpy(out,g,5); return; }
            default:  { memset(out, 0, 5); return; }
        }
    }

    void drawChar(int x, int page, char c) {
        uint8_t glyph[5];
        getGlyph5x7(c, glyph);
        uint8_t* dst = fb_ + static_cast<size_t>(page) * 128u + x;
        for (int i = 0; i < 5; ++i) dst[i] = glyph[i];
        if (x + 5 < 128) dst[5] = 0x00;
    }

    bool ready_ = false;
    bool use_ssd1306_ = false;
    uint8_t addr_ = 0;
    uint8_t fb_[1024]{};
};

} // namespace suara_oled
