#pragma once

#include <Arduino.h>
#include <Wire.h>
#include <stdint.h>
#include <string.h>

// ============================================================================
// SUARA V7 - Zero-Dependency OLED 1.3" 128x64 I2C Driver (SH1106 / SSD1306)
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

        for (uint8_t candidate : {static_cast<uint8_t>(0x3C), static_cast<uint8_t>(0x3D)}) {
            Wire.beginTransmission(candidate);
            if (Wire.endTransmission() == 0) {
                addr_ = candidate;
                break;
            }
        }
        if (addr_ == 0) {
            ready_ = false;
            return false;
        }

        // Standard SH1106 / SSD1306 init sequence (exact verified 10:52 WIB config)
        static const uint8_t kInitCmds[] = {
            0xAE,       // Display OFF
            0xD5, 0xF0, // Higher oscillator freq (shifts charge-pump ripple off 100 Hz)
            0xA8, 0x3F, // Multiplex ratio 64 (1/64 duty)
            0xD3, 0x00, // Display offset = 0
            0x40,       // Start line = 0
            0x8D, 0x14, // Charge pump ON (SSD1306)
            0xAD, 0x8B, // DC-DC ON (SH1106)
            0xA1,       // Segment remap (col 127 -> SEG0)
            0xC8,       // COM scan direction remapped
            0xDA, 0x12, // COM pins hardware config
            0x81, 0x06, // Ultra-low-EMI contrast (minimizes 3.3V charge-pump ripple into INMP441)
            0xD9, 0x22, // Gentle pre-charge period (lower current spikes on shared 3.3V rail)
            0xDB, 0x20, // Lower VCOMH deselect level (less switching ripple)
            0xA4,       // Resume RAM content display
            0xA6,       // Normal (non-inverted) display
            0xAF        // Display ON
        };

        for (size_t i = 0; i < sizeof(kInitCmds); ++i) {
            sendCmd(kInitCmds[i]);
        }

        clear();
        drawText(0, 0, "SONOMETRI IEC 61672");
        drawText(0, 2, "OLED 1.3 INCH OK");
        drawText(0, 4, "LOADING SENSOR...");
        flush();

        ready_ = true;
        return true;
    }

    bool ready() const { return ready_; }
    uint8_t address() const { return addr_; }

    // Hardware display + DC-DC charge-pump power toggle (for EMI diagnostics & low-noise mode)
    void setContrast(uint8_t val) {
        if (addr_ == 0) return;
        sendCmd(0x81); sendCmd(val);
    }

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

    // Draw 5x7 ASCII text at exact pixel (x, y) for sharp non-overlapping IEC layouts
    void drawTextPx(int x, int y, const char* text) {
        if (!text) return;
        uint8_t g[5];
        while (*text && x <= 122) {
            getGlyph5x7(*text++, g);
            for (int col = 0; col < 5; ++col) {
                for (int row = 0; row < 7; ++row) {
                    if (g[col] & (1u << row)) {
                        setPixel(x + col, y + row, true);
                    }
                }
            }
            x += 6;
        }
    }

    // Draw 5x7 ASCII text inverted (black glyphs on white pill/banner) for human-scannable headers
    void drawTextPxInverted(int x, int y, const char* text) {
        if (!text) return;
        uint8_t g[5];
        while (*text && x <= 122) {
            getGlyph5x7(*text++, g);
            for (int col = 0; col < 5; ++col) {
                for (int row = 0; row < 7; ++row) {
                    if (g[col] & (1u << row)) {
                        setPixel(x + col, y + row, false);
                    }
                }
            }
            x += 6;
        }
    }

    // Draw a crisp left-label + right-aligned value row for tabular human readability
    void drawMetricRow(int y, const char* label, const char* value) {
        if (label && label[0]) drawTextPx(1, y, label);
        if (value && value[0]) {
            const int vw = static_cast<int>(strlen(value)) * 6 - 1;
            int vx = 127 - vw;
            if (vx < 0) vx = 0;
            drawTextPx(vx, y, value);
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

    void clearRect(int x, int y, int w, int h) {
        for (int yy = y; yy < y + h; ++yy) {
            for (int xx = x; xx < x + w; ++xx) {
                setPixel(xx, yy, false);
            }
        }
    }

    void drawVLine(int x, int y0, int y1) {
        if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
        for (int y = y0; y <= y1; ++y) setPixel(x, y, true);
    }

    // Crisp 3x5 mini uppercase/numeric font (4 px stride) for exact axis ticks (dB / Hz)
    void drawMiniText3x5(int x, int y, const char* text) {
        if (!text) return;
        uint8_t rows[5];
        while (*text && x <= 125) {
            getGlyph3x5(*text++, rows);
            for (int r = 0; r < 5; ++r) {
                for (int c = 0; c < 3; ++c) {
                    if (rows[r] & (1u << (2 - c))) {
                        setPixel(x + c, y + r, true);
                    }
                }
            }
            x += 4;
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

    // Live Acoustic Instrument View (IEC 61672 / IEC 61260, unit strictly dB):
    //   y=0..6   : LAeq (dB) + Dominant Frequency (Hz / kHz)
    //   y=10..39 : 22-band 1/3-Octave real-time bar graph (63 Hz .. 8 kHz)
    //   y=42..63 : 64-point real-time Soundwave (Oscilloscope)
    // 3-page UTC-second OLED layout (consistent English):
    //   pageMode 0 (sec 00..19): 22-band 1/3-octave bar graph (63 Hz .. 8 kHz)
    //   pageMode 1 (sec 20..39): LAeq, LZeq, Battery, Location, UTC Clock, Node, Dominant Freq
    //   pageMode 2 (sec 40..59): Concept C Zero-Heat Acoustic Profiler (Frequency Char + Time Char)
    //                            or TinyML Sound Classifier when TinyML is explicitly enabled
    void renderSonometriMinute(bool valid, float laeq, float lzeq, const float bands[22],
                               const char* clockUtc, uint8_t pageMode, bool batteryOk, bool locationOk,
                               float dominantHz = 0.0f, unsigned measurementPhase = 0u,
                               const char* nodeId = "NODE-1", const char* locationText = nullptr,
                               uint8_t refreshDotStep = 0u,
                               const char* soundClassLabel = "WAITING DATA",
                               float soundClassConfPct = 0.0f,
                               bool tinyMlLoaded = false,
                               bool tinyMlEnabled = false,
                               bool minuteReady = false,
                               float laeq60 = 0.0f,
                               float lzeq60 = 0.0f,
                               float dom60Hz = 0.0f,
                               bool hpf5Enabled = true,
                               uint32_t cloudTxOk = 0u,
                               uint32_t cloudPending = 0u,
                               int wifiRssi = 0,
                               float batteryV = 0.0f,
                               int batteryPct = -1,
                               const char* freqCharLabel = "BROADBAND",
                               const char* timeCharLabel = "STEADY",
                               bool tonalDetected = false,
                               float tonePromDb = 0.0f,
                               float lzMinusLaDb = 0.0f,
                               float lafMaxMinusLaeqDb = 0.0f,
                               float l10MinusL90Db = 0.0f,
                               int secToNextMin = -1) {
        (void)minuteReady;
        (void)laeq60;
        (void)lzeq60;
        (void)dom60Hz;
        (void)hpf5Enabled;
        (void)cloudTxOk;
        (void)cloudPending;
        (void)wifiRssi;
        clear();
        drawTextPx(0, 0, clockUtc);
        if (nodeId && nodeId[0]) {
            char nidBuf[10]{};
            snprintf(nidBuf, sizeof(nidBuf), "%.8s", nodeId);
            const int nw = static_cast<int>(strlen(nidBuf)) * 6;
            const int nx = (128 - nw > 74) ? (128 - nw) : 74;
            drawTextPx(nx, 0, nidBuf);
        }
        const char* dots = (refreshDotStep % 3u == 0u) ? "." : ((refreshDotStep % 3u == 1u) ? ".." : "...");
        auto drawStartState = [&]() {
            char line2[22]{};
            if (measurementPhase <= 2u) {
                // Unified single Hardware Startup phase (Hardware Init + UTC Sync + Wait :00)
                drawTextPx(0, 30, "HARDWARE STARTUP");
                if (measurementPhase == 2u && secToNextMin > 0 && secToNextMin <= 60) {
                    snprintf(line2, sizeof(line2), "START :00 (%02dS)%s", secToNextMin, dots);
                } else {
                    snprintf(line2, sizeof(line2), "SYNCING UTC%s", dots);
                }
                drawTextPx(0, 42, line2);
            } else {
                drawTextPx(0, 30, "MEASURING 60S");
                snprintf(line2, sizeof(line2), "IN PROGRESS%s", dots);
                drawTextPx(0, 42, line2);
            }
        };
        auto formatBandHz = [](float hz, char* out, size_t cap) {
            if (fabsf(hz - 31.5f) < 0.25f) {
                snprintf(out, cap, "31.5");
            } else {
                snprintf(out, cap, "%.0f", hz);
            }
        };
        if (pageMode == 1u) {
            if (batteryOk && batteryV > 0.5f) {
                char batBuf[18]{};
                if (batteryPct >= 0) snprintf(batBuf, sizeof(batBuf), "BAT:%.2fV %d%%", batteryV, batteryPct);
                else snprintf(batBuf, sizeof(batBuf), "BAT:%.2fV", batteryV);
                drawTextPx(0, 9, batBuf);
            } else {
                drawTextPx(0, 9, batteryOk ? "BATTERY ON" : "BATTERY --");
            }
            if (locationText && locationText[0]) {
                char locLine[22]{};
                snprintf(locLine, sizeof(locLine), "LOC:%.17s", locationText);
                drawTextPx(0, 17, locLine);
            } else {
                drawTextPx(0, 17, locationOk ? "LOCATION ON" : "LOC:--");
            }
            char frequency[14] = "F --";
            if (valid && dominantHz > 0.0f) {
                char hzNum[10]{};
                formatBandHz(dominantHz, hzNum, sizeof(hzNum));
                snprintf(frequency, sizeof(frequency), "F %sHz", hzNum);
            }
            const int fw = static_cast<int>(strlen(frequency)) * 6;
            const int fx = (128 - fw > 64) ? (128 - fw) : 64;
            drawTextPx(fx, 9, frequency);
            if (!valid) {
                drawStartState();
            } else {
                char value[12];
                drawTextPx(0, 31, "LAEQ");
                snprintf(value, sizeof(value), "%5.1f", laeq);
                drawText2x(29, 26, value);
                drawTextPx(94, 31, "dB(A)");
                drawTextPx(0, 51, "LZEQ");
                snprintf(value, sizeof(value), "%5.1f", lzeq);
                drawText2x(29, 46, value);
                drawTextPx(94, 51, "dB(Z)");
            }
        } else if (pageMode == 2u) {
            if (tinyMlEnabled) {
                drawHLine(0, 127, 8);
                drawTextPx(0, 13, "SOUND CLASSIFIER");
                if (!valid) {
                    drawStartState();
                } else {
                    char lbl[22]{};
                    snprintf(lbl, sizeof(lbl), "%.20s", (soundClassLabel && soundClassLabel[0]) ? soundClassLabel : "UNKNOWN");
                    drawTextPx(0, 26, lbl);

                    char hzNum[10] = "--";
                    if (dominantHz > 0.0f) formatBandHz(dominantHz, hzNum, sizeof(hzNum));
                    char info[24]{};
                    snprintf(info, sizeof(info), "CONF:%3.0f%% F:%sHZ", soundClassConfPct, hzNum);
                    drawTextPx(0, 39, info);

                    char foot[24]{};
                    snprintf(foot, sizeof(foot), "LA:%4.1f  %s", laeq, tinyMlLoaded ? "TINYML" : "DSP-BASE");
                    drawTextPx(0, 53, foot);
                }
            } else {
                // Concept C: Symmetrical Human-Friendly Acoustic Physics Profiler
                // Inverted section banners (FREQ: <STATUS> & TIME: <STATUS>) + tabular right-aligned formulas
                if (!valid) {
                    drawHLine(0, 127, 8);
                    drawStartState();
                } else {
                    const float lzLaClamped   = (lzMinusLaDb > 99.9f) ? 99.9f : ((lzMinusLaDb < -99.9f) ? -99.9f : lzMinusLaDb);
                    const float peakClamped   = (lafMaxMinusLaeqDb > 99.9f) ? 99.9f : ((lafMaxMinusLaeqDb > 0.0f) ? lafMaxMinusLaeqDb : 0.0f);
                    const float spreadClamped = (l10MinusL90Db > 99.9f) ? 99.9f : ((l10MinusL90Db > 0.0f) ? l10MinusL90Db : 0.0f);

                    // Section 1: Frequency Characteristics (Low-EMI clean header: FREQ: <STATUS> + subtle underline)
                    // Avoids solid white fillRect banners to cut OLED charge-pump 315 Hz current ripple by ~70%
                    drawHLine(0, 127, 8);
                    char fBanner[22]{};
                    snprintf(fBanner, sizeof(fBanner), "FREQ: %.14s",
                             (freqCharLabel && freqCharLabel[0]) ? freqCharLabel : "BROADBAND");
                    drawTextPx(1, 10, fBanner);

                    char vLzLa[14]{};
                    snprintf(vLzLa, sizeof(vLzLa), "%+.1f DB", lzLaClamped);
                    drawMetricRow(19, "LZEQ - LAEQ", vLzLa);

                    if (tonalDetected) {
                        char vTone[14]{};
                        snprintf(vTone, sizeof(vTone), "+%.1f DB", (tonePromDb > 0.0f) ? tonePromDb : 0.0f);
                        drawMetricRow(28, "TONE - NBR", vTone);
                    } else {
                        char vDom[14] = "-- HZ";
                        if (dominantHz >= 1000.0f) {
                            const float khz = dominantHz / 1000.0f;
                            if (fabsf(khz - roundf(khz)) < 0.05f) {
                                snprintf(vDom, sizeof(vDom), "%.0f KHZ", khz);
                            } else {
                                snprintf(vDom, sizeof(vDom), "%.1f KHZ", khz);
                            }
                        } else if (dominantHz > 0.0f) {
                            char hzNum[10]{};
                            formatBandHz(dominantHz, hzNum, sizeof(hzNum));
                            snprintf(vDom, sizeof(vDom), "%s HZ", hzNum);
                        }
                        drawMetricRow(28, "DOM FREQ", vDom);
                    }

                    // Section 2: Time Characteristics (Low-EMI divider + clean header: TIME: <STATUS>)
                    drawHLine(0, 127, 36);
                    char tBanner[22]{};
                    snprintf(tBanner, sizeof(tBanner), "TIME: %.14s",
                             (timeCharLabel && timeCharLabel[0]) ? timeCharLabel : "STEADY");
                    drawTextPx(1, 38, tBanner);

                    char vSpread[14]{};
                    snprintf(vSpread, sizeof(vSpread), "%.1f DB", spreadClamped);
                    drawMetricRow(47, "L10 - L90", vSpread);

                    char vPeak[14]{};
                    snprintf(vPeak, sizeof(vPeak), "+%.1f DB", peakClamped);
                    drawMetricRow(56, "LAFMAX - LAEQ", vPeak);
                }
            }
        } else {
            if (!valid) {
                drawHLine(0, 127, 9);
                drawStartState();
            } else {
                // Strictly linear +15 dB = 9 px (3 px per 5 dB) Octave Band Graph: 25..100 dB (75 dB = 45 px exact, y=55..10)
                // Every single tick labeled (25, 40, 55, 70, 85, 100 dB), zero skipped numbers, dotted guide at each level!
                clear();

                // 1. Top row (y=0..4): "DB" above Y-axis on left + compact UTC & Node on right
                drawMiniText3x5(5, 0, "DB");
                char miniHdr[20]{};
                char hhmmss[9]{};
                if (clockUtc && strlen(clockUtc) >= 8u) {
                    memcpy(hhmmss, clockUtc, 8u);
                    hhmmss[8] = '\0';
                } else {
                    snprintf(hhmmss, sizeof(hhmmss), "--:--:--");
                }
                snprintf(miniHdr, sizeof(miniHdr), "%s %.6s", hhmmss, (nodeId && nodeId[0]) ? nodeId : "NODE");
                const int hw = static_cast<int>(strlen(miniHdr)) * 4 - 1;
                const int hx = (127 - hw > 20) ? (127 - hw) : 20;
                drawMiniText3x5(hx, 0, miniHdr);

                // 2. Axes: Y-axis at x=16 (y=8..55), X-axis at y=55 (x=16..115) with "HZ" at right tip
                drawVLine(16, 8, 55);
                drawHLine(16, 115, 55);

                // 3. Y-Axis strictly linear ticks & labels (+15 dB = 9 px exact: 100->y10, 85->y19, 70->y28, 55->y37, 40->y46, 25->y55)
                drawHLine(14, 16, 10);  drawMiniText3x5(1, 8,  "100");
                drawHLine(14, 16, 19);  drawMiniText3x5(5, 17, "85");
                drawHLine(14, 16, 28);  drawMiniText3x5(5, 26, "70");
                drawHLine(14, 16, 37);  drawMiniText3x5(5, 35, "55");
                drawHLine(14, 16, 46);  drawMiniText3x5(5, 44, "40");
                drawHLine(14, 16, 55);  drawMiniText3x5(5, 52, "25");

                // Dotted horizontal reference gridlines at 100, 85, 70, 55, and 40 dB
                for (int gx = 19; gx <= 111; gx += 4) {
                    setPixel(gx, 10, true);
                    setPixel(gx, 19, true);
                    setPixel(gx, 28, true);
                    setPixel(gx, 37, true);
                    setPixel(gx, 46, true);
                }

                // 4. 22 Bars (63 Hz .. 8 kHz): 3 px wide + 1 px gap (x=18..105), exact 3 px per 5 dB above 25 dB (0..45 px)
                for (int b = 0; b < 22; ++b) {
                    int h = static_cast<int>(roundf((bands[b] - 25.0f) * 0.6f));
                    if (h < 0) h = 0;
                    if (h > 45) h = 45;
                    if (h > 0) {
                        fillRect(18 + b * 4, 55 - h, 3, h);
                    }
                }

                // 5. X-Axis frequency tick marks & labels (63, 250, 1K, 4K, 8K) + "HZ" cleanly at right tip of X-axis
                setPixel(19, 56, true);  drawMiniText3x5(16, 58, "63");   // band 0  (63 Hz)
                setPixel(43, 56, true);  drawMiniText3x5(38, 58, "250");  // band 6  (250 Hz)
                setPixel(67, 56, true);  drawMiniText3x5(64, 58, "1K");   // band 12 (1 kHz)
                setPixel(91, 56, true);  drawMiniText3x5(88, 58, "4K");   // band 18 (4 kHz)
                setPixel(103, 56, true); drawMiniText3x5(100, 58, "8K");  // band 21 (8 kHz)
                drawMiniText3x5(118, 53, "HZ");                           // right tip of X-axis (y=55)
            }
        }
        flush();
    }

    void renderAcousticLive(float laeq_db, float dom_hz,
                            const float oct22_db[22], const int8_t wave64[64]) {
        clear();

        // 1. Header: SPL (dB) + Dominant Freq (to the point, strictly DB)
        char hdr[24];
        if (dom_hz >= 1000.0f) {
            snprintf(hdr, sizeof(hdr), "%5.1fDB    %4.2fKHZ", laeq_db, dom_hz / 1000.0f);
        } else {
            snprintf(hdr, sizeof(hdr), "%5.1fDB     %4.0fHZ", laeq_db, dom_hz);
        }
        drawTextPx(0, 0, hdr);
        drawHLine(0, 127, 8);

        // 2. 22-Band 1/3-Octave Spectrum (y=10..38, max height 28 px, 30..105 dB range)
        constexpr int kSpecBottom = 38;
        constexpr int kSpecMaxH   = 28;
        drawHLine(0, 127, 39);
        for (int b = 0; b < 22; ++b) {
            float norm = (oct22_db[b] - 30.0f) / 75.0f; // 30 dB -> 0 px, 105 dB -> 28 px
            if (norm < 0.0f) norm = 0.0f;
            if (norm > 1.0f) norm = 1.0f;
            int h = static_cast<int>(norm * static_cast<float>(kSpecMaxH) + 0.5f);
            if (h < 1) h = 1;
            const int x = 9 + b * 5; // 22 * 5 = 110 px centered in 128 px
            fillRect(x, kSpecBottom - h + 1, 4, h);
        }

        // 3. Live Soundwave (y=41..63, center y=52, amplitude +-10 px)
        constexpr int kWaveCenter = 52;
        int prev_x = 0;
        int prev_y = kWaveCenter - (static_cast<int>(wave64[0]) * 10) / 127;
        for (int i = 1; i < 64; ++i) {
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

    // Live IEC 61672-1 SLM Hero Page (128x64, crisp 2x LAeq in dB, NO dBA, NO LCeq!):
    //   y=0..6   : SONOMETRI + Dominant Frequency (Hz / kHz)
    //   y=11..24 : BIG 2x LAeq Readout (e.g. " 84.2") + "DB" / "LAEQ 1S"
    //   y=28..33 : Live Horizontal SPL Bar Meter (20..120 dB) with ticks
    //   y=37..43 : LZeq (dB) + LAFmax (dB)
    //   y=46..52 : L10 + L50 + L90 (dB)
    //   y=56..62 : Active Wi-Fi IP Address
    void renderSlmMetricsLive(float laeq_1s, float laeq_sess,
                              float laf_max, float lzeq,
                              float laf, float las,
                              float l10, float l50, float l90,
                              float dom_hz, const char* ip_str) {
        clear();
        char line[24];
        (void)laeq_sess; (void)laf; (void)las;

        if (dom_hz >= 1000.0f) {
            snprintf(line, sizeof(line), "SONOMETRI   %4.2FKHZ", dom_hz / 1000.0f);
        } else {
            snprintf(line, sizeof(line), "SONOMETRI    %4.0FHZ", dom_hz);
        }
        drawTextPx(0, 0, line);
        drawHLine(0, 127, 8);

        // Big 2x SPL readout + Big 2x "DB" unit (to the point, zero "LAEQ 1S" clutter!)
        snprintf(line, sizeof(line), "%5.1F", laeq_1s);
        drawText2x(4, 11, line);
        drawText2x(72, 11, "DB");

        // Framed Horizontal SPL Bar Meter (20..120 dB)
        drawHLine(2, 125, 28);
        drawHLine(2, 125, 33);
        setPixel(2, 29); setPixel(2, 30); setPixel(2, 31); setPixel(2, 32);
        setPixel(125, 29); setPixel(125, 30); setPixel(125, 31); setPixel(125, 32);
        // Scale tick marks at 45, 70, 95 dB
        setPixel(34, 27); setPixel(64, 27); setPixel(94, 27);
        float frac = (laeq_1s - 20.0f) / 100.0f;
        if (frac < 0.0f) frac = 0.0f;
        if (frac > 1.0f) frac = 1.0f;
        int bar_w = static_cast<int>(frac * 120.0f);
        if (bar_w > 0) fillRect(4, 29, bar_w, 4);

        // IEC A/Z secondary row (NO LCeq!)
        snprintf(line, sizeof(line), "Z:%4.1FDB  MX:%4.1FDB", lzeq, laf_max);
        drawTextPx(0, 37, line);

        // Statistical levels row
        snprintf(line, sizeof(line), "L10:%2.0F L50:%2.0F L90:%2.0F", l10, l50, l90);
        drawTextPx(0, 46, line);

        drawHLine(0, 127, 54);
        snprintf(line, sizeof(line), "IP:%-17s", ip_str ? ip_str : "192.168.4.1");
        drawTextPx(0, 56, line);

        flush();
    }

    // Push 128x64 framebuffer (8 pages x 128 bytes) over I2C; abort immediately on NACK/disconnect so WebServer never stalls!
    void flush() {
        if (addr_ == 0 || !ready_) return;
        const uint8_t col_low = use_ssd1306_ ? 0x00 : 0x02; // SH1106 1.3" uses +2 col offset
        for (uint8_t page = 0; page < 8; ++page) {
            if (!sendCmd(static_cast<uint8_t>(0xB0 + page)) ||
                !sendCmd(col_low) ||
                !sendCmd(0x10)) {
                ready_ = false;
                return;
            }

            const uint8_t* row = fb_ + static_cast<size_t>(page) * 128u;
            // Send in 16-byte chunks to stay within Wire buffer
            for (size_t off = 0; off < 128u; off += 16u) {
                Wire.beginTransmission(addr_);
                Wire.write(0x40); // Data stream control byte
                Wire.write(row + off, 16u);
                if (Wire.endTransmission() != 0) {
                    ready_ = false;
                    return;
                }
            }
        }
    }

private:
    bool sendCmd(uint8_t cmd) {
        Wire.beginTransmission(addr_);
        Wire.write(0x00); // Command control byte
        Wire.write(cmd);
        return Wire.endTransmission() == 0;
    }

    static void getGlyph3x5(char c, uint8_t out[5]) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        switch (c) {
            case '0': { const uint8_t g[5]={0b111,0b101,0b101,0b101,0b111}; memcpy(out,g,5); return; }
            case '1': { const uint8_t g[5]={0b010,0b110,0b010,0b010,0b111}; memcpy(out,g,5); return; }
            case '2': { const uint8_t g[5]={0b111,0b001,0b111,0b100,0b111}; memcpy(out,g,5); return; }
            case '3': { const uint8_t g[5]={0b111,0b001,0b111,0b001,0b111}; memcpy(out,g,5); return; }
            case '4': { const uint8_t g[5]={0b101,0b101,0b111,0b001,0b001}; memcpy(out,g,5); return; }
            case '5': { const uint8_t g[5]={0b111,0b100,0b111,0b001,0b111}; memcpy(out,g,5); return; }
            case '6': { const uint8_t g[5]={0b111,0b100,0b111,0b101,0b111}; memcpy(out,g,5); return; }
            case '7': { const uint8_t g[5]={0b111,0b001,0b001,0b010,0b010}; memcpy(out,g,5); return; }
            case '8': { const uint8_t g[5]={0b111,0b101,0b111,0b101,0b111}; memcpy(out,g,5); return; }
            case '9': { const uint8_t g[5]={0b111,0b101,0b111,0b001,0b111}; memcpy(out,g,5); return; }
            case 'B': { const uint8_t g[5]={0b110,0b101,0b110,0b101,0b110}; memcpy(out,g,5); return; }
            case 'D': { const uint8_t g[5]={0b110,0b101,0b101,0b101,0b110}; memcpy(out,g,5); return; }
            case 'E': { const uint8_t g[5]={0b111,0b100,0b110,0b100,0b111}; memcpy(out,g,5); return; }
            case 'H': { const uint8_t g[5]={0b101,0b101,0b111,0b101,0b101}; memcpy(out,g,5); return; }
            case 'K': { const uint8_t g[5]={0b101,0b101,0b110,0b101,0b101}; memcpy(out,g,5); return; }
            case 'N': { const uint8_t g[5]={0b111,0b101,0b101,0b101,0b101}; memcpy(out,g,5); return; }
            case 'O': { const uint8_t g[5]={0b111,0b101,0b101,0b101,0b111}; memcpy(out,g,5); return; }
            case 'Z': { const uint8_t g[5]={0b111,0b001,0b010,0b100,0b111}; memcpy(out,g,5); return; }
            case ':': { const uint8_t g[5]={0b000,0b010,0b000,0b010,0b000}; memcpy(out,g,5); return; }
            case '-': { const uint8_t g[5]={0b000,0b000,0b111,0b000,0b000}; memcpy(out,g,5); return; }
            case '.': { const uint8_t g[5]={0b000,0b000,0b000,0b000,0b010}; memcpy(out,g,5); return; }
            default:  { memset(out, 0, 5); return; }
        }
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
            case ',': { const uint8_t g[5]={0x00,0x50,0x30,0x00,0x00}; memcpy(out,g,5); return; }
            case '-': { const uint8_t g[5]={0x08,0x08,0x08,0x08,0x08}; memcpy(out,g,5); return; }
            case '+': { const uint8_t g[5]={0x08,0x08,0x3E,0x08,0x08}; memcpy(out,g,5); return; }
            case '_': { const uint8_t g[5]={0x40,0x40,0x40,0x40,0x40}; memcpy(out,g,5); return; }
            case '(': { const uint8_t g[5]={0x00,0x1C,0x22,0x41,0x00}; memcpy(out,g,5); return; }
            case ')': { const uint8_t g[5]={0x00,0x41,0x22,0x1C,0x00}; memcpy(out,g,5); return; }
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
