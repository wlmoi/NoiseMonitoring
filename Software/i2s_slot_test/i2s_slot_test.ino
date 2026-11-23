/*
 * i2s_slot_test.ino — INMP441 hardware test for the ESP32-S3 (same pins as edge.cpp).
 *
 * Reads BOTH I2S slots (left and right) and prints, ~5x per second:
 *   - nonzero samples per slot, min/max, RMS (24-bit), lag-1 correlation
 *   - verdict per slot: ZERO / RANDOM BITS / AUDIO
 *
 * The INMP441 only drives SD during ONE slot (L/R pin = GND -> left, 3.3V -> right)
 * and leaves SD floating during the other. So with a working mic you should see
 * AUDIO in one slot and ZERO (or RANDOM BITS without a pull-down) in the other.
 *
 * Use: plug the ESP32 into the laptop, upload this sketch, open Serial Monitor at 115200.
 * Afterwards re-upload edge.cpp (the normal firmware) — keep a copy before you start.
 */
#include <Arduino.h>
#include <driver/i2s.h>

#define I2S_WS   9
#define I2S_SCK  39
#define I2S_SD   15
#define I2S_PORT I2S_NUM_0
#define FRAMES   2048                      // stereo frames per read (~43 ms)

static int32_t buf[FRAMES * 2];

void setup() {
  Serial.begin(115200);
  delay(2000);
  i2s_config_t cfg = {
    .mode                 = static_cast<i2s_mode_t>(I2S_MODE_MASTER | I2S_MODE_RX),
    .sample_rate          = 48000,
    .bits_per_sample      = I2S_BITS_PER_SAMPLE_32BIT,
    .channel_format       = I2S_CHANNEL_FMT_RIGHT_LEFT,      // read both slots
    .communication_format = static_cast<i2s_comm_format_t>(I2S_COMM_FORMAT_STAND_I2S),
    .intr_alloc_flags     = ESP_INTR_FLAG_LEVEL1,
    .dma_buf_count        = 8,
    .dma_buf_len          = 512,
    .use_apll             = false,                           // ESP32-S3 has no APLL
    .tx_desc_auto_clear   = false,
    .fixed_mclk           = 0
  };
  i2s_pin_config_t pins = {
    .mck_io_num   = I2S_PIN_NO_CHANGE,
    .bck_io_num   = I2S_SCK,
    .ws_io_num    = I2S_WS,
    .data_out_num = I2S_PIN_NO_CHANGE,
    .data_in_num  = I2S_SD
  };
  esp_err_t e1 = i2s_driver_install(I2S_PORT, &cfg, 0, NULL);
  esp_err_t e2 = i2s_set_pin(I2S_PORT, &pins);
  Serial.printf("\ni2s_driver_install: %s   i2s_set_pin: %s\n", esp_err_to_name(e1), esp_err_to_name(e2));
  Serial.println("slot = position in the stereo frame (0 = first, 1 = second word)");
}

static void slotStats(int s, int n) {
  int nz = 0;
  int32_t mn = INT32_MAX, mx = INT32_MIN;
  double mean = 0;
  for (int i = 0; i < n; i++) {
    int32_t v = buf[2 * i + s] >> 8;                          // 24-bit sample
    if (v) nz++;
    if (v < mn) mn = v;
    if (v > mx) mx = v;
    mean += v;
  }
  mean /= n;
  double s2 = 0, c = 0, prev = (buf[s] >> 8) - mean;
  for (int i = 0; i < n; i++) {
    double d = (buf[2 * i + s] >> 8) - mean;
    s2 += d * d;
    if (i) c += d * prev;
    prev = d;
  }
  double rms = sqrt(s2 / n);
  double r1 = s2 > 0 ? c / s2 : 0;
  const char *verdict = (nz < n / 100) ? "ZERO" : (r1 < 0.3 && rms > 30000) ? "RANDOM BITS" : "AUDIO";
  Serial.printf("slot%d: nonzero %4d/%d  min %8ld  max %8ld  rms %9.1f  corr %5.2f  -> %-11s  ",
                s, nz, n, (long)mn, (long)mx, rms, r1, verdict);
}

void loop() {
  size_t br = 0;
  i2s_read(I2S_PORT, buf, sizeof(buf), &br, portMAX_DELAY);
  int n = br / 8;
  if (n < 16) { Serial.println("no data from i2s_read"); delay(200); return; }
  slotStats(0, n);
  slotStats(1, n);
  Serial.printf("| raw %08lx %08lx\n", (unsigned long)buf[0], (unsigned long)buf[1]);
  delay(150);
}
