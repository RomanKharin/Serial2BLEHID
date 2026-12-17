#define USE_NIMBLE
#include <NimBLEDevice.h>
#include <BleKeyboard.h>
#include <Preferences.h>
#include "nimble/nimble/host/include/host/ble_hs.h"
#include <string.h>
#include "remote_map.h"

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

// Modifier bits used by the layout tables.
static const uint8_t MOD_SHIFT = 0x01;
static const uint8_t MOD_ALTGR = 0x02;

enum LayoutId {
  LAYOUT_US = 0,
  LAYOUT_UK,
  LAYOUT_DE,
  LAYOUT_FR,
  LAYOUT_RAW
};
static LayoutId currentLayout = LAYOUT_US;

// --- Keyboard layout support ---
// Table entry: (modifier bits << 8) | HID usage. 0 means "not available".
static uint16_t layoutTables[5][128];

#define KME(h, m) ((uint16_t)(((uint16_t)(m) << 8) | (uint16_t)(h)))
#define KMS(h) KME(h, MOD_SHIFT)
#define KMA(h) KME(h, MOD_ALTGR)

struct ExtKeyEntry {
  uint32_t cp;
  uint8_t hid;
  uint8_t mods;
};

static void setMap(uint16_t *t, int ch, uint8_t hid, uint8_t mods) {
  if (ch >= 0 && ch < 128) t[ch] = KME(hid, mods);
}

static void fillLettersDigits(uint16_t *t) {
  for (int i = 0; i < 26; i++) {
    setMap(t, 'a' + i, (uint8_t)(0x04 + i), 0);
    setMap(t, 'A' + i, (uint8_t)(0x04 + i), MOD_SHIFT);
  }
  for (int i = 0; i < 10; i++) {
    setMap(t, '0' + i, (uint8_t)(i == 0 ? 0x27 : (0x1E + i - 1)), 0);
  }
}

static void fillLayoutUs(uint16_t *t) {
  fillLettersDigits(t);
  setMap(t, ' ', 0x2C, 0); setMap(t, '`', 0x35, 0); setMap(t, '-', 0x2D, 0);
  setMap(t, '=', 0x2E, 0); setMap(t, '/', 0x38, 0); setMap(t, ',', 0x36, 0);
  setMap(t, ';', 0x33, 0); setMap(t, '\'', 0x34, 0); setMap(t, '.', 0x37, 0);
  setMap(t, '[', 0x2F, 0); setMap(t, ']', 0x30, 0); setMap(t, '\\', 0x31, 0);
  setMap(t, '~', 0x35, MOD_SHIFT); setMap(t, '!', 0x1E, MOD_SHIFT);
  setMap(t, '@', 0x1F, MOD_SHIFT); setMap(t, '#', 0x20, MOD_SHIFT);
  setMap(t, '$', 0x21, MOD_SHIFT); setMap(t, '%', 0x22, MOD_SHIFT);
  setMap(t, '^', 0x23, MOD_SHIFT); setMap(t, '&', 0x24, MOD_SHIFT);
  setMap(t, '*', 0x25, MOD_SHIFT); setMap(t, '(', 0x26, MOD_SHIFT);
  setMap(t, ')', 0x27, MOD_SHIFT); setMap(t, '_', 0x2D, MOD_SHIFT);
  setMap(t, '+', 0x2E, MOD_SHIFT); setMap(t, '<', 0x36, MOD_SHIFT);
  setMap(t, '>', 0x37, MOD_SHIFT); setMap(t, '?', 0x38, MOD_SHIFT);
  setMap(t, '{', 0x2F, MOD_SHIFT); setMap(t, '}', 0x30, MOD_SHIFT);
  setMap(t, '|', 0x31, MOD_SHIFT); setMap(t, '"', 0x34, MOD_SHIFT);
  setMap(t, ':', 0x33, MOD_SHIFT);
}

static void fillLayoutUk(uint16_t *t) {
  fillLettersDigits(t);
  // ISO UK: #/~ is 0x32, backslash/pipe is 0x64, pound is Shift+3.
  setMap(t, ' ', 0x2C, 0); setMap(t, '`', 0x35, 0); setMap(t, '-', 0x2D, 0);
  setMap(t, '=', 0x2E, 0); setMap(t, '/', 0x38, 0); setMap(t, ',', 0x36, 0);
  setMap(t, ';', 0x33, 0); setMap(t, '\'', 0x34, 0); setMap(t, '.', 0x37, 0);
  setMap(t, '[', 0x2F, 0); setMap(t, ']', 0x30, 0); setMap(t, '\\', 0x64, 0);
  setMap(t, '#', 0x32, 0);
  setMap(t, '~', 0x32, MOD_SHIFT); setMap(t, '!', 0x1E, MOD_SHIFT);
  setMap(t, '"', 0x1F, MOD_SHIFT); setMap(t, '@', 0x34, MOD_SHIFT);
  setMap(t, '$', 0x21, MOD_SHIFT); setMap(t, '%', 0x22, MOD_SHIFT);
  setMap(t, '^', 0x23, MOD_SHIFT); setMap(t, '&', 0x24, MOD_SHIFT);
  setMap(t, '*', 0x25, MOD_SHIFT); setMap(t, '(', 0x26, MOD_SHIFT);
  setMap(t, ')', 0x27, MOD_SHIFT); setMap(t, '_', 0x2D, MOD_SHIFT);
  setMap(t, '+', 0x2E, MOD_SHIFT); setMap(t, '<', 0x36, MOD_SHIFT);
  setMap(t, '>', 0x37, MOD_SHIFT); setMap(t, '?', 0x38, MOD_SHIFT);
  setMap(t, '{', 0x2F, MOD_SHIFT); setMap(t, '}', 0x30, MOD_SHIFT);
  setMap(t, '|', 0x64, MOD_SHIFT); setMap(t, ':', 0x33, MOD_SHIFT);
}

static void fillLayoutDe(uint16_t *t) {
  fillLettersDigits(t);
  // QWERTZ: y and z swap physical positions.
  setMap(t, 'y', 0x1D, 0); setMap(t, 'Y', 0x1D, MOD_SHIFT);
  setMap(t, 'z', 0x1C, 0); setMap(t, 'Z', 0x1C, MOD_SHIFT);
  setMap(t, ' ', 0x2C, 0); setMap(t, '^', 0x35, 0); setMap(t, '?', 0x2D, MOD_SHIFT);
  setMap(t, '`', 0x2E, MOD_SHIFT); setMap(t, '-', 0x38, 0); setMap(t, '_', 0x38, MOD_SHIFT);
  setMap(t, '=', 0x27, MOD_SHIFT); setMap(t, '+', 0x30, 0); setMap(t, '*', 0x30, MOD_SHIFT);
  setMap(t, '#', 0x32, 0); setMap(t, '\'', 0x32, MOD_SHIFT);
  setMap(t, '<', 0x64, 0); setMap(t, '>', 0x64, MOD_SHIFT); setMap(t, '|', 0x64, MOD_ALTGR);
  setMap(t, ',', 0x36, 0); setMap(t, ';', 0x36, MOD_SHIFT);
  setMap(t, '.', 0x37, 0); setMap(t, ':', 0x37, MOD_SHIFT);
  setMap(t, '/', 0x24, MOD_SHIFT); setMap(t, '!', 0x1E, MOD_SHIFT);
  setMap(t, '"', 0x1F, MOD_SHIFT); setMap(t, '$', 0x21, MOD_SHIFT);
  setMap(t, '%', 0x22, MOD_SHIFT); setMap(t, '&', 0x23, MOD_SHIFT);
  setMap(t, '(', 0x25, MOD_SHIFT); setMap(t, ')', 0x26, MOD_SHIFT);
  // AltGr combinations for brackets, backslash, @.
  setMap(t, '{', 0x24, MOD_ALTGR); setMap(t, '[', 0x25, MOD_ALTGR);
  setMap(t, ']', 0x26, MOD_ALTGR); setMap(t, '}', 0x27, MOD_ALTGR);
  setMap(t, '\\', 0x2D, MOD_ALTGR); setMap(t, '@', 0x1C, MOD_ALTGR);
}

static void fillLayoutFr(uint16_t *t) {
  // AZERTY: map by physical HID key position.
  static const uint8_t letters[26] = {
    0x14, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F,
    0x10, 0x11, 0x12, 0x13, 0x04, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1D, 0x1B,
    0x1C, 0x1A
  };
  for (int i = 0; i < 26; i++) {
    setMap(t, 'a' + i, letters[i], 0);
    setMap(t, 'A' + i, letters[i], MOD_SHIFT);
  }
  for (int i = 0; i < 10; i++) {
    setMap(t, '0' + i, (uint8_t)(i == 0 ? 0x27 : (0x1E + i - 1)), 0);
  }
  setMap(t, ' ', 0x2C, 0); setMap(t, '~', 0x35, MOD_SHIFT);
  setMap(t, '&', 0x1E, MOD_SHIFT); setMap(t, '"', 0x20, MOD_SHIFT);
  setMap(t, '\'', 0x21, MOD_SHIFT); setMap(t, '(', 0x22, MOD_SHIFT);
  setMap(t, '-', 0x23, MOD_SHIFT); setMap(t, '_', 0x25, MOD_SHIFT);
  setMap(t, ')', 0x2D, 0); setMap(t, '=', 0x2E, 0); setMap(t, '+', 0x2E, MOD_SHIFT);
  setMap(t, '^', 0x2F, 0); setMap(t, '$', 0x30, 0); setMap(t, '*', 0x31, 0);
  setMap(t, '%', 0x34, 0); setMap(t, '<', 0x64, 0); setMap(t, '>', 0x64, MOD_SHIFT);
  setMap(t, ',', 0x36, 0); setMap(t, '?', 0x36, MOD_SHIFT);
  setMap(t, ';', 0x37, 0); setMap(t, ':', 0x37, MOD_SHIFT);
  setMap(t, '!', 0x38, 0); setMap(t, '[', 0x22, MOD_ALTGR);
  setMap(t, ']', 0x2D, MOD_ALTGR); setMap(t, '{', 0x25, MOD_ALTGR);
  setMap(t, '}', 0x26, MOD_ALTGR); setMap(t, '@', 0x27, MOD_ALTGR);
}

static void initLayoutTables() {
  fillLayoutUs(layoutTables[LAYOUT_US]);
  fillLayoutUk(layoutTables[LAYOUT_UK]);
  fillLayoutDe(layoutTables[LAYOUT_DE]);
  fillLayoutFr(layoutTables[LAYOUT_FR]);
  for (size_t i = 0; i < 128; i++) layoutTables[LAYOUT_RAW][i] = 0; // raw bypasses table
}

static const ExtKeyEntry EXT_US[] = {};
static const ExtKeyEntry EXT_UK[] = {
  {0xA3, 0x20, MOD_SHIFT}, // £
  {0xAC, 0x35, 0}          // ¬
};
static const ExtKeyEntry EXT_DE[] = {
  {0xDF, 0x2D, 0},             // ß
  {0xE4, 0x34, 0},             // ä
  {0xF6, 0x33, 0},             // ö
  {0xFC, 0x2F, 0},             // ü
  {0xA7, 0x20, MOD_SHIFT},     // §
  {0xB0, 0x35, MOD_SHIFT},     // °
  {0x20AC, 0x08, MOD_ALTGR}    // €
};
static const ExtKeyEntry EXT_FR[] = {
  {0xE9, 0x1F, MOD_SHIFT},     // é
  {0xE8, 0x24, MOD_SHIFT},     // è
  {0xE7, 0x26, MOD_SHIFT},     // ç
  {0xE0, 0x27, MOD_SHIFT},     // à
  {0xF9, 0x33, 0},             // ù
  {0xB2, 0x35, 0},             // ²
  {0xA3, 0x30, MOD_SHIFT},     // £
  {0x20AC, 0x08, MOD_ALTGR}    // €
};

static bool mapExtendedCodepoint(int cp, uint8_t &hid, uint8_t &mods) {
  const ExtKeyEntry *table = NULL;
  size_t count = 0;
  switch (currentLayout) {
    case LAYOUT_UK: table = EXT_UK; count = sizeof(EXT_UK) / sizeof(EXT_UK[0]); break;
    case LAYOUT_DE: table = EXT_DE; count = sizeof(EXT_DE) / sizeof(EXT_DE[0]); break;
    case LAYOUT_FR: table = EXT_FR; count = sizeof(EXT_FR) / sizeof(EXT_FR[0]); break;
    default: break;
  }
  for (size_t i = 0; i < count; i++) {
    if ((int)table[i].cp == cp) {
      hid = table[i].hid;
      mods = table[i].mods;
      return true;
    }
  }
  return false;
}

static const char *layoutName(LayoutId id) {
  switch (id) {
    case LAYOUT_UK: return "uk";
    case LAYOUT_DE: return "de";
    case LAYOUT_FR: return "fr";
    case LAYOUT_RAW: return "raw";
    default: return "us";
  }
}

static LayoutId layoutIdFromName(const String &name) {
  String s = name;
  s.trim();
  s.toLowerCase();
  if (s == "uk" || s == "gb" || s == "en-gb" || s == "engb") return LAYOUT_UK;
  if (s == "de" || s == "de-de" || s == "ger" || s == "qwertz") return LAYOUT_DE;
  if (s == "fr" || s == "fr-fr" || s == "fra" || s == "azerty") return LAYOUT_FR;
  if (s == "raw" || s == "hid" || s == "scan" || s == "scancode") return LAYOUT_RAW;
  return LAYOUT_US;
}

static bool ansiActive = false;
static String ansiBuf = "";
static unsigned long ansiTs = 0;

// UTF-8 decoder for non-ASCII characters (Latin-1 bytes are handled directly).
static uint8_t utf8Need = 0;
static uint32_t utf8Cp = 0;

static void resetUtf8Decoder() {
  utf8Need = 0;
  utf8Cp = 0;
}

// NimBLE own-address types (numeric to avoid depending on host header macros here).
static const uint8_t S2B_ADDR_PUBLIC = 0x00;
static const uint8_t S2B_ADDR_RANDOM = 0x01;
static const uint8_t S2B_ADDR_RPA_PUBLIC = 0x02;

struct Settings {
  String layout;
  String bleName;
  String randmac;   // "off", "random", or "rpa"
  uint16_t escTimeoutMs;
  uint16_t vid;
  uint16_t pid;
  uint16_t version;
  String seq[SEQUENCE_COUNT];
  RemoteMap map[REMOTE_MAP_COUNT];
};

static Preferences prefs;
static Settings settings;

static const int LED_PIN = 48;
static const int LED_ON_LEVEL = HIGH;  // Onboard LED on this ESP32-S3 board is active-high
static const int LED_OFF_LEVEL = LOW;
static const unsigned long LED_BLINK_MS = 500UL;
static const unsigned long STATUS_WAITING_MS = 1000UL;
static const unsigned long STATUS_CONNECTED_MS = 60000UL;

unsigned long lastBeat = 0;
unsigned long lastBlink = 0;
bool ledState = false;
bool lastStatusConnected = false;
int lastRx = -1;

static void settingsResetDefaults();
static void settingsLoad();
static void settingsSave();
static void printSettings();
static void executeConfigCommand(String line);
static int hexNibble(int c);
static bool parseHexU16(const String &s, uint16_t &out);
static bool parseHexBytes(const String &s, uint8_t *out, size_t cap, size_t &len);
static RemoteMap *findRemoteMap(const String &name);
static void sendRawKeyTap(uint8_t usage);
static void sendConsumerTap(uint16_t usage);
static void sendVendorTap(const uint8_t *data, size_t len);
static void feedSequence(const String &s);
static void ansiReset();
static void ansiFinishStandalone();
static bool handleAnsiByte(int c);
static void startAnsiSequence();
static bool handleChar(int c);
static void sendText(const String &s);

// --- Persistent settings (NVS via Preferences) ---
static String sanitizeLayout(String s) {
  s.trim();
  s.toLowerCase();
  LayoutId id = layoutIdFromName(s);
  return String(layoutName(id));
}

static void settingsResetDefaults() {
  settings.layout = "us";
  currentLayout = LAYOUT_US;
  settings.bleName = "ESP32-Digit-KBD";
  settings.randmac = "off";
  settings.escTimeoutMs = (uint16_t)ANSI_TIMEOUT_DEFAULT_MS;
  settings.vid = 0x05AC;
  settings.pid = 0x820A;
  settings.version = 0x0210;
  ansiTimeoutMs = ANSI_TIMEOUT_DEFAULT_MS;
  for (int i = 0; i < SEQUENCE_COUNT; i++) {
    settings.seq[i] = "";
  }
  for (int i = 0; i < REMOTE_MAP_COUNT; i++) {
    settings.map[i] = RemoteMap();
    settings.map[i].name = "";
    settings.map[i].type = RM_EMPTY;
    settings.map[i].usage = 0;
    settings.map[i].vendorLen = 0;
    memset(settings.map[i].vendor, 0, sizeof(settings.map[i].vendor));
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

static bool parseHexU16(const String &s, uint16_t &out) {
  String t = s;
  t.trim();
  if (t.startsWith("0x") || t.startsWith("0X")) t = t.substring(2);
  if (t.length() == 0 || t.length() > 4) return false;
  uint32_t v = 0;
  for (size_t i = 0; i < t.length(); i++) {
    int n = hexNibble(t[i]);
    if (n < 0) return false;
    v = (v << 4) | (uint32_t)n;
  }
  out = (uint16_t)v;
  return true;
}

static bool parseHexBytes(const String &s, uint8_t *out, size_t cap, size_t &len) {
  String clean;
  clean.reserve(s.length());
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == ' ' || c == '\t' || c == ',' || c == ':') continue;
    clean += c;
  }
  if (clean.length() == 0 || (clean.length() % 2) != 0) return false;
  size_t n = clean.length() / 2;
  if (n > cap) return false;
  for (size_t i = 0; i < n; i++) {
    int h = hexNibble(clean[i * 2]);
    int l = hexNibble(clean[i * 2 + 1]);
    if (h < 0 || l < 0) return false;
    out[i] = (uint8_t)((h << 4) | l);
  }
  len = n;
  return true;
}

static String encodeRemoteMap(const RemoteMap &m) {
  String s = m.name;
  s += "|";
  if (m.type == RM_KEY) {
    s += "K ";
    s += String((uint32_t)m.usage, HEX);
  } else if (m.type == RM_CONSUMER) {
    s += "C ";
    s += String((uint32_t)m.usage, HEX);
  } else if (m.type == RM_VENDOR) {
    s += "V ";
    for (uint8_t i = 0; i < m.vendorLen; i++) {
      if (m.vendor[i] < 0x10) s += "0";
      s += String((unsigned int)m.vendor[i], HEX);
    }
  } else {
    s += "-";
  }
  return s;
}

static bool decodeRemoteMap(const String &encoded, RemoteMap &m) {
  int bar = encoded.indexOf('|');
  if (bar < 0) return false;
  m.name = encoded.substring(0, bar);
  m.name.toUpperCase();
  String body = encoded.substring(bar + 1);
  body.trim();
  m.type = RM_EMPTY;
  m.usage = 0;
  m.vendorLen = 0;
  memset(m.vendor, 0, sizeof(m.vendor));

  if (body == "-") return true;
  if (body.startsWith("K ")) {
    if (!parseHexU16(body.substring(2), m.usage) || m.usage > 0xFF) return false;
    m.type = RM_KEY;
    return true;
  }
  if (body.startsWith("C ")) {
    if (!parseHexU16(body.substring(2), m.usage)) return false;
    m.type = RM_CONSUMER;
    return true;
  }
  if (body.startsWith("V ")) {
    size_t len = 0;
    if (!parseHexBytes(body.substring(2), m.vendor, sizeof(m.vendor), len)) return false;
    m.vendorLen = (uint8_t)len;
    m.type = RM_VENDOR;
    return true;
  }
  return false;
}

static RemoteMap *findRemoteMap(const String &name) {
  String t = name;
  t.toUpperCase();
  for (int i = 0; i < REMOTE_MAP_COUNT; i++) {
    if (settings.map[i].type != RM_EMPTY && settings.map[i].name == t) {
      return &settings.map[i];
    }
  }
  return NULL;
}

static void settingsLoad() {
  settingsResetDefaults();
  if (!prefs.begin("serial2ble", false)) {
    Serial.println("[CFG] NVS open failed; using defaults");
    return;
  }

  settings.layout = sanitizeLayout(prefs.getString("layout", "us"));
  currentLayout = layoutIdFromName(settings.layout);
  settings.bleName = sanitizeName(prefs.getString("name", "ESP32-Digit-KBD"));
  settings.randmac = sanitizeRandmac(prefs.getString("randmac", "off"));
  uint16_t savedEsc = prefs.getUShort("escms", (uint16_t)ANSI_TIMEOUT_DEFAULT_MS);
  if (savedEsc < ANSI_TIMEOUT_MIN_MS || savedEsc > ANSI_TIMEOUT_MAX_MS) {
    savedEsc = (uint16_t)ANSI_TIMEOUT_DEFAULT_MS;
  }
  settings.escTimeoutMs = savedEsc;
  ansiTimeoutMs = savedEsc;
  settings.vid = prefs.getUShort("vid", settings.vid);
  settings.pid = prefs.getUShort("pid", settings.pid);
  settings.version = prefs.getUShort("ver", settings.version);
  for (int i = 0; i < REMOTE_MAP_COUNT; i++) {
    String key = String("map") + String(i);
    String encoded = prefs.getString(key.c_str(), "");
    if (encoded.length() > 0) decodeRemoteMap(encoded, settings.map[i]);
  }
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
  prefs.putUShort("vid", settings.vid);
  prefs.putUShort("pid", settings.pid);
  prefs.putUShort("ver", settings.version);
  for (int i = 0; i < REMOTE_MAP_COUNT; i++) {
    String key = String("map") + String(i);
    if (settings.map[i].type == RM_EMPTY) prefs.putString(key.c_str(), "");
    else prefs.putString(key.c_str(), encodeRemoteMap(settings.map[i]));
  }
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
  Serial.print("  VID/PID/version: ");
  Serial.print(settings.vid, HEX); Serial.print("/");
  Serial.print(settings.pid, HEX); Serial.print("/");
  Serial.println(settings.version, HEX);
  printBleAddressInfo();
  for (int i = 0; i < REMOTE_MAP_COUNT; i++) {
    if (settings.map[i].type == RM_EMPTY) continue;
    Serial.print("  map "); Serial.print(settings.map[i].name); Serial.print(": ");
    Serial.println(encodeRemoteMap(settings.map[i]).substring(settings.map[i].name.length() + 1));
  }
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
  bleKeyboard.release(key);
  bleKeyboard.release(KEY_LEFT_SHIFT);
}

static bool modIsHeld(uint8_t key) {
  return key >= KEY_LEFT_CTRL && key <= KEY_RIGHT_GUI;
}

static void modPress(uint8_t key) {
  if (!modIsHeld(key)) return;
  bleKeyboard.press(key);
  Serial.print("[MOD +"); Serial.print(key, HEX); Serial.print("] ");
}

static void modRelease(uint8_t key) {
  if (!modIsHeld(key)) return;
  bleKeyboard.release(key);
  Serial.print("[MOD -"); Serial.print(key, HEX); Serial.print("] ");
}

static void modReleaseAll() {
  bleKeyboard.releaseAll();
  Serial.print("[MOD ALL UP] ");
}

static void tapKey(uint8_t key) {
  bleKeyboard.press(key);
  delay(5);
  bleKeyboard.release(key);
}

static void tapRawUsage(uint8_t usage) {
  if (usage == 0) return;
  bleKeyboard.rawPress(usage);
  delay(5);
  bleKeyboard.rawRelease(usage);
}

static void sendKey(uint8_t key) {
  tapKey(key);
}


static void sendRawKeyTap(uint8_t usage) {
  if (usage == 0) {
    Serial.println("[HID key] usage 0 ignored");
    return;
  }
  Serial.print("[HID key 0x"); Serial.print(usage, HEX); Serial.println("]");
  bleKeyboard.rawPress(usage);
  delay(5);
  bleKeyboard.rawRelease(usage);
}

static void sendConsumerTap(uint16_t usage) {
  Serial.print("[HID consumer 0x"); Serial.print(usage, HEX); Serial.println("]");
  bleKeyboard.sendConsumerUsage(usage);
  delay(5);
  bleKeyboard.releaseConsumerUsage();
}

static void sendVendorTap(const uint8_t *data, size_t len) {
  Serial.print("[HID vendor "); Serial.print(len); Serial.println(" bytes]");
  bleKeyboard.sendVendorReport(data, len);
  delay(5);
  bleKeyboard.releaseVendorReport();
}

static void sendRemoteMap(const RemoteMap &m) {
  if (m.type == RM_KEY) sendRawKeyTap((uint8_t)m.usage);
  else if (m.type == RM_CONSUMER) sendConsumerTap(m.usage);
  else if (m.type == RM_VENDOR) sendVendorTap(m.vendor, m.vendorLen);
}

// Send an exact HID keyboard usage. BleKeyboard::press() treats values >= 136
// as raw HID usages (k - 136), so add that offset to the usage ID.
static void sendMappedKey(uint8_t hid, uint8_t mods) {
  if (mods & MOD_SHIFT) bleKeyboard.press(KEY_LEFT_SHIFT);
  if (mods & MOD_ALTGR) bleKeyboard.press(KEY_RIGHT_ALT);
  uint8_t key = (uint8_t)(hid + 136);
  bleKeyboard.press(key);
  delay(5);
  bleKeyboard.release(key);
  if (mods & MOD_ALTGR) bleKeyboard.release(KEY_RIGHT_ALT);
  if (mods & MOD_SHIFT) bleKeyboard.release(KEY_LEFT_SHIFT);
  Serial.print("[HID ");
  Serial.print(hid, HEX);
  if (mods) {
    Serial.print("+");
    if (mods & MOD_SHIFT) Serial.print("S");
    if (mods & MOD_ALTGR) Serial.print("A");
  }
  Serial.print("] ");
}

static bool handleChar(int c) {
  if (c < 0) return false;

  // Control chars are layout-independent.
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

  uint8_t hid = 0;
  uint8_t mods = 0;
  if (c < 128) {
    if (currentLayout == LAYOUT_RAW) {
      // Raw mode: the byte IS the HID usage ID (e.g. \x04 -> HID 'a').
      hid = (uint8_t)c;
    } else {
      uint16_t encoded = layoutTables[currentLayout][c];
      if (encoded == 0) return false;
      hid = (uint8_t)(encoded & 0xFF);
      mods = (uint8_t)(encoded >> 8);
    }
  } else if (!mapExtendedCodepoint(c, hid, mods)) {
    return false;
  }

  sendMappedKey(hid, mods);
  return true;
}

static void sendText(const String &s) {
  uint8_t need = 0;
  uint32_t cp = 0;
  for (size_t i = 0; i < s.length(); i++) {
    int c = (unsigned char)s[i];
    if (need > 0) {
      if ((c & 0xC0) == 0x80) {
        cp = (cp << 6) | (uint32_t)(c & 0x3F);
        need--;
        if (need == 0) {
          handleChar((int)cp);
          cp = 0;
        }
        continue;
      }
      need = 0;
      cp = 0;
    }
    if (c >= 0xC2 && c <= 0xDF) { need = 1; cp = (uint32_t)(c & 0x1F); }
    else if (c >= 0xE0 && c <= 0xEF) { need = 2; cp = (uint32_t)(c & 0x0F); }
    else if (c >= 0xF0 && c <= 0xF4) { need = 3; cp = (uint32_t)(c & 0x07); }
    else handleChar(c);
  }
}

// --- Backslash escape state machine ---
// "\" starts a sequence:
//   "\\"        -> send backslash
//   "\ "        -> token mode: process tokens immediately on space/tab, EOL flushes last token
//   "\xNN"      -> wait for 2 hex chars, send resulting byte as a char
//   "\kHH"      -> wait for 2 hex chars, send raw keyboard HID usage
//   "\cHHHH"    -> wait for 4 hex chars, send consumer HID usage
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
  ESC_COMPACT_HID,           // "\kHH" or "\cHHHH"
  ESC_CONFIG_LINE            // "\# <command>" until end of line
};

static EscapeState escState = ESC_NONE;
static String escBuffer = "";      // used for token mode
static String escHex = "";         // used for hex mode
static String cfgBuffer = "";      // used for config line mode
static bool pendingSleep = false;  // "sleep"/"wait" expects next token as milliseconds
static uint8_t pendingHidType = 0; // 1=keyboard usage, 2=consumer usage, 3=vendor bytes
static uint8_t escCompactHidType = 0; // 1=keyboard, 2=consumer
static uint8_t escCompactHidLen = 0;  // expected hex chars (2 or 4)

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

  // Generic HID input: \ KEY 3A, \ CONSUMER 0030, \ VENDOR 010203
  if (pendingHidType == 1) {
    pendingHidType = 0;
    uint16_t usage = 0;
    if (parseHexU16(t, usage) && usage <= 0xFF) sendRawKeyTap((uint8_t)usage);
    else Serial.println("[HID key invalid usage]");
    return;
  }
  if (pendingHidType == 2) {
    pendingHidType = 0;
    uint16_t usage = 0;
    if (parseHexU16(t, usage)) sendConsumerTap(usage);
    else Serial.println("[HID consumer invalid usage]");
    return;
  }
  if (pendingHidType == 3) {
    pendingHidType = 0;
    uint8_t bytes[REMOTE_MAP_VENDOR_MAX];
    size_t len = 0;
    if (parseHexBytes(t, bytes, sizeof(bytes), len)) sendVendorTap(bytes, len);
    else Serial.println("[HID vendor invalid hex]");
    return;
  }

  if (t == "KEY" || t == "K") {
    pendingHidType = 1;
    Serial.print("[HID key expects usage] ");
    return;
  }
  if (t == "CONSUMER" || t == "CONS" || t == "C") {
    pendingHidType = 2;
    Serial.print("[HID consumer expects usage] ");
    return;
  }
  if (t == "VENDOR" || t == "VEND" || t == "V") {
    pendingHidType = 3;
    Serial.print("[HID vendor expects hex bytes] ");
    return;
  }

  // Modifier hold/release: CTRLDOWN/CTRLUP, SHIFT_DOWN, ALTUP, GUI_DOWN, SUPERUP, etc.
  {
    String modBase = t;
    bool isDown = false;
    bool isUp = false;
    if (modBase.endsWith("_DOWN")) { modBase = modBase.substring(0, modBase.length() - 5); isDown = true; }
    else if (modBase.endsWith("DOWN")) { modBase = modBase.substring(0, modBase.length() - 4); isDown = true; }
    else if (modBase.endsWith("_UP")) { modBase = modBase.substring(0, modBase.length() - 3); isUp = true; }
    else if (modBase.endsWith("UP")) { modBase = modBase.substring(0, modBase.length() - 2); isUp = true; }
    if (isDown || isUp) {
      uint8_t modKey = 0;
      if (modBase == "CTRL" || modBase == "LCTRL" || modBase == "LEFTCTRL" || modBase == "LEFT_CTRL") modKey = KEY_LEFT_CTRL;
      else if (modBase == "SHIFT" || modBase == "LSHIFT" || modBase == "LEFTSHIFT" || modBase == "LEFT_SHIFT") modKey = KEY_LEFT_SHIFT;
      else if (modBase == "ALT" || modBase == "LALT" || modBase == "LEFTALT" || modBase == "LEFT_ALT") modKey = KEY_LEFT_ALT;
      else if (modBase == "GUI" || modBase == "LGUI" || modBase == "WIN" || modBase == "LWIN" || modBase == "SUPER" || modBase == "LSUPER" || modBase == "META" || modBase == "LMETA") modKey = KEY_LEFT_GUI;
      else if (modBase == "RCTRL" || modBase == "RIGHTCTRL" || modBase == "RIGHT_CTRL") modKey = KEY_RIGHT_CTRL;
      else if (modBase == "RSHIFT" || modBase == "RIGHTSHIFT" || modBase == "RIGHT_SHIFT") modKey = KEY_RIGHT_SHIFT;
      else if (modBase == "RALT" || modBase == "RIGHTALT" || modBase == "RIGHT_ALT" || modBase == "ALTGR") modKey = KEY_RIGHT_ALT;
      else if (modBase == "RGUI" || modBase == "RWIN" || modBase == "RSUPER" || modBase == "RMETA" || modBase == "RIGHTGUI" || modBase == "RIGHT_GUI") modKey = KEY_RIGHT_GUI;
      if (modKey != 0) {
        if (isDown) modPress(modKey);
        else modRelease(modKey);
        return;
      }
      // not a modifier name; fall through (e.g. PGUP ends with UP but we handle it below)
    }
  }
  if (t == "ALLUP" || t == "ALL_UP" || t == "RELEASEALL" || t == "RELEASE_ALL" || t == "MODSUP" || t == "MODS_UP") {
    modReleaseAll();
    return;
  }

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
  if (t == "INS" || t == "INSERT") { sendKey(KEY_INSERT); return; }
  if (t == "HOME") { sendKey(KEY_HOME); return; }
  if (t == "END") { sendKey(KEY_END); return; }
  if (t == "PGUP" || t == "PAGEUP" || t == "PAGE_UP") { sendKey(KEY_PAGE_UP); return; }
  if (t == "PGDN" || t == "PGDOWN" || t == "PAGEDOWN" || t == "PAGE_DOWN") { sendKey(KEY_PAGE_DOWN); return; }
  if (t == "UP") { sendKey(KEY_UP_ARROW); return; }
  if (t == "DOWN") { sendKey(KEY_DOWN_ARROW); return; }
  if (t == "LEFT") { sendKey(KEY_LEFT_ARROW); return; }
  if (t == "RIGHT") { sendKey(KEY_RIGHT_ARROW); return; }
  if (t == "CAPS" || t == "CAPSLOCK" || t == "CAPS_LOCK") { sendKey(KEY_CAPS_LOCK); return; }
  if (t == "PSCR" || t == "PRTSC" || t == "PRINTSCREEN" || t == "PRINT_SCREEN") { sendKey(KEY_PRTSC); return; }

  // Keypad / gray keys (friendly names)
  if (t == "KP0" || t == "GR0" || t == "NUM0" || t == "KP_0") { sendKey(KEY_NUM_0); return; }
  if (t == "KP1" || t == "GR1" || t == "NUM1" || t == "KP_1") { sendKey(KEY_NUM_1); return; }
  if (t == "KP2" || t == "GR2" || t == "NUM2" || t == "KP_2") { sendKey(KEY_NUM_2); return; }
  if (t == "KP3" || t == "GR3" || t == "NUM3" || t == "KP_3") { sendKey(KEY_NUM_3); return; }
  if (t == "KP4" || t == "GR4" || t == "NUM4" || t == "KP_4") { sendKey(KEY_NUM_4); return; }
  if (t == "KP5" || t == "GR5" || t == "NUM5" || t == "KP_5") { sendKey(KEY_NUM_5); return; }
  if (t == "KP6" || t == "GR6" || t == "NUM6" || t == "KP_6") { sendKey(KEY_NUM_6); return; }
  if (t == "KP7" || t == "GR7" || t == "NUM7" || t == "KP_7") { sendKey(KEY_NUM_7); return; }
  if (t == "KP8" || t == "GR8" || t == "NUM8" || t == "KP_8") { sendKey(KEY_NUM_8); return; }
  if (t == "KP9" || t == "GR9" || t == "NUM9" || t == "KP_9") { sendKey(KEY_NUM_9); return; }
  if (t == "KPENTER" || t == "KP_ENTER" || t == "GRENT" || t == "GREENTER" || t == "NUMENTER") { sendKey(KEY_NUM_ENTER); return; }
  if (t == "KPPLUS" || t == "KP_PLUS" || t == "GRPLUS" || t == "KPADD" || t == "NUMPLUS") { sendKey(KEY_NUM_PLUS); return; }
  if (t == "KPMINUS" || t == "KP_MINUS" || t == "GRMINUS" || t == "KPSUB" || t == "NUMMINUS") { sendKey(KEY_NUM_MINUS); return; }
  if (t == "KPSTAR" || t == "KP_ASTERISK" || t == "KPASTERISK" || t == "KPMUL" || t == "KPMULT" || t == "GRSTAR" || t == "NUMSTAR") { sendKey(KEY_NUM_ASTERISK); return; }
  if (t == "KPSLASH" || t == "KP_SLASH" || t == "KPDIV" || t == "KPDIVIDE" || t == "GRSLASH" || t == "NUMSLASH") { sendKey(KEY_NUM_SLASH); return; }
  if (t == "KPDOT" || t == "KP_DOT" || t == "KPPERIOD" || t == "KP_PERIOD" || t == "KPDECIMAL" || t == "KP_DECIMAL" || t == "GRDOT" || t == "NUMDOT") { sendKey(KEY_NUM_PERIOD); return; }
  if (t == "NUMLOCK" || t == "NUM_LOCK") { tapRawUsage(0x53); return; }
  if (t == "KPEQUAL" || t == "KP_EQUAL") { tapRawUsage(0x67); return; }
  if (t == "KPCOMMA" || t == "KP_COMMA") { tapRawUsage(0x85); return; }

  // Consumer / multimedia / AC / brightness / power tokens
  {
    uint16_t cu = 0;
    if (t == "POWER") cu = 0x0030;
    else if (t == "STANDBY" || t == "SLEEP_MODE") cu = 0x0032; // "SLEEP" is reserved for wait/delay
    else if (t == "MENU") cu = 0x0040;
    else if (t == "PLAY") cu = 0x00B0;
    else if (t == "PAUSE_MEDIA" || t == "MEDIA_PAUSE") cu = 0x00B1;
    else if (t == "RECORD") cu = 0x00B2;
    else if (t == "FASTFORWARD" || t == "FF" || t == "FAST_FORWARD") cu = 0x00B3;
    else if (t == "REWIND" || t == "RW" || t == "REVERSE") cu = 0x00B4;
    else if (t == "NEXT" || t == "NEXTTRACK" || t == "NEXT_TRACK" || t == "SCAN_NEXT" || t == "SCANNEXT") cu = 0x00B5;
    else if (t == "PREV" || t == "PREVIOUS" || t == "PREVTRACK" || t == "PREV_TRACK" || t == "PREVIOUSTRACK" || t == "PREVIOUS_TRACK" || t == "SCAN_PREV" || t == "SCANPREV") cu = 0x00B6;
    else if (t == "STOP" || t == "MEDIA_STOP") cu = 0x00B7;
    else if (t == "EJECT") cu = 0x00B8;
    else if (t == "SHUFFLE" || t == "RANDOM" || t == "RANDOMPLAY" || t == "RANDOM_PLAY") cu = 0x00B9;
    else if (t == "REPEAT") cu = 0x00BC;
    else if (t == "STOP_EJECT" || t == "STOPEJECT") cu = 0x00CC;
    else if (t == "PLAYPAUSE" || t == "PLAY_PAUSE" || t == "PAUSE" || t == "PLAY_PAUSE_TOGGLE") cu = 0x00CD;
    else if (t == "MUTE") cu = 0x00E2;
    else if (t == "BASSBOOST" || t == "BASS_BOOST") cu = 0x00E5;
    else if (t == "LOUDNESS") cu = 0x00E7;
    else if (t == "VOLUP" || t == "VOLUMEUP" || t == "VOLUME_UP" || t == "VOL_UP") cu = 0x00E9;
    else if (t == "VOLDOWN" || t == "VOLUMEDOWN" || t == "VOLUME_DOWN" || t == "VOL_DOWN") cu = 0x00EA;
    else if (t == "BASSUP" || t == "BASS_UP") cu = 0x0152;
    else if (t == "BASSDOWN" || t == "BASS_DOWN") cu = 0x0153;
    else if (t == "TREBLEUP" || t == "TREBLE_UP") cu = 0x0154;
    else if (t == "TREBLEDOWN" || t == "TREBLE_DOWN") cu = 0x0155;
    else if (t == "MEDIASELECT" || t == "MEDIA_SELECT" || t == "CONSUMER_CONTROL_CONFIG" || t == "MEDIA_CONFIG") cu = 0x0183;
    else if (t == "MAIL" || t == "EMAIL" || t == "EMAIL_READER") cu = 0x018A;
    else if (t == "CALC" || t == "CALCULATOR") cu = 0x0192;
    else if (t == "MYCOMPUTER" || t == "EXPLORER" || t == "FILEMANAGER" || t == "LOCAL_BROWSER") cu = 0x0194;
    else if (t == "BROWSER" || t == "WWW" || t == "WWW_HOME") cu = 0x0223; // AC Home
    else if (t == "AC_SEARCH" || t == "SEARCH") cu = 0x0221;
    else if (t == "AC_HOME") cu = 0x0223;
    else if (t == "AC_BACK" || t == "BROWSER_BACK") cu = 0x0224;
    else if (t == "AC_FORWARD" || t == "BROWSER_FORWARD") cu = 0x0225;
    else if (t == "AC_STOP" || t == "BROWSER_STOP") cu = 0x0226;
    else if (t == "AC_REFRESH" || t == "REFRESH" || t == "BROWSER_REFRESH") cu = 0x0227;
    else if (t == "AC_BOOKMARKS" || t == "BOOKMARKS" || t == "FAVORITES") cu = 0x022A;
    else if (t == "BRIGHTNESSUP" || t == "BRIGHTNESS_UP" || t == "BRIGHT_UP" || t == "BRIUP") cu = 0x006F;
    else if (t == "BRIGHTNESSDOWN" || t == "BRIGHTNESS_DOWN" || t == "BRIGHT_DOWN" || t == "BRIDOWN") cu = 0x0070;

    if (cu != 0) { sendConsumerTap(cu); return; }
  }

  // Function keys F1..F24 (use token mode: \ F1 ... \ F24)
  if (t.length() > 1 && t.charAt(0) == 'F') {
    int fn = t.substring(1).toInt();
    uint8_t key = functionKeyCode(fn);
    if (key != 0) {
      sendKey(key);
      return;
    }
  }

  // User-defined remote map (e.g. \ POWER after \#map POWER CONSUMER 0030)
  RemoteMap *m = findRemoteMap(t);
  if (m != NULL) {
    sendRemoteMap(*m);
    return;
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

  // Fallback: send token chars as text (UTF-8 aware).
  sendText(token);
}

static void processEscapedToken(const String &token) {
  if (token.length() == 0) return;

  if (pendingHidType != 0) {
    processEscapedTokenOnce(token);
    return;
  }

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
  if (pendingHidType != 0) {
    pendingHidType = 0;
    Serial.print("[HID missing value] ");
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
  pendingHidType = 0;
  escCompactHidType = 0;
  escCompactHidLen = 0;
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
    escCompactHidType = 0;
    escCompactHidLen = 0;
  }
  resetUtf8Decoder();
  pendingSleep = false;
  pendingHidType = 0;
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
  // Decode UTF-8 (and pass through Latin-1 bytes) for normal character input.
  if (c >= 0x80 && !ansiActive && escState != ESC_HEX && escState != ESC_COMPACT_HID && escState != ESC_CONFIG_LINE) {
    if (utf8Need > 0) {
      if ((c & 0xC0) == 0x80) {
        utf8Cp = (utf8Cp << 6) | (uint32_t)(c & 0x3F);
        utf8Need--;
        if (utf8Need == 0) {
          int cp = (int)utf8Cp;
          utf8Cp = 0;
          return handleDecodedCharWithEscapes(cp);
        }
        return true; // still collecting
      }
      // Bad continuation: drop the pending UTF-8 and continue with this byte.
      resetUtf8Decoder();
    }
    if (c >= 0xC2 && c <= 0xDF) { utf8Need = 1; utf8Cp = (uint32_t)(c & 0x1F); return true; }
    if (c >= 0xE0 && c <= 0xEF) { utf8Need = 2; utf8Cp = (uint32_t)(c & 0x0F); return true; }
    if (c >= 0xF0 && c <= 0xF4) { utf8Need = 3; utf8Cp = (uint32_t)(c & 0x07); return true; }
    // Latin-1 single-byte (or C1 control) - treat as codepoint directly.
    return handleDecodedCharWithEscapes(c);
  }

  if (utf8Need > 0) resetUtf8Decoder();
  return handleDecodedCharWithEscapes(c);
}

static bool handleDecodedCharWithEscapes(int c) {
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
        pendingSleep = false;
        pendingHidType = 0;
        Serial.print("[ESC token mode]");
        return true;
      }
      if (c == '#') {
        escState = ESC_CONFIG_LINE;
        cfgBuffer = "";
        pendingSleep = false;
        pendingHidType = 0;
        Serial.print("[CFG mode] ");
        return true;
      }
      if (c == 'x' || c == 'X') {
        escState = ESC_HEX;
        escHex = "";
        Serial.print("[ESC hex]");
        return true;
      }
      if (c == 'k' || c == 'K') {
        escState = ESC_COMPACT_HID;
        escCompactHidType = 1;
        escCompactHidLen = 2;
        escHex = "";
        Serial.print("[ESC key]");
        return true;
      }
      if (c == 'c' || c == 'C') {
        escState = ESC_COMPACT_HID;
        escCompactHidType = 2;
        escCompactHidLen = 4;
        escHex = "";
        Serial.print("[ESC consumer]");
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

    case ESC_COMPACT_HID: {
      int n = hexNibble(c);
      if (n < 0) {
        Serial.print("[ESC HID invalid] ");
        escState = ESC_NONE;
        escHex = "";
        escCompactHidType = 0;
        escCompactHidLen = 0;
        return handleChar(c);
      }
      escHex += (char)c;
      if ((uint8_t)escHex.length() >= escCompactHidLen) {
        uint16_t value = 0;
        bool ok = parseHexU16(escHex, value);
        uint8_t type = escCompactHidType;
        escState = ESC_NONE;
        escHex = "";
        escCompactHidType = 0;
        escCompactHidLen = 0;
        if (!ok) {
          Serial.print("[ESC HID invalid] ");
          return handleChar(c);
        }
        if (type == 1) {
          sendRawKeyTap((uint8_t)value);
        } else if (type == 2) {
          sendConsumerTap(value);
        }
        return true;
      }
      return true;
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
  resetUtf8Decoder();
  pendingSleep = false;
  pendingHidType = 0;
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
    Serial.println("  layout <name>        us | uk | de | fr | raw (applies immediately)");
    Serial.println("  name <text>          Set BLE device name (max 15 chars, applies after reboot)");
    Serial.println("  randmac <mode>       off | random | rpa (alias: mac; applies after reboot)");
    Serial.println("  esctimeout <ms>      ESC sequence timeout 2..1024 ms (alias: escms; immediate)");
    Serial.println("  vid|pid|version <hex> BLE HID identity (applies after reboot)");
    Serial.println("  map <name> KEY <hex>       Map token to keyboard usage (e.g. 3A)");
    Serial.println("  map <name> CONSUMER <hex>  Map token to consumer usage (e.g. 0030)");
    Serial.println("  map <name> VENDOR <hex>    Map token to vendor bytes (e.g. 0102FF)");
    Serial.println("  unmap <name>         Remove a named mapping");
    Serial.println("  seq <1-10> <text>    Store sequence (max 120 chars; empty erases slot)");
    Serial.println("  play <1-10>          Play stored sequence");
    Serial.println("  erase <1-10>         Erase one sequence slot");
    Serial.println("  clear                Reset all settings to defaults");
    Serial.println("  reboot               Reboot to apply BLE name/MAC changes");
    Serial.println("Key tokens: \\ ENTER \\ ESC \\ F1 .. \\ F24 \\ BKSP*5 \\ sleep 100");
    Serial.println("Generic HID tokens: \\ KEY 3A \\ CONSUMER 0030 \\ VENDOR 0102FF \\ <mapped-name>");
    Serial.println("Also parsed directly: ANSI ESC sequences (F1-F24, arrows, Home/End, Del, PgUp/PgDn)");
    return;
  }

  if (cmd == "show") {
    printSettings();
    return;
  }

  if (cmd == "layout") {
    if (rest.length() == 0) {
      Serial.print("[CFG] layout is '"); Serial.print(settings.layout);
      Serial.println("' (us|uk|de|fr|raw)");
      return;
    }
    settings.layout = sanitizeLayout(rest);
    currentLayout = layoutIdFromName(settings.layout);
    settingsSave();
    Serial.print("[CFG] layout set to '"); Serial.print(settings.layout);
    Serial.println("' (applies immediately)");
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

  if (cmd == "vid" || cmd == "pid" || cmd == "version" || cmd == "ver") {
    if (rest.length() == 0) {
      Serial.print("[CFG] identity "); Serial.print(cmd); Serial.print(" = ");
      uint16_t value = (cmd == "vid") ? settings.vid : (cmd == "pid") ? settings.pid : settings.version;
      Serial.println(value, HEX);
      return;
    }
    uint16_t value = 0;
    if (!parseHexU16(rest, value)) {
      Serial.println("[CFG] expected 1..4 hex digits (optional 0x prefix)");
      return;
    }
    if (cmd == "vid") settings.vid = value;
    else if (cmd == "pid") settings.pid = value;
    else settings.version = value;
    settingsSave();
    Serial.print("[CFG] "); Serial.print(cmd); Serial.print(" set to ");
    Serial.print(value, HEX); Serial.println(" (applies after reboot)");
    return;
  }

  if (cmd == "map") {
    String nameStr, typeStr, valueStr, rest2;
    splitFirstToken(rest, nameStr, rest2);
    splitFirstToken(rest2, typeStr, valueStr);
    nameStr.trim();
    typeStr.toLowerCase();
    if (nameStr.length() == 0 || nameStr.length() > REMOTE_MAP_NAME_MAX || valueStr.length() == 0) {
      Serial.print("[CFG] usage: map <name> KEY|CONSUMER|VENDOR <hex>");
      return;
    }
    nameStr.toUpperCase();

    RemoteMap m;
    m.name = nameStr;
    m.type = RM_EMPTY;
    m.usage = 0;
    m.vendorLen = 0;
    memset(m.vendor, 0, sizeof(m.vendor));

    if (typeStr == "key" || typeStr == "k") {
      uint16_t usage = 0;
      if (!parseHexU16(valueStr, usage) || usage > 0xFF) {
        Serial.println("[CFG] KEY usage must be 00..FF");
        return;
      }
      m.type = RM_KEY;
      m.usage = usage;
    } else if (typeStr == "consumer" || typeStr == "cons" || typeStr == "c") {
      uint16_t usage = 0;
      if (!parseHexU16(valueStr, usage)) {
        Serial.println("[CFG] CONSUMER usage must be 0000..FFFF");
        return;
      }
      m.type = RM_CONSUMER;
      m.usage = usage;
    } else if (typeStr == "vendor" || typeStr == "vend" || typeStr == "v") {
      size_t len = 0;
      if (!parseHexBytes(valueStr, m.vendor, sizeof(m.vendor), len)) {
        Serial.println("[CFG] VENDOR expects even-length hex, max 16 bytes");
        return;
      }
      m.vendorLen = (uint8_t)len;
      m.type = RM_VENDOR;
    } else {
      Serial.println("[CFG] usage: map <name> KEY|CONSUMER|VENDOR <hex>");
      return;
    }

    int idx = -1;
    for (int i = 0; i < REMOTE_MAP_COUNT; i++) {
      if (settings.map[i].name == nameStr) { idx = i; break; }
    }
    if (idx < 0) {
      for (int i = 0; i < REMOTE_MAP_COUNT; i++) {
        if (settings.map[i].type == RM_EMPTY) { idx = i; break; }
      }
    }
    if (idx < 0) {
      Serial.print("[CFG] map table full ("); Serial.print(REMOTE_MAP_COUNT);
      Serial.println(" entries)");
      return;
    }
    settings.map[idx] = m;
    settingsSave();
    Serial.print("[CFG] mapped "); Serial.print(nameStr); Serial.print(" -> ");
    Serial.println(encodeRemoteMap(m).substring(nameStr.length() + 1));
    return;
  }

  if (cmd == "unmap") {
    RemoteMap *m = findRemoteMap(rest);
    if (m == NULL) {
      Serial.print("[CFG] no map named '"); Serial.print(rest); Serial.println("'");
      return;
    }
    String removed = m->name;
    *m = RemoteMap();
    m->name = "";
    m->type = RM_EMPTY;
    settingsSave();
    Serial.print("[CFG] unmapped "); Serial.println(removed);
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
  pinMode(LED_PIN, OUTPUT); // Onboard LED on ESP32-S3 Super Mini
  digitalWrite(LED_PIN, LED_OFF_LEVEL);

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

  initLayoutTables();
  settingsLoad();
  Serial.print("[CFG] loaded layout='"); Serial.print(settings.layout);
  Serial.print("' name='"); Serial.print(settings.bleName);
  Serial.print("' randmac='"); Serial.print(settings.randmac);
  Serial.print("' ESC timeout="); Serial.print(settings.escTimeoutMs);
  Serial.print("ms VID/PID/ver="); Serial.print(settings.vid, HEX);
  Serial.print("/"); Serial.print(settings.pid, HEX);
  Serial.print("/"); Serial.println(settings.version, HEX);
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

  bleKeyboard.set_vendor_id(settings.vid);
  bleKeyboard.set_product_id(settings.pid);
  bleKeyboard.set_version(settings.version);
  bleKeyboard.setName(settings.bleName.c_str());
  bleKeyboard.begin();  // calls BLEDevice::init again, which is a no-op when initialized
  Serial.println("BLE keyboard started.");
  printBleAddressInfo();
  Serial.println("Ready: chars + escapes. CR/LF=Enter, TAB(0x09)=Tab, BS(0x08)/DEL(0x7F)=Backspace.");
  Serial.println("Config: send \\#help then Enter for settings/sequences.");
  Serial.flush();
}

void loop() {
  bool connected = bleKeyboard.isConnected();

  if (connected) {
    // Connected: keep the LED off.
    ledState = false;
    digitalWrite(LED_PIN, LED_OFF_LEVEL);
  } else if (millis() - lastBlink >= LED_BLINK_MS) {
    // Waiting for connection: toggle every 0.5s.
    lastBlink = millis();
    ledState = !ledState;
    digitalWrite(LED_PIN, ledState ? LED_ON_LEVEL : LED_OFF_LEVEL);
  }

  // Status line: every 1s while waiting, at most every 60s once connected.
  // Also print immediately when the connection state changes.
  unsigned long statusInterval = connected ? STATUS_CONNECTED_MS : STATUS_WAITING_MS;
  if (connected != lastStatusConnected || (millis() - lastBeat) >= statusInterval) {
    lastBeat = millis();
    lastStatusConnected = connected;
    Serial.print("Alive | BLE: ");
    Serial.println(connected ? "CONNECTED" : "WAITING");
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
