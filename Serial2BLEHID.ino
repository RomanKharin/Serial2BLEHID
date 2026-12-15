#define USE_NIMBLE
#include <BleKeyboard.h>

BleKeyboard bleKeyboard("ESP32-Digit-KBD", "Espressif", 100);

void setup() {
  Serial.begin(115200);
  bleKeyboard.setDelay(10); // Helps Android/iOS register fast keystrokes
  bleKeyboard.begin();
}

void loop() {
  if (Serial.available()) {
    char c = Serial.read();
    Serial.print("RX: ");
    Serial.print(c);
    Serial.print(" | BLE: ");
    Serial.println(bleKeyboard.isConnected() ? "CONNECTED" : "DISCONNECTED");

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
