#define USE_NIMBLE
#include <BleKeyboard.h>

BleKeyboard bleKeyboard("ESP32-Digit-KBD", "Espressif", 100);
unsigned long lastBeat = 0;
bool ledState = false;
void setup() {
  pinMode(48, OUTPUT); // Onboard LED on ESP32-S3 Super Mini

  // 1. Pre-allocate USB CDC buffers in internal SRAM before NimBLE takes DRAM
  Serial.setRxBufferSize(1024);
  Serial.setTxBufferSize(1024);
  Serial.begin(115200);

  // 2. Wait only until host asserts DTR (max 1500ms fallback if headless)
  unsigned long t0 = millis();
  while (!Serial && (millis() - t0 < 1500)) {
    delay(10);
  }

  // 3. Initialize NimBLE after USB CDC is ready
  bleKeyboard.begin();
}


void loop() {
  if (millis() - lastBeat > 1000) {
    lastBeat = millis();
    ledState = !ledState;
    digitalWrite(48, ledState); // Blink LED every second to prove CPU is alive
    Serial.print("Alive | BLE: ");
    Serial.println(bleKeyboard.isConnected() ? "CONNECTED" : "WAITING");
  }

  if (Serial.available()) {
    char c = Serial.read();
    Serial.print("RX: ");
    Serial.println(c);

    if (bleKeyboard.isConnected()) {
      if (c >= '0' && c <= '9') {
        bleKeyboard.write(c);
      } else if (c == '\n' || c == '\r') {
        bleKeyboard.write(KEY_RETURN);
      } else if (c == '\b' || c == 127) {
        bleKeyboard.write(KEY_BACKSPACE);
      }
    }
  }
}
