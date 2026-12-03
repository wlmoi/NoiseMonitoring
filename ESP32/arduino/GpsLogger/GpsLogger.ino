#include <Arduino.h>

constexpr int kGpsRx = 14;
constexpr int kGpsTx = 2;
constexpr unsigned long kGpsBaud = 9600;
HardwareSerial gps(1);

uint32_t bytesReceived = 0;
uint32_t sentences = 0;
unsigned long lastByteMs = 0;
unsigned long lastReportMs = 0;
char sentence[128];
size_t length = 0;

void setup() {
  Serial.begin(115200);
  gps.begin(kGpsBaud, SERIAL_8N1, kGpsRx, kGpsTx);
  Serial.println("uptime_ms,gps_bytes,nmea_lines,uart_state");
}

void loop() {
  while (gps.available()) {
    char c = static_cast<char>(gps.read());
    ++bytesReceived;
    lastByteMs = millis();
    if (c == '$') {
      length = 0;
      sentence[length++] = c;
    } else if (length && (c == '\n' || c == '\r')) {
      sentence[length] = '\0';
      if (strchr(sentence, '*')) ++sentences;
      length = 0;
    } else if (length) {
      if (length < sizeof(sentence) - 1) sentence[length++] = c;
      else length = 0;
    }
  }

  const unsigned long now = millis();
  if (now - lastReportMs >= 1000) {
    lastReportMs = now;
    const bool receiving = bytesReceived && now - lastByteMs < 3000;
    Serial.printf("%lu,%lu,%lu,%s\n", now, static_cast<unsigned long>(bytesReceived),
                  static_cast<unsigned long>(sentences), receiving ? "UART_DATA" : "NO_UART_DATA");
  }
  delay(10);
}
