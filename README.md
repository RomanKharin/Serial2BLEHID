# Serial2BLEHID

Small ESP32-S3 firmware that reads characters from USB serial and forwards them as BLE HID keyboard input.

Intended for debug/testing: type digits (or send them from a terminal) over serial, and the device types them over Bluetooth as a keyboard.

## Features

- USB CDC serial input (`115200`)
- BLE HID keyboard output (NimBLE, device name: `ESP32-Digit-KBD`)
- Supported keyboard layouts: `us` (default), `uk`, `de`, `fr`, and `raw` HID usage mode
- Supported input (layout mapping applies to printable chars):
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
  - `\kHH` -> send a raw keyboard HID usage (2 hex chars), e.g. `\k3A` / `\kEF`
  - `\cHHHH` -> send a 16-bit Consumer HID usage (4 hex chars), e.g. `\c0030` (Power), `\c0040` (Menu)
  - `\<other>` -> fallback: send `<other>` as usual
  - Named commands in `\ ` token mode: `ENTER/RETURN`, `TAB`, `ESC/ESCAPE`, `SPACE`, `BKSP/BACKSPACE/BS`, `DEL/DELETE`, `0xNN`/`xNN`
  - Function keys: `F1` through `F24` (e.g. `\ F1 F12 F24`)
  - Wait/sleep: `\ sleep 100` or `\ wait 100` (milliseconds; next token after `sleep`/`wait` is the delay). Compact form: `\ sleep:100` / `\ wait=100`. Max delay: 60000 ms.
  - Repeat any token with `*N`: `\ bksp*5 A B C` sends Backspace 5 times, then `A`, `B`, `C` (max repeat: 100).
  - Generic HID tokens: `\ KEY 3A` / `\k3A` (keyboard usage), `\ CONSUMER 0030` / `\c0030` (consumer usage), `\ VENDOR 0102FF` (raw vendor bytes), or any name defined with `map`.
- Persistent settings in NVS: keyboard layout, BLE name, identity VID/PID/version, named HID maps, and 10 prerecorded sequences
- Generic remote profiles: configurable BLE identity plus keyboard/consumer/vendor HID usage tokens, so other remotes can be emulated without firmware changes
- BLE MAC options: public (default), fresh random static address per boot, or RPA mode
- Serial debug output (`Alive | BLE: WAITING/CONNECTED`, RX echo)

## Quick start: name, MAC, quick sends

Open a serial terminal at **115200** (e.g. `minicom -o -D /dev/ttyACM0 -b 115200`). Type these lines **into the terminal** and press Enter after each.

### Set BLE name

```text
\#name MyDebugKBD
\#reboot
```

Name is max 15 chars and applies after reboot.

### Set random MAC

```text
\#mac random
\#reboot
```

`mac` is an alias for `randmac`. Options:

```text
\#mac off           # factory/public address (default)
\#mac random        # fresh random static address every boot
\#mac rpa           # experimental rotating private address
```

Check what is stored/advertised:

```text
\#show
```

### Store and fire a quick send (macro)

Store a sequence in slot 1:

```text
\#seq 1 Hello\ ENTER\ F5\ sleep:100\ bksp*2
```

Connect a BLE host, then fire it:

```text
\#play 1
```

Other slots:

```text
\#seq 2 A\ TAB\ B\ ENTER
\#play 2
\#erase 2
\#show
```

### Send keys right now without storing

Use a **backslash + space** (not backslash + hash) for one-off tokens:

```text
\ Hello\ ENTER\ F1
\ bksp*5 A B C
\ sleep 100 ENTER
```

`\#...` is for **settings/commands**. `\ ...` is for **keys/tokens sent to BLE**.

## Direct terminal keys (out of the box)

You do **not** need `\ ...` tokens if your serial terminal sends standard ANSI/VT100 key sequences. The firmware now parses `0x1B` sequences directly:

| Bytes from terminal | Key sent over BLE |
|---|---|
| `1B 4F 50` | F1 |
| `1B 5B 31 31 7E` | F1 (xterm style) |
| `1B 5B 5B 41` | F1 (Linux console style) |
| `1B 4F 51` / `1B 4F 52` / `1B 4F 53` | F2 / F3 / F4 |
| `1B 5B 41` / `1B 5B 42` / `1B 5B 43` / `1B 5B 44` | Up / Down / Right / Left |
| `1B 5B 48`, `1B 5B 46` | Home / End |
| `1B 5B 32 7E`, `1B 5B 33 7E` | Insert / Delete |
| `1B 5B 35 7E`, `1B 5B 36 7E` | PageUp / PageDown |
| `1B 5B 5A` | Shift+Tab |
| `1B 5B 31 31 7E` .. `1B 5B 32 34 7E` | F1..F12 |
| `1B 5B 32 35 7E` .. `1B 5B 33 36 7E` | F13..F24 |

Standalone **Esc** is preserved with a configurable timeout (default **40 ms**): if no more bytes arrive after `0x1B`, the firmware sends HID Esc. Pressing Esc twice also works (first Esc is delivered immediately, second after the timeout). This avoids needing to press Esc twice just to get one Esc event.

Change the timeout (stored in NVS, applies immediately):

```text
\#esctimeout 250      # 2..1024 ms; alias: \#escms 250
\#show                # shows current ESC timeout
```

About `0x7F`: it is still mapped to **Backspace**, which is the Linux console standard. **Delete** arrives as `1B 5B 33 7E` and is now mapped to HID Delete. `\ ESC`, `\ DEL`, and `\ BKSP` tokens still work as before.

The old `\ ...` token syntax remains available and takes priority only when you explicitly type backslash+space.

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
[CFG] loaded layout='us' name='ESP32-Digit-KBD' randmac='off'
...
Config: send \#help then Enter for settings/sequences.
Alive | BLE: WAITING
```

When paired/connected over BLE, received digits/Enter/Backspace are forwarded as keyboard input.

## Persistent settings and sequences

Settings live in ESP32 NVS and survive reboot/power loss. Enter a config line by typing backslash, hash, the command, then Enter:

```text
\#help
```

(`\#` is a literal backslash followed by `#`. It is not sent to BLE.)

Commands:

| Command | Meaning |
|---|---|
| `show` | Print stored settings, BLE addresses, and all 10 sequence slots |
| `layout <name>` | Set keyboard layout: `us`, `uk`, `de`, `fr`, `raw` (applies immediately) |
| `name <text>` | Store BLE device name, max 15 chars (applies after reboot) |
| `mac <off\|random\|rpa>` / `randmac ...` | Store MAC mode (applies after reboot) |
| `esctimeout <2-1024>` / `escms ...` | Store standalone-Esc timeout in ms (applies immediately, default `40`) |
| `vid\|pid\|version <hex>` | Store BLE HID identity, 1-4 hex digits (applies after reboot) |
| `map <name> KEY <hex>` | Map a token name to an 8-bit keyboard usage (e.g. `3A`) |
| `map <name> CONSUMER <hex>` | Map a token name to a 16-bit consumer usage (e.g. `0030`) |
| `map <name> VENDOR <hex>` | Map a token name to raw vendor report bytes (e.g. `0102FF`, max 16 bytes) |
| `unmap <name>` | Remove a named mapping |
| `seq <1-10> <text>` | Store a sequence in a slot, max 120 chars; empty text erases it |
| `play <1-10>` | Play a stored sequence (requires BLE connection) |
| `erase <1-10>` | Erase one slot |
| `clear` | Restore all defaults |
| `reboot` | Reboot to apply name/MAC/VID/PID/version changes |

Example:

```text
\#name DebugKBD
\#randmac random
\#seq 1 A\ ENTER\ F1\ sleep:50\ bksp*2
\#show
\#reboot
```

Then later:

```text
\#play 1
```

Sequence text uses the same serial escape language described above, so `\ ENTER`, `\ F24`, `\x41`, `\ sleep 100`, and `token*N` all work inside a stored sequence. Config commands work even when BLE is not connected; `play` requires a connection.

Notes:

- `layout us` / `layout uk` / `layout de` / `layout fr` map typed characters to HID scancodes for a host OS using that layout. Example: with `uk`, typing `£` (Latin-1 `0xA3` or UTF-8 `C2 A3`) sends `Shift + 3`, and `#` sends the ISO `#` key (HID `0x32`). Aliases: `gb`/`en-gb`, `de-de`, `fr-fr`.
- `layout raw` bypasses character mapping: each input byte is sent as the exact HID usage ID, so `0x04` sends HID "a". This is intended for low-level debug injection. Use `\xNN` to send exact usage IDs.
- Non-ASCII input is accepted in both Latin-1 (`£` = `0xA3`) and UTF-8 (`£` = `C2 A3`) forms where the selected layout defines a mapping.
- `randmac off` uses the factory public BLE address (default).
- `randmac random` generates a fresh random static BLE address on every boot. This was verified with a BLE scanner: the advertised address changes across reboots. Paired hosts will see a "new" device each boot.
- `randmac rpa` selects NimBLE resolvable-private-address mode. It is experimental on this ESP32-S3/NimBLE build; use `off` if scanning or connecting behaves oddly.
- `show` prints both the identity address and (when present) the random address; `BLEDevice::getAddress()` itself prefers the public identity address, so the random address is printed separately.

## Generic remote profiles

Instead of hard-coding one remote, store its identity and button map in NVS:

```text
\#vid 1D5A
\#pid C081
\#version 0003
\#map POWER CONSUMER 0030
\#map SOURCE KEY 3A
\#map TV KEY EF
\#map VENDTEST VENDOR 0102FF
\#reboot
```

Then send the named tokens:

```text
\ POWER SOURCE TV VENDTEST
```

You can also send one-off usages without storing a map:

```text
\ KEY 3A
\ CONSUMER 0040
\ VENDOR 0102
```

Notes:

- Keyboard usages are 8-bit HID Keyboard/Keypad page values. Use `\xNN`-style hex above `0x7F` (for example `EF`, `F1`) where the host expects reserved/vendor keyboard codes.
- Consumer usages are 16-bit HID Consumer page values (`0030` = Power, `0040` = Menu).
- Vendor bytes are sent on a 32-byte `0xFF00` vendor input report; bytes are zero-padded. This is only useful when the target host expects that report format.
- VID/PID/version changes require `\#reboot`; named maps and generic tokens work immediately.
- Up to 32 named maps are stored; names are case-insensitive, max 12 chars.

## Build locally

This repo includes local build scripts that install a project-local Arduino environment (no global `~/.arduino15` required):

```bash
./scripts/setup-arduino-env.sh   # first time
./scripts/build.sh
./scripts/package.sh             # creates dist/ and Serial2BLEHID-esp32s3-flash.zip
./scripts/upload.sh /dev/ttyACM0 # optional
```
