# Serial2BLEHID

Small ESP32-S3 firmware that reads characters from USB serial and forwards them as BLE HID keyboard input.

Intended for debug/testing: type digits (or send them from a terminal) over serial, and the device types them over Bluetooth as a keyboard.

## Features

- USB CDC serial input (`115200`)
- BLE HID keyboard output (NimBLE, device name: `ESP32-Digit-KBD`)
- Supported input (US layout mapping):
  - `0`-`9`, `a`-`z`, space, `` ` ``, `-`, `=`, `/`, `,`, `;`, `'`, `.`, `[`, `]`, `\\` -> sent as-is
  - `A`-`Z` -> sent as `Shift + letter`
  - `~ ! @ # $ % ^ & * ( ) _ + < > ? { } | " :` -> sent as `Shift + key`
  - Enter (`\n` / `\r`) -> `KEY_RETURN`
  - Tab (`0x09`, `\t`) -> `KEY_TAB`
  - Backspace/DEL (`\b` / `0x08` / `0x7F`) -> `KEY_BACKSPACE`
- Backslash escape sequences (state machine):
  - `\\` -> send literal backslash key
  - `\ ` (backslash + space) -> start space-separated token mode; each token is processed immediately on the next space/tab, and any pending token is flushed on EOL
  - `\xNN` -> read 2 hex chars and send the resulting byte/char
  - `\<other>` -> fallback: send `<other>` as usual
  - Named commands in `\ ` token mode: `ENTER/RETURN`, `TAB`, `ESC/ESCAPE`, `SPACE`, `BKSP/BACKSPACE/BS`, `DEL/DELETE`, `0xNN`/`xNN`
  - Wait/sleep: `\ sleep 100` or `\ wait 100` (milliseconds; next token after `sleep`/`wait` is the delay). Compact form: `\ sleep:100` / `\ wait=100`. Max delay: 60000 ms.
  - Repeat any token with `*N`: `\ bksp*5 A B C` sends Backspace 5 times, then `A`, `B`, `C` (max repeat: 100).
- Serial debug output (`Alive | BLE: WAITING/CONNECTED`, RX echo)

## Target / build config

- Board: ESP32-S3 (built/tested with ESP32-S3 Super Mini style USB CDC setup)
- Arduino ESP32 core: `2.0.17`
- FQBN: `esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,FlashMode=dio,FlashSize=4M,PartitionScheme=min_spiffs,PSRAM=disabled`
- Important: when compiling manually, append `-DUSE_NIMBLE` to the board's existing `build.extra_flags` (do not replace them), otherwise USB CDC serial can stop working.

## Get built firmware (artifact)

Prebuilt binaries are produced by GitHub Actions workflow **Build ESP32-S3 Binary** (`.github/workflows/build.yml`) on each push.

1. Open the repository's **Actions** tab.
2. Open the latest successful **Build ESP32-S3 Binary** run.
3. Download artifact **`Serial2BLEHID-esp32s3-flash`**.

The artifact contains:
- `Serial2BLEHID-esp32s3-flash.zip` (all flash files + instructions)
- `Serial2BLEHID.ino.bootloader.bin`
- `Serial2BLEHID.ino.partitions.bin`
- `boot_app0.bin`
- `Serial2BLEHID.ino.bin`
- `partitions-min_spiffs.csv`
- `FLASHING.txt`

## Flashing

### Option 1: Web flasher (no local install)

Use Espressif's web flasher: https://espressif.github.io/esptool-js/

1. Connect the ESP32-S3 over USB.
2. Open the page and connect to the board's serial port.
3. Add the files with these offsets (4MB, DIO, 80MHz):

| Offset | File |
|---:|---|
| `0x0` | `Serial2BLEHID.ino.bootloader.bin` |
| `0x8000` | `Serial2BLEHID.ino.partitions.bin` |
| `0xe000` | `boot_app0.bin` |
| `0x10000` | `Serial2BLEHID.ino.bin` |

4. Flash and reset the board.

### Option 2: esptool.py

```bash
python3 -m pip install esptool
python3 -m esptool --chip esp32s3 --port /dev/ttyACM0 --baud 921600 \
  --before default_reset --after hard_reset write_flash -z \
  --flash_mode dio --flash_freq 80m --flash_size 4MB \
  0x0     Serial2BLEHID.ino.bootloader.bin \
  0x8000  Serial2BLEHID.ino.partitions.bin \
  0xe000  boot_app0.bin \
  0x10000 Serial2BLEHID.ino.bin
```

Replace `/dev/ttyACM0` with your port (`COMx` on Windows, `/dev/cu.usbmodem*` on macOS).

## Serial monitor / sending codes

- Baud: `115200`
- Local: `arduino-cli monitor -p /dev/ttyACM0 -c baudrate=115200`
- Web-based serial terminal: https://googlechromelabs.github.io/serial-terminal/

After reset you should see boot logs and periodic status lines like:

```text
=== Serial2BLEHID boot ===
...
Alive | BLE: WAITING
```

When paired/connected over BLE, received digits/Enter/Backspace are forwarded as keyboard input.

## Build locally

This repo includes local build scripts that install a project-local Arduino environment (no global `~/.arduino15` required):

```bash
./scripts/setup-arduino-env.sh   # first time
./scripts/build.sh
./scripts/package.sh             # creates dist/ and Serial2BLEHID-esp32s3-flash.zip
./scripts/upload.sh /dev/ttyACM0 # optional
```
