# standing-desk-esphome

Inline ESPHome UART bridge, flash-persisted virtual keypad lock, C++17 host tests, and a 3D-printed enclosure for CT08-JS motorized standing desks.

An ESP32 sits between the physical keypad and the motor controller on a 12 ms loop. Physical buttons can be locked in flash so accidental presses do nothing, while Home Assistant keeps control over height targets and memory presets, even when the display is asleep.

For the full build write-up and hardware notes, see [bittencourt.dev/standing-desk-virtual-lock](https://bittencourt.dev/standing-desk-virtual-lock).

## Hardware compatibility

This firmware is built and tested on CT08-JS standing desks with 9600-baud keypad/controller UARTs, a 62 to 128 cm travel range, and a 3-digit 7-segment display (0.1 cm resolution below 100 cm, 1 cm at 100 cm and above). It runs on a 38-pin ESP32 DevKit using ESPHome's ESP-IDF framework (tested on ESPHome 2026.11.x). Other controllers are untested and will only work if they share the same frame format, checksums, and separate `KEY` enable line.

## Wiring and protocol

Both UARTs run at 9600 baud. Isolate the physical keypad's `KEY` line from the controller so only `GPIO26` drives the controller's `KEY` input. The firmware keeps an internal pull-up on `GPIO32` even while outputs float, since a sleeping keypad does not drive the line on its own.

| ESP32 pin | Direction | Role |
| --- | --- | --- |
| `GPIO32` | Input (RX, pull-up) | Receives 6-byte display frames from the controller |
| `GPIO33` | Input (RX) | Receives 5-byte raw key frames from the physical keypad |
| `GPIO25` | Output (TX) | Sends arbitrated 5-byte key frames to the controller |
| `GPIO26` | Output (`KEY`) | Drives the key-enable line to the controller (`HIGH` while a key is active) |

Two fixed-length binary frames travel on the bus:

- Controller to display (6 bytes): `5A <seg1> <seg2> <seg3> <status> <checksum>`, where `checksum = (seg1 + seg2 + seg3 + status) & 0xFF`. Bits 0 to 6 encode standard 7-segment glyphs and bit 7 (`0x80`) is the decimal point. The parser handles numeric heights, the native `---` lock screen (`0x40 0x40 0x40`), blank standby (`0x00 0x00 0x00` with status `0x00` or `0x10`), and the `S-` memory-store prompt.
- Keypad to controller (5 bytes): `A5 00 <key> 01 <key+1>` (mod-256 sum of bytes 1 to 3). Forwarded key codes are `0x00` (idle), `0x01` (`M`), `0x02` / `0x04` / `0x08` (memories 1 to 3), `0x20` (up), and `0x40` (down). Other codes (such as `0x10` timer) and keypad memory-write sequences (`S-`) are blocked.

## Home Assistant entities and behavior

[`firmware/examples/standing-desk.yaml`](firmware/examples/standing-desk.yaml) exposes these entities under your configured `friendly_name`:

| Platform | Name | Behavior |
| --- | --- | --- |
| `cover` | Desk Height | Maps 62 to 128 cm linearly to 0 to 100%, with open (128 cm), close (62 cm), stop, and position targets |
| `lock` | Keypad Lock | Flash-persisted virtual lock for the physical keypad (starts unlocked on first flash) |
| `sensor` | Height | Current display reading in cm (updated when numeric and outside keypad UI prompts) |
| `number` | Target Height | Target input in cm (62 to 128, step 0.1, initial 75); changing it also triggers Stop |
| `button` | Go to Target Height | Moves the desk to `Target Height` |
| `button` | Memory 1 / 2 / 3 | Sends a 100 ms press for the controller's built-in memory slots |
| `button` | Stop | Cancels active targets, recalls, and wake waits immediately |
| `button` | Wake Display | Sends a single `M` pulse (up to 200 ms) while the display is blank |
| `binary_sensor` | Connected | True while valid display frames arrive within 300 ms |
| `binary_sensor` | Fault | True when a safety fault latches or the display reports an error frame |

Locking blocks physical arrows, `M`, and memories 1 to 3 even when Wi-Fi or Home Assistant goes offline (`wifi` and `api` both set `reboot_timeout: 0s`). If a local memory recall is already running when you lock, the bridge stops it with a 100 ms up-arrow pulse. If someone holds a physical button while you unlock, the bridge ignores it until a clean idle frame (`0x00`) arrives. When unlocked, pressing any physical button during a remote move stops the remote move first; release and press again to move manually.

Remote target and memory commands still work when the keypad display is asleep. On a blank screen, the coordinator pulses `M` for up to 200 ms and waits up to 2 s for a stable numeric reading before running the request. A stop command, Home Assistant disconnect, feedback gap, native lock screen, invalid frame, or unlocked physical key press cancels that wait so no delayed command runs later.

## Safety limits, boot, and faults

Remote height control closes the loop against display readings. Before starting a remote move, `ControlGuard` waits for a valid numeric reading, 1.2 s after enabling remote control, 500 ms of stable display state, 24 normal frames, 350 ms of stable height, and a 350 ms cooldown after the previous stop. During travel it estimates speed over windows of at least 100 ms, releases early by 0.15 to 1.2 cm, waits 400 ms to settle, and runs up to 5 trim pulses (100 ms max each) toward a 0.1005 cm tolerance.

Active motion stops under any of these conditions:

- Keypad frames drop for more than 150 ms during manual motion, or display frames drop for more than 300 ms during manual or remote motion
- Home Assistant disconnects during a remote target or remote memory recall
- Arrow on-time reaches 40 s (`TRAVEL_MS`), total travel or recall reaches 45 s (`TRAVEL_TOTAL_MS`), held `M` reaches 3.5 s, or held memory keys reach 750 ms
- A remote target makes no progress for 5 s

On boot, `GPIO25` and `GPIO26` start floating, the saved lock state loads from flash, and the bridge runs a link probe (idle frames only, no keys forwarded) for up to 1.5 s or until the first display frame arrives. During OTA updates or shutdown, `release_outputs` drops `KEY`, flushes an idle frame if TX was active, and floats `GPIO25` and `GPIO26` as inputs.

A transient loss of display feedback while idle clears automatically once valid frames stay stable for 500 ms. An error frame during motion, an out-of-range height, a jump larger than 2 cm between frames, or movement more than 0.3 cm opposite the commanded arrow latches `Fault`. Once latched, all physical forwarding and remote commands stay blocked until you inspect the desk and restart the ESP32.

## Setup and flashing

1. Create `firmware/examples/secrets.yaml` (already listed in `.gitignore`) with your local credentials:

   ```yaml
   wifi_ssid: "your-wifi-ssid"
   wifi_password: "your-wifi-password"
   standing_desk_api_key: "your-base64-esphome-api-key"
   standing_desk_ota_password: "your-ota-password"
   ```

2. Edit the device settings in [`firmware/examples/standing-desk.yaml`](firmware/examples/standing-desk.yaml):

   ```yaml
   substitutions:
     lock_pref_key: "0x4445534B"

   packages:
     standing_desk: !include ../packages/standing-desk.yaml

   esphome:
     name: standing-desk
     friendly_name: Standing Desk

   esp32:
     board: esp32dev
   ```

   Keep one device YAML per desk with its own `esphome` names, board, logger, and `!secret` credentials (`wifi`, `api`, and `ota`, extending `desk_ota`). Preserve the existing `lock_pref_key` when migrating a desk so it keeps its saved lock state.

   The example loads [the shared firmware package](firmware/packages/standing-desk.yaml) from the local checkout. To use it from another ESPHome directory, replace the local `!include` under `packages` with a GitHub reference in the form `github://eduardobittencourt/standing-desk-esphome/firmware/packages/standing-desk.yaml@<commit-or-tag>`. The package provides the desk logic, safety hooks (`wifi`/`api`/`ota`), and C++ headers from the same revision without holding any device credentials.

3. Build and flash with ESPHome (`logger.baud_rate` is set to `0`, so view runtime logs over the ESPHome API):

   ```sh
   esphome run firmware/examples/standing-desk.yaml
   ```

## Host tests

The protocol parsers, bridge, control guard, and coordinator live in seven standalone C++17 headers under [`firmware/components/`](firmware/components/) and compile on Linux without ESP32 hardware. GitHub Actions runs [`tests/keyboard_lock.cpp`](tests/keyboard_lock.cpp) on every push and pull request with ASan and UBSan enabled:

```sh
g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror \
  -fsanitize=address,undefined \
  -I firmware/components \
  tests/keyboard_lock.cpp \
  -o /tmp/standing_desk_test && /tmp/standing_desk_test && rm -f /tmp/standing_desk_test
```

## Repository layout

```text
standing-desk-esphome/
├── firmware/
│   ├── components/            # 7 C++17 headers (parsers, bridge, guard, coordinator)
│   ├── packages/
│   │   └── standing-desk.yaml # Shared ESPHome firmware package
│   └── examples/
│       └── standing-desk.yaml # Per-device settings and !secret references
├── tests/
│   └── keyboard_lock.cpp      # Host tests for lock, wake, takeover, and disconnect flows
└── enclosure/                 # 3D-printable .3mf, .step, .stl, BOM, and assembly notes
```

## Enclosure

[`enclosure/README.md`](enclosure/README.md) has the bill of materials, print settings (PLA or PETG at 0.2 mm, no supports), assembly steps, and `.3mf`, `.step`, and `.stl` files for a solderless case that holds the ESP32 DevKit between two RJ45 screw-terminal breakouts.

## License

[MIT](LICENSE)
