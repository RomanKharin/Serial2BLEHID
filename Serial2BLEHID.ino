#define USE_NIMBLE
#include <BleKeyboard.h>

BleKeyboard bleKeyboard("ESP32-Digit-KBD", "Espressif", 100);
unsigned long lastBeat = 0;
bool ledState = false;

void setup() {
  pinMode(48, OUTPUT); // Onboard LED on ESP32-S3 Super Mini
  Serial.begin(115200);
  delay(2000); // Gives you 2 seconds to open minicom after plugging in
  Serial.println("=== STEP 1: SERIAL OK ===");
  
  bleKeyboard.setDelay(10);
  bleKeyboard.begin();
  Serial.println("=== STEP 2: BLE STARTED ===");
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
