
#include <Arduino.h>

#define RX_PIN   4
#define TX_PIN   5
#define BAUD     115200

static uint8_t buf[256];

void setup() {
  Serial.begin(115200);
  Serial.setRxBufferSize(8192);
  Serial1.begin(BAUD, SERIAL_8N1, RX_PIN, TX_PIN);
  Serial1.setRxBufferSize(8192);
  delay(50);
  Serial.println();
  Serial.println("=== BRIDGE v3 (minimal) ===");
  Serial.printf("RX=%d TX=%d BAUD=%d\n", RX_PIN, TX_PIN, BAUD);
  Serial.println("===========================");
}

void loop() {
  int n = Serial1.available();
  if (n > 0) {
    if (n > (int)sizeof(buf)) n = sizeof(buf);
    int got = Serial1.read(buf, n);
    if (got > 0) Serial.write(buf, got);
  }
  int m = Serial.available();
  if (m > 0) {
    if (m > (int)sizeof(buf)) m = sizeof(buf);
    int got = Serial.readBytes(buf, m);
    if (got > 0) Serial1.write(buf, got);
  }
}
