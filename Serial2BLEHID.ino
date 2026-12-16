#define USE_NIMBLE
#include <BleKeyboard.h>

BleKeyboard bleKeyboard("ESP32-Digit-KBD", "Espressif", 100);

unsigned long lastBeat = 0;
bool ledState = false;
int lastRx = -1;

static void sendShifted(uint8_t key) {
  bleKeyboard.press(KEY_LEFT_SHIFT);
  bleKeyboard.press(key);
  delay(5);
  bleKeyboard.releaseAll();
}

static void sendKey(uint8_t key) {
  bleKeyboard.press(key);
  delay(5);
  bleKeyboard.releaseAll();
}

static bool handleChar(int c) {
  if (c < 0) return false;

  // Control chars per spec
  if (c == '\r' || c == '\n') {
    sendKey(KEY_RETURN);
    return true;
  }
  if (c == '\b' || c == 8 || c == 127) {
    // 0x08 (BS) and 127 (DEL) -> HID Backspace.
    sendKey(KEY_BACKSPACE);
    return true;
  }
  if (c == 9) {
    // 0x09 (TAB byte) -> HID Tab.
    sendKey(KEY_TAB);
    return true;
  }

  // Letters: A-Z => Shift+letter, a-z => as-is
  if (c >= 'A' && c <= 'Z') {
    sendShifted((uint8_t)(c - 'A' + 'a'));
    return true;
  }
  if (c >= 'a' && c <= 'z') {
    sendKey((uint8_t)c);
    return true;
  }

  // Digits
  if (c >= '0' && c <= '9') {
    sendKey((uint8_t)c);
    return true;
  }

  // Symbols / punctuation (US layout)
  switch (c) {
    // send as-is
    case ' ': sendKey(' '); return true;
    case '`': sendKey('`'); return true;
    case '-': sendKey('-'); return true;
    case '=': sendKey('='); return true;
    case '/': sendKey('/'); return true;
    case ',': sendKey(','); return true;
    case ';': sendKey(';'); return true;
    case '\'': sendKey('\''); return true;
    case '.': sendKey('.'); return true;
    case '[': sendKey('['); return true;
    case ']': sendKey(']'); return true;
    case '\\': sendKey('\\'); return true;

    // shifted symbols
    case '~': sendShifted('`'); return true;
    case '!': sendShifted('1'); return true;
    case '@': sendShifted('2'); return true;
    case '#': sendShifted('3'); return true;
    case '$': sendShifted('4'); return true;
    case '%': sendShifted('5'); return true;
    case '^': sendShifted('6'); return true;
    case '&': sendShifted('7'); return true;
    case '*': sendShifted('8'); return true;
    case '(': sendShifted('9'); return true;
    case ')': sendShifted('0'); return true;
    case '_': sendShifted('-'); return true;
    case '+': sendShifted('='); return true;
    case '<': sendShifted(','); return true;
    case '>': sendShifted('.'); return true;
    case '?': sendShifted('/'); return true;
    case '{': sendShifted('['); return true;
    case '}': sendShifted(']'); return true;
    case '|': sendShifted('\\'); return true;
    case '"': sendShifted('\''); return true;
    case ':': sendShifted(';'); return true;

    default:
      return false;
  }
}

// --- Backslash escape state machine ---
// "\" starts a sequence:
//   "\\"        -> send backslash
//   "\ "        -> token mode: process tokens immediately on space/tab, EOL flushes last token
//   "\xNN"      -> wait for 2 hex chars, send resulting byte as a char
//   "\<other>"  -> fallback: send <other> as usual
// Token mode also supports:
//   sleep N / wait N  -> wait N milliseconds (N is the next token)
//   token*N           -> repeat token N times (e.g. bksp*5)
enum EscapeState {
  ESC_NONE,
  ESC_SEEN_BACKSLASH,
  ESC_SPACE_STRING,
  ESC_HEX
};

static EscapeState escState = ESC_NONE;
static String escBuffer = "";      // used for token mode
static String escHex = "";         // used for hex mode
static bool pendingSleep = false;  // "sleep"/"wait" expects next token as milliseconds

static int hexNibble(int c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
  if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
  return -1;
}

static bool parseUIntToken(const String &s, unsigned long &value) {
  if (s.length() == 0) return false;
  value = 0;
  for (size_t i = 0; i < s.length(); i++) {
    char ch = s[i];
    if (ch < '0' || ch > '9') return false;
    // clamp early so very long numeric tokens cannot overflow
    if (value > 6000000UL) {
      value = 6000000UL;
      continue;
    }
    value = value * 10UL + (unsigned long)(ch - '0');
  }
  return true;
}

static void doSleep(unsigned long ms) {
  const unsigned long MAX_SLEEP_MS = 60000UL;
  if (ms > MAX_SLEEP_MS) ms = MAX_SLEEP_MS;
  Serial.print("[WAIT ");
  Serial.print(ms);
  Serial.println("ms]");
  Serial.flush();
  delay(ms);
}

static bool parseRepeatSuffix(const String &token, String &base, unsigned long &count) {
  int star = token.lastIndexOf('*');
  if (star <= 0 || star == (int)token.length() - 1) return false;

  String suffix = token.substring(star + 1);
  unsigned long n = 0;
  if (!parseUIntToken(suffix, n) || n == 0) return false;

  base = token.substring(0, star);
  count = n;
  if (count > 100UL) count = 100UL; // safety cap
  return true;
}

static void processEscapedTokenOnce(const String &token) {
  if (token.length() == 0) return;

  // Named tokens (minimal set; extend as needed)
  String t = token;
  t.toUpperCase();

  // sleep/wait N: "sleep" or "wait" sets pendingSleep; the next token is ms.
  // Also support compact forms like sleep:100 / wait=100.
  if (t == "SLEEP" || t == "WAIT") {
    pendingSleep = true;
    Serial.print("[WAIT expects ms] ");
    return;
  }
  int sep = t.indexOf(':');
  if (sep < 0) sep = t.indexOf('=');
  if (sep > 0) {
    String head = t.substring(0, sep);
    if (head == "SLEEP" || head == "WAIT") {
      unsigned long ms = 0;
      if (parseUIntToken(token.substring(sep + 1), ms)) {
        doSleep(ms);
      } else {
        Serial.print("[WAIT invalid ms] ");
      }
      return;
    }
  }

  if (t == "ENTER" || t == "RETURN") { sendKey(KEY_RETURN); return; }
  if (t == "TAB") { sendKey(KEY_TAB); return; }
  if (t == "ESC" || t == "ESCAPE") { sendKey(KEY_ESC); return; }
  if (t == "SPACE") { sendKey(' '); return; }
  if (t == "BKSP" || t == "BACKSPACE" || t == "BS") { sendKey(KEY_BACKSPACE); return; }
  if (t == "DEL" || t == "DELETE") { sendKey(KEY_DELETE); return; }

  // Hex token like 0x41 or x41
  if ((t.startsWith("0X") && t.length() == 4) || (t.startsWith("X") && t.length() == 3)) {
    int start = t.startsWith("0X") ? 2 : 1;
    int h1 = hexNibble(t[start]);
    int h2 = hexNibble(t[start + 1]);
    if (h1 >= 0 && h2 >= 0) {
      handleChar((h1 << 4) | h2);
      return;
    }
  }

  // Fallback: send token chars as usual
  for (size_t i = 0; i < token.length(); i++) {
    handleChar((unsigned char)token[i]);
  }
}

static void processEscapedToken(const String &token) {
  if (token.length() == 0) return;

  if (pendingSleep) {
    pendingSleep = false;
    unsigned long ms = 0;
    if (parseUIntToken(token, ms)) {
      doSleep(ms);
    } else {
      Serial.print("[WAIT invalid ms '");
      Serial.print(token);
      Serial.print("'] ");
      processEscapedTokenOnce(token);
    }
    return;
  }

  String base = token;
  unsigned long count = 1;
  if (parseRepeatSuffix(token, base, count)) {
    Serial.print("[REPEAT ");
    Serial.print(count);
    Serial.print("x '");
    Serial.print(base);
    Serial.println("'] ");
    for (unsigned long i = 0; i < count; i++) {
      processEscapedTokenOnce(base);
    }
    return;
  }

  processEscapedTokenOnce(token);
}

static void processSpaceSeparatedString(const String &s) {
  String token = "";
  for (size_t i = 0; i < s.length(); i++) {
    char ch = s[i];
    if (ch == ' ' || ch == '\t') {
      if (token.length() > 0) {
        processEscapedToken(token);
        token = "";
      }
    } else {
      token += ch;
    }
  }
  if (token.length() > 0) {
    processEscapedToken(token);
  }
}

static bool handleCharWithEscapes(int c) {
  if (c < 0) return false;

  switch (escState) {
    case ESC_NONE:
      if (c == '\\') {
        escState = ESC_SEEN_BACKSLASH;
        Serial.print("[ESC]");
        return true; // consumed, waiting for next
      }
      return handleChar(c);

    case ESC_SEEN_BACKSLASH:
      if (c == '\\') {
        escState = ESC_NONE;
        return handleChar('\\'); // send backslash key
      }
      if (c == ' ') {
        escState = ESC_SPACE_STRING;
        escBuffer = "";
        Serial.print("[ESC token mode]");
        return true;
      }
      if (c == 'x' || c == 'X') {
        escState = ESC_HEX;
        escHex = "";
        Serial.print("[ESC hex]");
        return true;
      }
      // fallback: send the char as usual
      escState = ESC_NONE;
      Serial.print("[ESC fallback] ");
      return handleChar(c);

    case ESC_SPACE_STRING:
      if (c == '\r' || c == '\n') {
        // end of string: flush any pending token
        if (escBuffer.length() > 0) {
          Serial.print("[ESC token '");
          Serial.print(escBuffer);
          Serial.print("'] ");
          processEscapedToken(escBuffer);
          escBuffer = "";
        }
        if (pendingSleep) {
          pendingSleep = false;
          Serial.print("[WAIT missing ms] ");
        }
        Serial.print("[ESC token-mode end] ");
        escState = ESC_NONE;
        return true;
      }
      if (c == ' ' || c == '\t') {
        // whitespace = token separator; process token immediately
        if (escBuffer.length() > 0) {
          Serial.print("[ESC token '");
          Serial.print(escBuffer);
          Serial.print("'] ");
          processEscapedToken(escBuffer);
          escBuffer = "";
        }
        return true;
      }
      // printable char: append to current token
      escBuffer += (char)c;
      return true; // consumed

    case ESC_HEX: {
      int n = hexNibble(c);
      if (n < 0) {
        // invalid hex: abort sequence, fallback to sending this char as usual
        Serial.print("[ESC hex invalid] ");
        escState = ESC_NONE;
        escHex = "";
        return handleChar(c);
      }
      escHex += (char)c;
      if (escHex.length() >= 2) {
        int h1 = hexNibble(escHex[0]);
        int h2 = hexNibble(escHex[1]);
        int value = (h1 << 4) | h2;
        Serial.print("[ESC hex 0x");
        Serial.print(value, HEX);
        Serial.print("] ");
        escState = ESC_NONE;
        escHex = "";
        return handleChar(value);
      }
      return true; // waiting for second nibble
    }
  }

  escState = ESC_NONE;
  return handleChar(c);
}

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
  Serial.println("Ready: chars + escapes. CR/LF=Enter, TAB(0x09)=Tab, BS(0x08)/DEL(0x7F)=Backspace.");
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

  while (Serial.available()) {
    int c = Serial.read();

    // Avoid double action on CRLF from some terminals.
    if (c == '\n' && lastRx == '\r') {
      lastRx = c;
      continue;
    }
    lastRx = c;

    Serial.print("RX: 0x");
    Serial.print(c, HEX);
    Serial.print(" ");
    if (c >= 32 && c <= 126) {
      Serial.print("'");
      Serial.print((char)c);
      Serial.print("' ");
    }
    if (c == '\r') Serial.print("[CR] ");
    if (c == '\n') Serial.print("[LF] ");
    if (c == 9) Serial.print("[TAB] ");
    if (c == 8 || c == 127) Serial.print("[BS/DEL->BKSP] ");

    if (!bleKeyboard.isConnected()) {
      Serial.println("(ignored: BLE not connected)");
      Serial.flush();
      continue;
    }

    bool ok = handleCharWithEscapes(c);
    Serial.println(ok ? "sent/consumed" : "ignored (unsupported)");
    Serial.flush();
  }
}
