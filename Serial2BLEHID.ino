#define USE_NIMBLE
#include <NimBLEDevice.h>
#include <BleKeyboard.h>
#include <Preferences.h>
#include "nimble/nimble/host/include/host/ble_hs.h"

BleKeyboard bleKeyboard("ESP32-Digit-KBD", "Espressif", 100);

static const int SEQUENCE_COUNT = 10;
static const size_t SEQUENCE_MAX_LEN = 120;
static const size_t BLE_NAME_MAX_LEN = 15;

// ANSI/VT100 terminal escape parsing (ESC = 0x1B). A short timeout distinguishes
// a standalone Esc key from the start of F-key/arrow/navigation sequences.
static const unsigned long ANSI_TIMEOUT_DEFAULT_MS = 40UL;
static const unsigned long ANSI_TIMEOUT_MIN_MS = 2UL;
static const unsigned long ANSI_TIMEOUT_MAX_MS = 1024UL;
static unsigned long ansiTimeoutMs = ANSI_TIMEOUT_DEFAULT_MS;
static const size_t ANSI_MAX_LEN = 8;
static bool ansiActive = false;
static String ansiBuf = "";
static unsigned long ansiTs = 0;

// NimBLE own-address types (numeric to avoid depending on host header macros here).
static const uint8_t S2B_ADDR_PUBLIC = 0x00;
static const uint8_t S2B_ADDR_RANDOM = 0x01;
static const uint8_t S2B_ADDR_RPA_PUBLIC = 0x02;

struct Settings {
  String layout;
  String bleName;
  String randmac;   // "off", "random", or "rpa"
  uint16_t escTimeoutMs;
  String seq[SEQUENCE_COUNT];
};

static Preferences prefs;
static Settings settings;

unsigned long lastBeat = 0;
bool ledState = false;
int lastRx = -1;

static void settingsResetDefaults();
static void settingsLoad();
static void settingsSave();
static void printSettings();
static void executeConfigCommand(String line);
static void feedSequence(const String &s);
static void ansiReset();
static void ansiFinishStandalone();
static bool handleAnsiByte(int c);
static void startAnsiSequence();

// --- Persistent settings (NVS via Preferences) ---
static void settingsResetDefaults() {
  settings.layout = "us";
  settings.bleName = "ESP32-Digit-KBD";
  settings.randmac = "off";
  settings.escTimeoutMs = (uint16_t)ANSI_TIMEOUT_DEFAULT_MS;
  ansiTimeoutMs = ANSI_TIMEOUT_DEFAULT_MS;
  for (int i = 0; i < SEQUENCE_COUNT; i++) {
    settings.seq[i] = "";
  }
}

static String sequenceKey(int slot) {
  return String("seq") + String(slot);
}

static String sanitizeName(String s) {
  s.trim();
  if (s.length() == 0) return "ESP32-Digit-KBD";
  if (s.length() > BLE_NAME_MAX_LEN) s = s.substring(0, BLE_NAME_MAX_LEN);
  return s;
}

static String sanitizeRandmac(String s) {
  s.trim();
  s.toLowerCase();
  if (s == "random" || s == "rpa") return s;
  return "off";
}

static void settingsLoad() {
  settingsResetDefaults();
  if (!prefs.begin("serial2ble", false)) {
    Serial.println("[CFG] NVS open failed; using defaults");
    return;
  }

  settings.layout = prefs.getString("layout", "us");
  if (settings.layout.length() == 0) settings.layout = "us";
  settings.bleName = sanitizeName(prefs.getString("name", "ESP32-Digit-KBD"));
  settings.randmac = sanitizeRandmac(prefs.getString("randmac", "off"));
  uint16_t savedEsc = prefs.getUShort("escms", (uint16_t)ANSI_TIMEOUT_DEFAULT_MS);
  if (savedEsc < ANSI_TIMEOUT_MIN_MS || savedEsc > ANSI_TIMEOUT_MAX_MS) {
    savedEsc = (uint16_t)ANSI_TIMEOUT_DEFAULT_MS;
  }
  settings.escTimeoutMs = savedEsc;
  ansiTimeoutMs = savedEsc;
  for (int slot = 1; slot <= SEQUENCE_COUNT; slot++) {
    String key = sequenceKey(slot);
    String value = prefs.getString(key.c_str(), "");
    if (value.length() > SEQUENCE_MAX_LEN) value = value.substring(0, SEQUENCE_MAX_LEN);
    settings.seq[slot - 1] = value;
  }
  prefs.end();
}

static void settingsSave() {
  if (!prefs.begin("serial2ble", false)) {
    Serial.println("[CFG] NVS open failed; settings NOT saved");
    return;
  }
  prefs.putString("layout", settings.layout);
  prefs.putString("name", settings.bleName);
  prefs.putString("randmac", settings.randmac);
  prefs.putUShort("escms", settings.escTimeoutMs);
  for (int slot = 1; slot <= SEQUENCE_COUNT; slot++) {
    String key = sequenceKey(slot);
    prefs.putString(key.c_str(), settings.seq[slot - 1]);
  }
  prefs.end();
  Serial.println("[CFG] settings saved to NVS");
}

static void printBleAddressInfo() {
  Serial.print("  BLE identity: ");
  Serial.println(BLEDevice::getAddress().toString().c_str());
  ble_addr_t rndAddr;
  rndAddr.type = BLE_ADDR_RANDOM;
  for (int i = 0; i < 6; i++) rndAddr.val[i] = 0;
  if (ble_hs_id_copy_addr(BLE_ADDR_RANDOM, rndAddr.val, NULL) == 0) {
    Serial.print("  BLE random  : ");
    Serial.println(NimBLEAddress(rndAddr).toString().c_str());
  }
}

static void printSettings() {
  Serial.println("=== Settings ===");
  Serial.print("  layout : "); Serial.println(settings.layout);
  Serial.print("  name   : "); Serial.println(settings.bleName);
  Serial.print("  randmac: "); Serial.println(settings.randmac);
  Serial.print("  ESC timeout: "); Serial.print(settings.escTimeoutMs); Serial.println(" ms");
  printBleAddressInfo();
  for (int slot = 1; slot <= SEQUENCE_COUNT; slot++) {
    Serial.print("  seq"); Serial.print(slot); Serial.print(": ");
    if (settings.seq[slot - 1].length() == 0) {
      Serial.println("<empty>");
    } else {
      Serial.print("["); Serial.print(settings.seq[slot - 1].length());
      Serial.print("] "); Serial.println(settings.seq[slot - 1]);
    }
  }
  Serial.println("=== End settings ===");
}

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
//   "\#cmd"     -> config line mode: cmd is read until EOL (not sent to BLE)
// Token mode also supports:
//   sleep N / wait N  -> wait N milliseconds (N is the next token)
//   token*N           -> repeat token N times (e.g. bksp*5)
enum EscapeState {
  ESC_NONE,
  ESC_SEEN_BACKSLASH,
  ESC_SPACE_STRING,
  ESC_HEX,
  ESC_CONFIG_LINE            // "\# <command>" until end of line
};

static EscapeState escState = ESC_NONE;
static String escBuffer = "";      // used for token mode
static String escHex = "";         // used for hex mode
static String cfgBuffer = "";      // used for config line mode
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

static uint8_t functionKeyCode(int n) {
  switch (n) {
    case 1:  return KEY_F1;   case 2:  return KEY_F2;   case 3:  return KEY_F3;
    case 4:  return KEY_F4;   case 5:  return KEY_F5;   case 6:  return KEY_F6;
    case 7:  return KEY_F7;   case 8:  return KEY_F8;   case 9:  return KEY_F9;
    case 10: return KEY_F10;  case 11: return KEY_F11;  case 12: return KEY_F12;
    case 13: return KEY_F13;  case 14: return KEY_F14;  case 15: return KEY_F15;
    case 16: return KEY_F16;  case 17: return KEY_F17;  case 18: return KEY_F18;
    case 19: return KEY_F19;  case 20: return KEY_F20;  case 21: return KEY_F21;
    case 22: return KEY_F22;  case 23: return KEY_F23;  case 24: return KEY_F24;
    default: return 0;
  }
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

  // Function keys F1..F24 (use token mode: \ F1 ... \ F24)
  if (t.length() > 1 && t.charAt(0) == 'F') {
    int fn = t.substring(1).toInt();
    uint8_t key = functionKeyCode(fn);
    if (key != 0) {
      sendKey(key);
      return;
    }
  }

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

static void endTokenMode(bool announce) {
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
  if (announce) Serial.print("[ESC token-mode end] ");
  escState = ESC_NONE;
}

// --- ANSI/VT100 escape sequences from Linux console / xterm ---
// Sequences below are the bytes AFTER the leading 0x1B.
struct AnsiKey {
  const char *seq;
  uint8_t key;
  bool shifted;
};

static const AnsiKey ANSI_KEYS[] = {
  // F1-F4: application mode (ESC O P/Q/R/S), xterm (ESC [ 11~..14~), Linux console (ESC [ [ A..D)
  {"OP",  KEY_F1,  false}, {"[11~", KEY_F1,  false}, {"[[A", KEY_F1,  false},
  {"OQ",  KEY_F2,  false}, {"[12~", KEY_F2,  false}, {"[[B", KEY_F2,  false},
  {"OR",  KEY_F3,  false}, {"[13~", KEY_F3,  false}, {"[[C", KEY_F3,  false},
  {"OS",  KEY_F4,  false}, {"[14~", KEY_F4,  false}, {"[[D", KEY_F4,  false},
  // F5-F10
  {"OT",  KEY_F5,  false}, {"[15~", KEY_F5,  false}, {"[[E", KEY_F5,  false},
  {"OU",  KEY_F6,  false}, {"[17~", KEY_F6,  false},
  {"OV",  KEY_F7,  false}, {"[18~", KEY_F7,  false},
  {"OW",  KEY_F8,  false}, {"[19~", KEY_F8,  false},
  {"OX",  KEY_F9,  false}, {"[20~", KEY_F9,  false},
  {"OY",  KEY_F10, false}, {"[21~", KEY_F10, false},
  // F11-F12
  {"O[",  KEY_F11, false}, {"[23~", KEY_F11, false},
  {"O\\", KEY_F12, false}, {"[24~", KEY_F12, false},
  // F13-F24 (xterm)
  {"[25~", KEY_F13, false}, {"[26~", KEY_F14, false},
  {"[27~", KEY_F15, false}, {"[28~", KEY_F16, false},
  {"[29~", KEY_F17, false}, {"[30~", KEY_F18, false},
  {"[31~", KEY_F19, false}, {"[32~", KEY_F20, false},
  {"[33~", KEY_F21, false}, {"[34~", KEY_F22, false},
  {"[35~", KEY_F23, false}, {"[36~", KEY_F24, false},
  // Arrows (normal and application cursor modes)
  {"[A", KEY_UP_ARROW,    false}, {"OA", KEY_UP_ARROW,    false},
  {"[B", KEY_DOWN_ARROW,  false}, {"OB", KEY_DOWN_ARROW,  false},
  {"[C", KEY_RIGHT_ARROW, false}, {"OC", KEY_RIGHT_ARROW, false},
  {"[D", KEY_LEFT_ARROW,  false}, {"OD", KEY_LEFT_ARROW,  false},
  // Navigation / editing
  {"[H", KEY_HOME,        false}, {"OH", KEY_HOME,        false}, {"[1~", KEY_HOME,   false},
  {"[F", KEY_END,         false}, {"OF", KEY_END,         false}, {"[4~", KEY_END,    false},
  {"[2~", KEY_INSERT,     false},
  {"[3~", KEY_DELETE,     false},
  {"[5~", KEY_PAGE_UP,    false},
  {"[6~", KEY_PAGE_DOWN,  false},
  {"[Z", KEY_TAB,         true}   // Shift+Tab / BackTab
};

static const size_t ANSI_KEY_COUNT = sizeof(ANSI_KEYS) / sizeof(ANSI_KEYS[0]);

static size_t ansiSeqLen(const char *s) {
  size_t n = 0;
  while (s[n] != '\0') n++;
  return n;
}

static bool ansiSeqEquals(const String &buf, const char *seq) {
  size_t n = ansiSeqLen(seq);
  if (buf.length() != n) return false;
  for (size_t i = 0; i < n; i++) {
    if (buf[i] != seq[i]) return false;
  }
  return true;
}

static bool ansiMatch(const String &buf, uint8_t &key, bool &shifted) {
  for (size_t i = 0; i < ANSI_KEY_COUNT; i++) {
    if (ansiSeqEquals(buf, ANSI_KEYS[i].seq)) {
      key = ANSI_KEYS[i].key;
      shifted = ANSI_KEYS[i].shifted;
      return true;
    }
  }
  return false;
}

static bool ansiIsPrefix(const String &buf) {
  for (size_t i = 0; i < ANSI_KEY_COUNT; i++) {
    const char *seq = ANSI_KEYS[i].seq;
    size_t n = ansiSeqLen(seq);
    if (buf.length() > n) continue;
    bool ok = true;
    for (size_t j = 0; j < buf.length(); j++) {
      if (buf[j] != seq[j]) { ok = false; break; }
    }
    if (ok) return true;
  }
  return false;
}

static void ansiReset() {
  ansiActive = false;
  ansiBuf = "";
  ansiTs = 0;
}

static void ansiFinishStandalone() {
  if (!ansiActive) return;
  ansiReset();
  Serial.print("[ANSI Esc] ");
  sendKey(KEY_ESC);
}

static void startAnsiSequence() {
  if (escState == ESC_SPACE_STRING) endTokenMode(false);
  else if (escState != ESC_NONE) {
    escState = ESC_NONE;
    escHex = "";
  }
  ansiActive = true;
  ansiBuf = "";
  ansiTs = millis();
  Serial.print("[ANSI start] ");
}

static bool handleAnsiByte(int c) {
  ansiTs = millis();
  if (c < 0) {
    ansiFinishStandalone();
    return false;
  }

  // Two ESCs in a row: deliver the first immediately, keep listening after the second.
  if (ansiBuf.length() == 0 && c == 0x1B) {
    Serial.print("[ANSI Esc] ");
    sendKey(KEY_ESC);
    ansiTs = millis();
    return true;
  }

  ansiBuf += (char)c;

  uint8_t key = 0;
  bool shifted = false;
  if (ansiMatch(ansiBuf, key, shifted)) {
    Serial.print("[ANSI ");
    Serial.print(ansiBuf);
    Serial.println("]");
    ansiReset();
    if (shifted) sendShifted(key);
    else sendKey(key);
    return true;
  }

  if (!ansiIsPrefix(ansiBuf) || ansiBuf.length() >= ANSI_MAX_LEN) {
    // Unknown sequence: emit the Esc, then replay the bytes normally.
    String replay = ansiBuf;
    ansiReset();
    Serial.print("[ANSI fallback] ");
    sendKey(KEY_ESC);
    for (size_t i = 0; i < replay.length(); i++) {
      handleCharWithEscapes((unsigned char)replay[i]);
    }
    return true;
  }

  return true; // still a possible sequence prefix
}

static bool handleCharWithEscapes(int c) {
  if (c < 0) return false;

  if (ansiActive) return handleAnsiByte(c);
  if (c == 0x1B) {
    startAnsiSequence();
    return true;
  }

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
      if (c == '#') {
        escState = ESC_CONFIG_LINE;
        cfgBuffer = "";
        Serial.print("[CFG mode] ");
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
        endTokenMode(true);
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

    case ESC_CONFIG_LINE:
      if (c == '\r' || c == '\n') {
        escState = ESC_NONE;
        executeConfigCommand(cfgBuffer);
        cfgBuffer = "";
        return true;
      }
      if (c == '\b' || c == 127) {
        if (cfgBuffer.length() > 0) cfgBuffer.remove(cfgBuffer.length() - 1);
        return true;
      }
      if (c >= 32 && c <= 126) {
        if (cfgBuffer.length() < 160) cfgBuffer += (char)c;
        return true;
      }
      return true; // ignore other bytes in config mode
  }

  escState = ESC_NONE;
  return handleChar(c);
}

static void splitFirstToken(const String &line, String &first, String &rest) {
  size_t i = 0;
  while (i < line.length() && line[i] != ' ' && line[i] != '\t') i++;
  first = line.substring(0, i);
  rest = line.substring(i);
  rest.trim();
}

static bool parseSlot(const String &s, int &slot) {
  if (s.length() == 0) return false;
  for (size_t i = 0; i < s.length(); i++) {
    if (s[i] < '0' || s[i] > '9') return false;
  }
  long n = s.toInt();
  if (n < 1 || n > SEQUENCE_COUNT) return false;
  slot = (int)n;
  return true;
}

static void feedSequence(const String &s) {
  if (ansiActive) ansiReset(); // stored sequences use token mode, not raw ESC bytes
  if (escState == ESC_CONFIG_LINE) {
    escState = ESC_NONE;
    cfgBuffer = "";
  }

  int prev = -1;
  for (size_t i = 0; i < s.length(); i++) {
    int c = (unsigned char)s[i];
    if (c == '\n' && prev == '\r') { prev = c; continue; }
    prev = c;
    handleCharWithEscapes(c);
    if (escState == ESC_CONFIG_LINE) {
      // Sequences contain key/escape data only; never let them re-enter config mode.
      escState = ESC_NONE;
      cfgBuffer = "";
      Serial.print("[SEQ config disabled] ");
    }
  }

  if (escState == ESC_SPACE_STRING) endTokenMode(false);
  if (escState == ESC_HEX) {
    escState = ESC_NONE;
    escHex = "";
    Serial.print("[SEQ hex aborted] ");
  }
  if (escState == ESC_SEEN_BACKSLASH) {
    escState = ESC_NONE;
    Serial.print("[SEQ dangling backslash] ");
  }
}

static void executeConfigCommand(String line) {
  line.trim();
  if (line.length() == 0) return;

  String cmd, rest;
  splitFirstToken(line, cmd, rest);
  cmd.toLowerCase();

  Serial.print("[CFG] ");
  Serial.println(line);

  if (cmd == "help" || cmd == "?") {
    Serial.println("Config commands (type \\# then command then Enter):");
    Serial.println("  show                 Print settings and sequences");
    Serial.println("  layout <name>        Set stored layout name (only 'us' mapping is implemented)");
    Serial.println("  name <text>          Set BLE device name (max 15 chars, applies after reboot)");
    Serial.println("  randmac <mode>       off | random | rpa (alias: mac; applies after reboot)");
    Serial.println("  esctimeout <ms>      ESC sequence timeout 2..1024 ms (alias: escms; immediate)");
    Serial.println("  seq <1-10> <text>    Store sequence (max 120 chars; empty erases slot)");
    Serial.println("  play <1-10>          Play stored sequence");
    Serial.println("  erase <1-10>         Erase one sequence slot");
    Serial.println("  clear                Reset all settings to defaults");
    Serial.println("  reboot               Reboot to apply BLE name/MAC changes");
    Serial.println("Key tokens: \\ ENTER \\ ESC \\ F1 .. \\ F24 \\ BKSP*5 \\ sleep 100");
    Serial.println("Also parsed directly: ANSI ESC sequences (F1-F24, arrows, Home/End, Del, PgUp/PgDn)");
    return;
  }

  if (cmd == "show") {
    printSettings();
    return;
  }

  if (cmd == "layout") {
    if (rest.length() == 0) {
      Serial.print("[CFG] layout is '"); Serial.print(settings.layout); Serial.println("'");
      return;
    }
    settings.layout = rest;
    if (settings.layout.length() > 16) settings.layout = settings.layout.substring(0, 16);
    settingsSave();
    if (settings.layout != "us") {
      Serial.print("[CFG] NOTE: layout '"); Serial.print(settings.layout);
      Serial.println("' stored, but only 'us' key mapping is implemented.");
    }
    return;
  }

  if (cmd == "name") {
    if (rest.length() == 0) {
      Serial.print("[CFG] name is '"); Serial.print(settings.bleName); Serial.println("'");
      return;
    }
    String newName = sanitizeName(rest);
    if (rest.length() > BLE_NAME_MAX_LEN) {
      Serial.print("[CFG] name truncated to "); Serial.print(BLE_NAME_MAX_LEN);
      Serial.println(" chars");
    }
    settings.bleName = newName;
    settingsSave();
    Serial.println("[CFG] name will apply after reboot (or send \\#reboot)");
    return;
  }

  if (cmd == "randmac" || cmd == "mac") {
    if (rest.length() == 0) {
      Serial.print("[CFG] MAC mode is '"); Serial.print(settings.randmac); Serial.println("'");
      return;
    }
    settings.randmac = sanitizeRandmac(rest);
    settingsSave();
    Serial.print("[CFG] MAC mode set to '"); Serial.print(settings.randmac);
    Serial.println("' (applies after reboot)");
    return;
  }

  if (cmd == "esctimeout" || cmd == "escms") {
    if (rest.length() == 0) {
      Serial.print("[CFG] ESC timeout is "); Serial.print(settings.escTimeoutMs);
      Serial.println(" ms");
      return;
    }
    unsigned long ms = 0;
    if (!parseUIntToken(rest, ms) || ms < ANSI_TIMEOUT_MIN_MS || ms > ANSI_TIMEOUT_MAX_MS) {
      Serial.print("[CFG] ESC timeout must be "); Serial.print(ANSI_TIMEOUT_MIN_MS);
      Serial.print(".."); Serial.println(ANSI_TIMEOUT_MAX_MS);
      return;
    }
    settings.escTimeoutMs = (uint16_t)ms;
    ansiTimeoutMs = ms;
    settingsSave();
    Serial.print("[CFG] ESC timeout set to "); Serial.print(ms);
    Serial.println(" ms (applies immediately)");
    return;
  }

  if (cmd == "seq") {
    String slotStr, text;
    splitFirstToken(rest, slotStr, text);
    int slot = 0;
    if (!parseSlot(slotStr, slot)) {
      Serial.println("[CFG] usage: seq <1-10> <text>");
      return;
    }
    if (text.length() > SEQUENCE_MAX_LEN) {
      Serial.print("[CFG] sequence too long: "); Serial.print(text.length());
      Serial.print(" > "); Serial.println(SEQUENCE_MAX_LEN);
      return;
    }
    settings.seq[slot - 1] = text;
    settingsSave();
    Serial.print("[CFG] seq"); Serial.print(slot);
    Serial.print(" stored ("); Serial.print(text.length()); Serial.println(" chars)");
    return;
  }

  if (cmd == "play") {
    int slot = 0;
    if (!parseSlot(rest, slot)) {
      Serial.println("[CFG] usage: play <1-10>");
      return;
    }
    if (settings.seq[slot - 1].length() == 0) {
      Serial.print("[CFG] seq"); Serial.print(slot); Serial.println(" is empty");
      return;
    }
    if (!bleKeyboard.isConnected()) {
      Serial.println("[CFG] BLE not connected; not playing");
      return;
    }
    Serial.print("[CFG] playing seq"); Serial.println(slot);
    feedSequence(settings.seq[slot - 1]);
    Serial.print("[CFG] seq"); Serial.print(slot); Serial.println(" done");
    return;
  }

  if (cmd == "erase" || cmd == "del") {
    int slot = 0;
    if (!parseSlot(rest, slot)) {
      Serial.println("[CFG] usage: erase <1-10>");
      return;
    }
    settings.seq[slot - 1] = "";
    settingsSave();
    Serial.print("[CFG] seq"); Serial.print(slot); Serial.println(" erased");
    return;
  }

  if (cmd == "clear") {
    settingsResetDefaults();
    settingsSave();
    Serial.println("[CFG] defaults restored; reboot to apply BLE name/MAC");
    return;
  }

  if (cmd == "reboot") {
    Serial.println("[CFG] rebooting...");
    Serial.flush();
    ESP.restart();
    return;
  }

  Serial.print("[CFG] unknown command: "); Serial.println(cmd);
  Serial.println("[CFG] send \\#help for the command list");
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

  settingsLoad();
  Serial.print("[CFG] loaded layout='"); Serial.print(settings.layout);
  Serial.print("' name='"); Serial.print(settings.bleName);
  Serial.print("' randmac='"); Serial.print(settings.randmac);
  Serial.print("' ESC timeout="); Serial.print(settings.escTimeoutMs);
  Serial.println("ms");
  Serial.flush();

  uint8_t ownAddrType = S2B_ADDR_PUBLIC;
  if (settings.randmac == "random") ownAddrType = S2B_ADDR_RANDOM;
  else if (settings.randmac == "rpa") ownAddrType = S2B_ADDR_RPA_PUBLIC;

  // Must be set before BLEDevice::init().
  BLEDevice::setOwnAddrType(ownAddrType);

  Serial.println("Starting BLE keyboard...");
  Serial.flush();
  BLEDevice::init(settings.bleName.c_str());

  if (ownAddrType == S2B_ADDR_RANDOM) {
    ble_addr_t rndAddr;
    if (ble_hs_id_gen_rnd(0, &rndAddr) == 0) {
      int rc = ble_hs_id_set_rnd(rndAddr.val);
      if (rc == 0) {
        Serial.println("[CFG] using fresh random static BLE address");
      } else {
        Serial.print("[CFG] ble_hs_id_set_rnd failed: "); Serial.println(rc);
      }
    } else {
      Serial.println("[CFG] ble_hs_id_gen_rnd failed");
    }
  }

  bleKeyboard.setName(settings.bleName.c_str());
  bleKeyboard.begin();  // calls BLEDevice::init again, which is a no-op when initialized
  Serial.println("BLE keyboard started.");
  printBleAddressInfo();
  Serial.println("Ready: chars + escapes. CR/LF=Enter, TAB(0x09)=Tab, BS(0x08)/DEL(0x7F)=Backspace.");
  Serial.println("Config: send \\#help then Enter for settings/sequences.");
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
    if (c == 0x1B) Serial.print("[ESC byte] ");

    // Settings/config input must work even before a BLE host connects.
    bool escapeStart = (c == '\\' || c == 0x1B);
    bool configInput = (escState == ESC_CONFIG_LINE) ||
                       (escState == ESC_SEEN_BACKSLASH && c == '#');
    bool escapeInput = ansiActive || (escState != ESC_NONE) || escapeStart;

    if (!bleKeyboard.isConnected() && !configInput && !escapeInput) {
      Serial.println("(ignored: BLE not connected)");
      Serial.flush();
      continue;
    }

    bool ok = handleCharWithEscapes(c);
    Serial.println(ok ? "sent/consumed" : "ignored (unsupported)");
    Serial.flush();
  }

  // No more serial bytes: if ESC was alone, deliver it after the timeout.
  if (ansiActive && (millis() - ansiTs > ansiTimeoutMs)) {
    ansiFinishStandalone();
  }
}
