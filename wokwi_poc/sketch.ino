// ============================================================================
// SONOMETRI PoC - Wokwi Interactive ESP32-S3 Simulation
// ============================================================================
// Runs the EXACT verified IEC 61672-1 & IEC 61260-1 Pure Time-Domain DSP
// (HPF 14 Hz Butter-4, A-Weighting 4-SOS, DC-Blocker 2 Hz, Anti-Aliasing
// Elliptic-8, 31-Band Base-2 1/3-Octave Filter Bank 20 Hz .. 20 kHz)
// and exact 2-page OLED 128x64 display (SDA=GPIO47, SCL=GPIO21, 0x3C).
//
// Interactive Controls:
//   - Blue Button  (GPIO12): Cycle synthetic 48 kHz test signal
//       (1000 Hz, 180 Hz, 63 Hz, 2000 Hz, 8000 Hz, 20000 Hz, Pink Noise)
//   - Yellow Button(GPIO13): Toggle OLED Page 1 (LAEQ/LZEQ/F) <-> Page 2 (22 Bands)
//   - Potentiometer(GPIO4) : Adjust simulated SPL (45 .. 100 dB)
// ============================================================================

#include <Arduino.h>
#include <Wire.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

// Pins matching physical SONOMETRI Node-1 hardware + Wokwi controls
static constexpr int kOledSdaPin = 47;
static constexpr int kOledSclPin = 21;
static constexpr int kBtnTonePin = 12;
static constexpr int kBtnPagePin = 13;
static constexpr int kPotSplPin  = 4;

// ============================================================================
// 1. Exact IEC 61672-1 & IEC 61260-1 Time-Domain DSP Coefficients (@ 48 kHz)
// ============================================================================
struct BiquadCoeffs { float b0, b1, b2, a1, a2; };
struct BiquadState  { float z1 = 0.0f, z2 = 0.0f; };

static constexpr uint32_t kFs        = 48000u;
static constexpr uint8_t  kNumOct    = 10u;
static constexpr uint8_t  kNumBands  = 31u;
static constexpr double   kRefP0Sq   = 4.0e-10; // (20 uPa)^2
static constexpr float    kFlushEps  = 1.0e-20f;

static constexpr float kBandNom22[22] = {
    63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630,
    800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000
};

static constexpr BiquadCoeffs kDcBlockerSos = {
    +9.998691174e-01f, -9.998691174e-01f, 0.0f, -9.997382349e-01f, 0.0f
};

static constexpr BiquadCoeffs kHp14Sos[2] = {
    { +9.983089268e-01f, -1.996617854e+00f, +9.983089268e-01f, -1.996616177e+00f, +9.966195300e-01f },
    { +9.992983488e-01f, -1.998596698e+00f, +9.992983488e-01f, -1.998595020e+00f, +9.985983757e-01f }
};

static constexpr BiquadCoeffs kAWeightSos[4] = {
    { +5.913312743e-01f, -1.182662549e+00f, +5.913312743e-01f, -1.893870495e+00f, +8.951597691e-01f },
    { +1.000000000e+00f, -2.000000000e+00f, +1.000000000e+00f, -1.994614456e+00f, +9.946217070e-01f },
    { +1.000000000e+00f, +6.520365440e-01f, +6.062256460e-02f, -3.605833046e-01f, +2.728878163e-02f },
    { +1.000000000e+00f, +1.158018965e-01f,  0.000000000e+00f, +4.258808623e-01f,  0.000000000e+00f }
};

static constexpr BiquadCoeffs kDecimLpfSos[4] = {
    { +1.533900084e-01f, +2.843807311e-01f, +1.533900084e-01f, -9.257821069e-01f, +2.531891787e-01f },
    { +3.308378471e-01f, +3.666059581e-01f, +3.308378471e-01f, -7.778072148e-01f, +4.376449358e-01f },
    { +4.065538748e-01f, +2.123732901e-01f, +4.065538748e-01f, -6.144415295e-01f, +6.758779255e-01f },
    { +2.195100700e-01f, +5.834151612e-02f, +2.195100700e-01f, -5.379216313e-01f, +8.931061815e-01f }
};

static constexpr BiquadCoeffs kBandpassSos[3][3] = {
    { // j = 0 (10079.37 Hz @ m=0)
        { +1.953774844e-01f,  0.000000000e+00f, -1.953774844e-01f, -4.110071671e-01f, +7.359254952e-01f },
        { +1.007679634e-01f, +1.894696001e-01f, +1.007679634e-01f, -1.867872022e-01f, +8.570599824e-01f },
        { +1.507014066e-01f, -2.944005808e-01f, +1.507014066e-01f, -6.795212479e-01f, +8.655863837e-01f }
    },
    { // j = 1 (12699.21 Hz @ m=0)
        { +2.336469809e-01f,  0.000000000e+00f, -2.336469809e-01f, +1.833320281e-01f, +6.772747040e-01f },
        { +1.478382230e-01f, -2.669726853e-01f, +1.478382230e-01f, -1.168902235e-01f, +8.273562926e-01f },
        { +1.748248173e-01f, +3.273822624e-01f, +1.748248173e-01f, +5.062866500e-01f, +8.331988189e-01f }
    },
    { // j = 2 (16000.00 Hz @ m=0)
        { +1.745782224e-01f, -2.949568828e-01f, +1.745782224e-01f, +8.620501841e-01f, +6.292692671e-01f },
        { +1.725314918e-01f,  0.000000000e+00f, -1.725314918e-01f, +5.744435988e-01f, +7.828454559e-01f },
        { +3.291690034e-01f, +6.479138636e-01f, +3.291690034e-01f, +1.258014233e+00f, +8.291528829e-01f }
    }
};

static constexpr BiquadCoeffs kBand20kSos[3] = {
    { +4.896599799e-02f, -9.793199599e-02f, +4.896599799e-02f, +1.410281181e+00f, +5.204541087e-01f },
    { +3.302720785e-01f,  0.000000000e+00f, -3.302720785e-01f, +1.187649369e+00f, +6.284460425e-01f },
    { +1.042390347e+00f, +2.084780693e+00f, +1.042390347e+00f, +1.848134041e+00f, +8.818091154e-01f }
};

static inline float flushSub(float v) { return (fabsf(v) < kFlushEps) ? 0.0f : v; }

static inline float df2t(float x, const BiquadCoeffs& c, BiquadState& s) {
    const float y = c.b0 * x + s.z1;
    s.z1 = flushSub(c.b1 * x - c.a1 * y + s.z2);
    s.z2 = flushSub(c.b2 * x - c.a2 * y);
    return y;
}

// ============================================================================
// 2. Real-Time 31-Band Filter Bank + Broadband LAeq / LZeq Engine
// ============================================================================
struct SonometriDsp {
    BiquadState dc_st;
    BiquadState hp_st[2];
    BiquadState aw_st[4];
    BiquadState decim_st[kNumOct - 1u][4];
    BiquadState bp_st[kNumBands][3];
    double   band_sum_sq[kNumBands];
    uint64_t band_cnt[kNumBands];
    double   sum_a2 = 0.0, sum_z2 = 0.0;
    uint64_t broad_cnt = 0;
    uint32_t sample_idx = 0;

    void resetAll() {
        memset(this, 0, sizeof(*this));
    }
    void resetAccum() {
        for (uint8_t b = 0; b < kNumBands; ++b) { band_sum_sq[b] = 0.0; band_cnt[b] = 0; }
        sum_a2 = 0.0; sum_z2 = 0.0; broad_cnt = 0;
    }
    void feedSamplePa(float p_pa) {
        // Broadband HPF 14 Hz -> LZeq & A-Weighting -> LAeq
        float pz = df2t(p_pa, kHp14Sos[0], hp_st[0]);
        pz = df2t(pz, kHp14Sos[1], hp_st[1]);
        float pa = df2t(pz, kAWeightSos[0], aw_st[0]);
        pa = df2t(pa, kAWeightSos[1], aw_st[1]);
        pa = df2t(pa, kAWeightSos[2], aw_st[2]);
        pa = df2t(pa, kAWeightSos[3], aw_st[3]);
        sum_z2 += static_cast<double>(pz * pz);
        sum_a2 += static_cast<double>(pa * pa);
        ++broad_cnt;

        // 1/3-Octave DC-Blocker 2 Hz -> 10-octave multirate ladder + Band 31 (20 kHz)
        float sig = df2t(p_pa, kDcBlockerSos, dc_st);
        for (uint8_t m = 0; m < kNumOct; ++m) {
            const uint8_t base = static_cast<uint8_t>((kNumOct - 1u - m) * 3u);
            for (uint8_t j = 0; j < 3u; ++j) {
                const uint8_t b = base + j;
                float y = df2t(sig, kBandpassSos[j][0], bp_st[b][0]);
                y = df2t(y, kBandpassSos[j][1], bp_st[b][1]);
                y = df2t(y, kBandpassSos[j][2], bp_st[b][2]);
                band_sum_sq[b] += static_cast<double>(y * y);
                ++band_cnt[b];
            }
            if (m == 0u) {
                float y30 = df2t(sig, kBand20kSos[0], bp_st[30][0]);
                y30 = df2t(y30, kBand20kSos[1], bp_st[30][1]);
                y30 = df2t(y30, kBand20kSos[2], bp_st[30][2]);
                band_sum_sq[30] += static_cast<double>(y30 * y30);
                ++band_cnt[30];
            }
            if (m < kNumOct - 1u) {
                sig = df2t(sig, kDecimLpfSos[0], decim_st[m][0]);
                sig = df2t(sig, kDecimLpfSos[1], decim_st[m][1]);
                sig = df2t(sig, kDecimLpfSos[2], decim_st[m][2]);
                sig = df2t(sig, kDecimLpfSos[3], decim_st[m][3]);
                if ((sample_idx & ((1u << (m + 1u)) - 1u)) != 0u) break;
            }
        }
        ++sample_idx;
    }
    void readResults(float& laeq, float& lzeq, float bands22[22], float& domHz) {
        laeq = (broad_cnt > 0) ? static_cast<float>(10.0 * log10((sum_a2 / broad_cnt) / kRefP0Sq + 1e-18)) : 0.0f;
        lzeq = (broad_cnt > 0) ? static_cast<float>(10.0 * log10((sum_z2 / broad_cnt) / kRefP0Sq + 1e-18)) : 0.0f;
        int bestB = 0;
        float bestDb = -120.0f;
        for (int b = 0; b < 22; ++b) {
            const uint8_t idx = static_cast<uint8_t>(5 + b);
            const float db = (band_cnt[idx] > 0)
                ? static_cast<float>(10.0 * log10((band_sum_sq[idx] / band_cnt[idx]) / kRefP0Sq + 1e-18))
                : 0.0f;
            bands22[b] = db;
            if (db > bestDb) { bestDb = db; bestB = b; }
        }
        domHz = kBandNom22[bestB];
    }
};

// ============================================================================
// 3. Minimal Dependency-Free OLED 128x64 Driver (SSD1306 on Wokwi @ 0x3C)
// ============================================================================
class OledWokwi {
public:
    bool begin(uint8_t addr = 0x3C) {
        addr_ = addr;
        static const uint8_t initCmds[] = {
            0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40,
            0x8D, 0x14, 0x20, 0x02, 0xA1, 0xC8, 0xDA, 0x12,
            0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0xAF
        };
        for (uint8_t c : initCmds) { if (!cmd(c)) return false; }
        ready_ = true;
        return true;
    }
    void clear() { memset(fb_, 0, sizeof(fb_)); }
    void setPx(int x, int y) {
        if (x < 0 || x >= 128 || y < 0 || y >= 64) return;
        fb_[(y >> 3) * 128 + x] |= static_cast<uint8_t>(1u << (y & 7));
    }
    void hLine(int x0, int x1, int y) { for (int x = x0; x <= x1; ++x) setPx(x, y); }
    void fillRect(int x, int y, int w, int h) {
        for (int dy = 0; dy < h; ++dy) for (int dx = 0; dx < w; ++dx) setPx(x + dx, y + dy);
    }
    void textPx(int x, int y, const char* s) {
        uint8_t g[5];
        while (*s && x <= 122) {
            glyph(*s++, g);
            for (int c = 0; c < 5; ++c)
                for (int r = 0; r < 7; ++r)
                    if (g[c] & (1u << r)) setPx(x + c, y + r);
            x += 6;
        }
    }
    void text2x(int x, int y, const char* s) {
        uint8_t g[5];
        while (*s && x <= 116) {
            glyph(*s++, g);
            for (int c = 0; c < 5; ++c)
                for (int r = 0; r < 7; ++r)
                    if (g[c] & (1u << r)) fillRect(x + c * 2, y + r * 2, 2, 2);
            x += 12;
        }
    }
    void render(bool page2, float laeq, float lzeq, const float bands[22], float domHz, const char* srcLbl) {
        if (!ready_) return;
        clear();
        textPx(0, 0, "NODE-1");
        textPx(58, 0, srcLbl);
        hLine(0, 127, 8);
        if (!page2) {
            char fbuf[16], vbuf[16];
            textPx(0, 11, "BANDUNG -6.89");
            snprintf(fbuf, sizeof(fbuf), "F %.0fHZ", domHz);
            textPx(72, 11, fbuf);
            textPx(0, 31, "LAEQ");
            snprintf(vbuf, sizeof(vbuf), "%5.1f", laeq);
            text2x(29, 26, vbuf);
            textPx(94, 31, "DB(A)");
            textPx(0, 51, "LZEQ");
            snprintf(vbuf, sizeof(vbuf), "%5.1f", lzeq);
            text2x(29, 46, vbuf);
            textPx(94, 51, "DB(Z)");
        } else {
            for (int b = 0; b < 22; ++b) {
                float norm = (bands[b] - 30.0f) / 75.0f;
                if (norm < 0.0f) norm = 0.0f;
                if (norm > 1.0f) norm = 1.0f;
                const int h = 1 + static_cast<int>(norm * 41.0f);
                fillRect(9 + b * 5, 54 - h, 4, h);
            }
            textPx(0, 56, "63HZ");
            textPx(32, 56, "OCTAVE BAND");
            textPx(104, 56, "8KHZ");
        }
        flush();
    }
private:
    bool cmd(uint8_t c) {
        Wire.beginTransmission(addr_);
        Wire.write(0x00); Wire.write(c);
        return Wire.endTransmission() == 0;
    }
    void flush() {
        for (uint8_t p = 0; p < 8; ++p) {
            cmd(0xB0 + p); cmd(0x00); cmd(0x10);
            const uint8_t* row = fb_ + p * 128;
            for (int off = 0; off < 128; off += 16) {
                Wire.beginTransmission(addr_);
                Wire.write(0x40);
                Wire.write(row + off, 16);
                Wire.endTransmission();
            }
        }
    }
    static void glyph(char c, uint8_t out[5]) {
        if (c >= 'a' && c <= 'z') c = c - 'a' + 'A';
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
            case 'K': { const uint8_t g[5]={0x7F,0x08,0x14,0x22,0x41}; memcpy(out,g,5); return; }
            case 'L': { const uint8_t g[5]={0x7F,0x40,0x40,0x40,0x40}; memcpy(out,g,5); return; }
            case 'N': { const uint8_t g[5]={0x7F,0x04,0x08,0x10,0x7F}; memcpy(out,g,5); return; }
            case 'O': { const uint8_t g[5]={0x3E,0x41,0x41,0x41,0x3E}; memcpy(out,g,5); return; }
            case 'P': { const uint8_t g[5]={0x7F,0x09,0x09,0x09,0x06}; memcpy(out,g,5); return; }
            case 'Q': { const uint8_t g[5]={0x3E,0x41,0x51,0x21,0x5E}; memcpy(out,g,5); return; }
            case 'T': { const uint8_t g[5]={0x01,0x01,0x7F,0x01,0x01}; memcpy(out,g,5); return; }
            case 'U': { const uint8_t g[5]={0x3F,0x40,0x40,0x40,0x3F}; memcpy(out,g,5); return; }
            case 'V': { const uint8_t g[5]={0x1F,0x20,0x40,0x20,0x1F}; memcpy(out,g,5); return; }
            case 'Z': { const uint8_t g[5]={0x61,0x51,0x49,0x45,0x43}; memcpy(out,g,5); return; }
            case '.': { const uint8_t g[5]={0x00,0x60,0x60,0x00,0x00}; memcpy(out,g,5); return; }
            case '-': { const uint8_t g[5]={0x08,0x08,0x08,0x08,0x08}; memcpy(out,g,5); return; }
            case '(': { const uint8_t g[5]={0x00,0x1C,0x22,0x41,0x00}; memcpy(out,g,5); return; }
            case ')': { const uint8_t g[5]={0x00,0x41,0x22,0x1C,0x00}; memcpy(out,g,5); return; }
            default:  { memset(out, 0, 5); return; }
        }
    }
    uint8_t addr_ = 0x3C;
    bool ready_ = false;
    uint8_t fb_[1024]{};
};

// ============================================================================
// 4. Interactive Wokwi Main Loop
// ============================================================================
static SonometriDsp g_dsp;
static OledWokwi    g_oled;

struct TonePreset { const char* label; float freqHz; bool pink; };
static constexpr TonePreset kPresets[7] = {
    { "1000HZ", 1000.0f,  false },
    { "180HZ",  180.0f,   false },
    { "63HZ",   62.5f,    false },
    { "2000HZ", 2000.0f,  false },
    { "8000HZ", 8000.0f,  false },
    { "20KHZ",  20158.7f, false },
    { "PINK",   0.0f,     true  }
};

static int  g_toneIdx = 0;
static bool g_page2   = false;
static uint32_t g_rng = 0x12345678u;

static inline float nextWhite() {
    g_rng = g_rng * 1664525u + 1013904223u;
    return (static_cast<float>(g_rng >> 8) / 8388608.0f) - 1.0f;
}

static void runDspWindow(float targetDb) {
    const TonePreset& p = kPresets[g_toneIdx];
    const float rmsPa = 20.0e-6f * powf(10.0f, targetDb / 20.0f);
    const float peakPa = rmsPa * 1.41421356f;
    const double w = 2.0 * 3.14159265358979323846 * static_cast<double>(p.freqHz) / static_cast<double>(kFs);

    // Paul Kellet 3-pole pink noise filter state
    float b0 = 0, b1 = 0, b2 = 0;
    g_dsp.resetAll();

    // 0.35 s warm-up + 0.15 s steady measurement (24,000 samples @ 48 kHz -> fast in Wokwi!)
    constexpr uint32_t kWarm = 16800u;
    constexpr uint32_t kMeas = 7200u;
    for (uint32_t n = 0; n < kWarm + kMeas; ++n) {
        if (n == kWarm) g_dsp.resetAccum();
        float xPa = 0.0f;
        if (p.pink) {
            const float w0 = nextWhite();
            b0 = 0.99765f * b0 + w0 * 0.0990460f;
            b1 = 0.96300f * b1 + w0 * 0.2965164f;
            b2 = 0.57000f * b2 + w0 * 1.0526913f;
            xPa = (b0 + b1 + b2 + w0 * 0.1848f) * rmsPa * 0.52f;
        } else {
            xPa = peakPa * static_cast<float>(sin(w * static_cast<double>(n)));
        }
        g_dsp.feedSamplePa(xPa);
    }

    float laeq = 0, lzeq = 0, domHz = 0, bands22[22]{};
    g_dsp.readResults(laeq, lzeq, bands22, domHz);
    g_oled.render(g_page2, laeq, lzeq, bands22, domHz, p.label);

    Serial.printf("[SONOMETRI WOKWI] Src=%-6s Set=%.1fdB | LAeq=%.2f dBA | LZeq=%.2f dBZ | F=%.0f Hz | Page=%d\n",
                  p.label, targetDb, laeq, lzeq, domHz, g_page2 ? 2 : 1);
    Serial.print("  22-Band (63Hz..8kHz dBZ): ");
    for (int i = 0; i < 22; ++i) {
        if (i == 0 || i == 4 || i == 5 || i == 12 || i == 15 || i == 21) {
            Serial.printf("%.0fHz=%.1f ", kBandNom22[i], bands22[i]);
        }
    }
    Serial.println();
}

void setup() {
    Serial.begin(115200);
    pinMode(kBtnTonePin, INPUT_PULLUP);
    pinMode(kBtnPagePin, INPUT_PULLUP);
    analogReadResolution(12);

    Wire.begin(kOledSdaPin, kOledSclPin, 400000);
    const bool ok = g_oled.begin(0x3C);
    Serial.println("====================================================");
    Serial.println(" SONOMETRI PoC Wokwi - ESP32-S3 Time-Domain DSP");
    Serial.printf(" OLED 128x64 (SDA=47, SCL=21, 0x3C): %s\n", ok ? "OK" : "FAIL");
    Serial.printf(" sizeof(SonometriDsp) = %u bytes (31 bands)\n", static_cast<unsigned>(sizeof(SonometriDsp)));
    Serial.println(" Blue BTN (GPIO12)=Tone | Yellow BTN (GPIO13)=Page | POT (GPIO4)=SPL");
    Serial.println("====================================================");

    runDspWindow(80.0f);
}

void loop() {
    static bool lastTone = HIGH, lastPage = HIGH;
    static float lastSpl = 80.0f;
    static uint32_t lastAutoMs = 0;

    const bool curTone = digitalRead(kBtnTonePin);
    const bool curPage = digitalRead(kBtnPagePin);
    const float curSpl = 45.0f + (static_cast<float>(analogRead(kPotSplPin)) / 4095.0f) * 55.0f;

    bool dirty = false;
    if (lastTone == HIGH && curTone == LOW) {
        g_toneIdx = (g_toneIdx + 1) % 7;
        dirty = true;
    }
    if (lastPage == HIGH && curPage == LOW) {
        g_page2 = !g_page2;
        dirty = true;
    }
    if (fabsf(curSpl - lastSpl) >= 2.0f) {
        lastSpl = curSpl;
        dirty = true;
    }
    if (millis() - lastAutoMs >= 6000u) {
        lastAutoMs = millis();
        g_page2 = !g_page2;
        dirty = true;
    }
    lastTone = curTone;
    lastPage = curPage;

    if (dirty) {
        lastSpl = curSpl;
        runDspWindow(curSpl);
        delay(120);
    }
    delay(25);
}
