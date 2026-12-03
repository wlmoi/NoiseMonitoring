// SUARA breadboard example for the original ESP32-S3 DevKitC-1 pin map.
// Arduino-ESP32 2.x, standard I2S. Serial Monitor: 115200 baud. Send c to capture.
#include <Arduino.h>
#include <driver/i2s.h>

constexpr i2s_port_t kPort = I2S_NUM_0;
constexpr int kSck = 39;
constexpr int kWs = 9;
constexpr int kSd = 15;
constexpr int kSampleRate = 48000;
constexpr size_t kFrames = 96;
constexpr size_t kBytesPerFrame = 2 * sizeof(int32_t);
static int32_t samples[kFrames * 2];
static bool ready = false;

void setup() {
  Serial.begin(115200);
  delay(1500);

  i2s_config_t config = {};
  config.mode = static_cast<i2s_mode_t>(I2S_MODE_MASTER | I2S_MODE_RX);
  config.sample_rate = kSampleRate;
  config.bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT;
  config.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  config.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  config.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
  config.dma_buf_count = 8;
  config.dma_buf_len = 256;

  i2s_pin_config_t pins = {};
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
  pins.bck_io_num = kSck;
  pins.ws_io_num = kWs;
  pins.data_out_num = I2S_PIN_NO_CHANGE;
  pins.data_in_num = kSd;

  esp_err_t error = i2s_driver_install(kPort, &config, 0, nullptr);
  if (error == ESP_OK) {
    error = i2s_set_pin(kPort, &pins);
    if (error != ESP_OK) i2s_driver_uninstall(kPort);
  }
  if (error != ESP_OK) {
    Serial.printf("Inisialisasi I2S gagal: %s\n", esp_err_to_name(error));
    return;
  }

  ready = true;
  Serial.println("INMP441 siap. Kirim c untuk membaca 96 frame I2S.");
}

void loop() {
  if (!ready) {
    delay(100);
    return;
  }

  bool capture = false;
  while (Serial.available() > 0) {
    if (Serial.read() == 'c') capture = true;
  }

  size_t bytesRead = 0;
  const esp_err_t error = i2s_read(kPort, samples, sizeof(samples), &bytesRead,
                                   pdMS_TO_TICKS(100));
  if (!capture) return;
  if (error != ESP_OK || bytesRead != sizeof(samples)) {
    Serial.printf("Pembacaan I2S tidak lengkap: %s, %u byte\n",
                  esp_err_to_name(error), static_cast<unsigned>(bytesRead));
    return;
  }

  // Keep both positions because the driver/board determines their memory order.
  Serial.println("frame,t_us,word_0_hex,pcm24_0,word_1_hex,pcm24_1");
  for (size_t i = 0; i < bytesRead / kBytesPerFrame; ++i) {
    const int32_t word0 = samples[2 * i];
    const int32_t word1 = samples[2 * i + 1];
    Serial.printf("%u,%.3f,%08lX,%ld,%08lX,%ld\n", static_cast<unsigned>(i),
                  1000000.0 * i / kSampleRate,
                  static_cast<unsigned long>(static_cast<uint32_t>(word0)),
                  static_cast<long>(word0 >> 8),
                  static_cast<unsigned long>(static_cast<uint32_t>(word1)),
                  static_cast<long>(word1 >> 8));
  }
}
