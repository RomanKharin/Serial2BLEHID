#ifndef SERIAL2BLE_REMOTE_MAP_H
#define SERIAL2BLE_REMOTE_MAP_H

#include <Arduino.h>

static const int REMOTE_MAP_COUNT = 32;
static const int REMOTE_MAP_NAME_MAX = 12;
static const int REMOTE_MAP_VENDOR_MAX = 16;

enum RemoteMapType : uint8_t {
  RM_EMPTY = 0,
  RM_KEY = 1,
  RM_CONSUMER = 2,
  RM_VENDOR = 3
};

struct RemoteMap {
  String name;
  RemoteMapType type;
  uint16_t usage;
  uint8_t vendorLen;
  uint8_t vendor[REMOTE_MAP_VENDOR_MAX];
};

#endif // SERIAL2BLE_REMOTE_MAP_H
