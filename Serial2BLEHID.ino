#define USE_NIMBLE
#include <BleKeyboard.h>

BleKeyboard bleKeyboard("ESP32-Digit-KBD", "Espressif", 100);

unsigned long lastBeat = 0;
bool ledState = false;

void setup() {
  pinMode(48, OUTPUT); // Onboard LED on ESP32-S3 Super Mini

  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && (millis() - t0 < 3000)) {
    delay(10);
  }
  delay(200);

  Serial.println();
  Serial.println("=== Serial2BLEHID boot ===");
  Serial.print("ms since boot: ");
  Serial.println(millis());
  Serial.flush();

  Serial.println("Starting BLE keyboard...");
  Serial.flush();
  bleKeyboard.begin();
  Serial.println("BLE keyboard started.");
  Serial.flush();
}

void loop() {
  if (millis() - lastBeat > 1000) {
    lastBeat = millis();
    ledState = !ledState;
    digitalWrite(48, ledState); // Blink LED every second to prove CPU is alive
    Serial.print("Alive | BLE: ");
    Serial.println(bleKeyboard.isConnected() ? "CONNECTED" : "WAITING");
    Serial.flush();
  }

  if (Serial.available()) {
    int c = Serial.read();
    Serial.print("RX: ");
    Serial.println((char)c);
    Serial.flush();

    if (bleKeyboard.isConnected()) {
      if (c >= '0' && c <= '9') {
        bleKeyboard.write((uint8_t)c);
      } else if (c == '\n' || c == '\r') {
        bleKeyboard.write(KEY_RETURN);
      } else if (c == '\b' || c == 127) {
        bleKeyboard.write(KEY_BACKSPACE);
      }
    } else {
      Serial.println("(ignored: BLE not connected)");
      Serial.flush();
    }
  }
}
