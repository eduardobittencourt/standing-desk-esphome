# standing-desk-esphome

ESPHome inline UART bridge, flash-persisted virtual keypad lock, C++17 host test suite, and solderless 3D-printed enclosure for **CT08-JS** motorized standing desks.

Full build write-up, protocol notes, and hardware rationale: **[bittencourt.dev/standing-desk-virtual-lock](https://bittencourt.dev/standing-desk-virtual-lock)**.

## What It Does

Instead of fighting the desk controller's built-in `M`-hold hardware lock, an ESP32 DevKit sits inline between the physical keypad and the motor controller on a deterministic **12 ms** control loop:

- **Flash-persisted virtual lock:** exposes a native Home Assistant `lock` entity that blocks physical buttons (arrows, memories 1–3, `M`) and cancels any in-progress local preset, while keeping Home Assistant remote targets and presets fully operational. Unlocking while a button is held waits for a clean idle frame before accepting input.
- **Standby wake-up:** remote height and memory requests automatically pulse `M` (up to `200 ms`) and wait up to `2 s` for a stable numeric reading when the desk display is asleep.
- **Closed-loop height control & safety cutoffs:** tracks the `62–128 cm` range (`0.1 cm` below `100 cm`, `1 cm` at/above `100 cm`) with velocity-based early release, up to 5 trim pulses, deadman timeouts (`150 ms` keypad / `300 ms` display), `40 s` arrow cap, `45 s` total travel cap, wrong-direction fault latching, and high-Z output release during boot probe, OTA, or shutdown.
- **Host-verified C++17 logic:** the entire state machine lives in 7 standalone headers tested on Linux under GCC ASan/UBSan before flashing.

## Repository Layout

```text
standing-desk-esphome/
├── firmware/
│   ├── components/            # 7 standalone C++17 headers (parsers, bridge, guard, coordinator)
│   └── examples/
│       └── standing-desk.yaml # Parameterized ESPHome config using substitutions & !secret
├── tests/
│   └── keyboard_lock.cpp      # Host-side unit tests for lock, wake, fault & takeover flows
└── enclosure/                 # Ready-to-print .3mf, .step, .stl + BOM & assembly notes
```

## Wiring & Protocol Summary

Both UARTs run at **9600 baud**. Isolate the physical keypad's `KEY` line so the controller only sees key presses gated by the ESP32:

| ESP32 Pin | Direction | Role |
| --- | --- | --- |
| `GPIO32` | Input (RX, pull-up) | Receives 6-byte display frames from the controller |
| `GPIO33` | Input (RX) | Receives 5-byte raw key frames from the physical keypad |
| `GPIO25` | Output (TX) | Sends arbitrated 5-byte keypad frames to the controller |
| `GPIO26` | Output (`KEY`) | Drives the emulated key-enable signal to the controller |

- **Display frames (`CT08-JS`):** `5A <seg1> <seg2> <seg3> <status> <checksum>` (7-segment digits, high bit = decimal point, additive checksum).
- **Keypad frames:** `A5 00 <key> 01 <key+1>` (`00` idle, `01` M, `02`/`04`/`08` memories 1–3, `20` up, `40` down).

## Quick Start (ESPHome)

1. Create a `secrets.yaml` next to your ESPHome YAML (never commit it):

   ```yaml
   wifi_ssid: "your-wifi-ssid"
   wifi_password: "your-wifi-password"
   standing_desk_api_key: "your-base64-esphome-api-key"
   standing_desk_ota_password: "your-ota-password"
   ```

2. Customize the `substitutions:` block at the top of [`firmware/examples/standing-desk.yaml`](firmware/examples/standing-desk.yaml):

   ```yaml
   substitutions:
     device_name: standing-desk
     friendly_name: Standing Desk
     lock_pref_key: "0x4445534B"
   ```

   To run multiple desks from the same 7 C++ headers, duplicate the YAML and set a distinct `device_name`, `friendly_name`, and 32-bit `lock_pref_key` per desk.

3. Validate and flash with ESPHome (tested on ESPHome `2026.11.x` with ESP-IDF):

   ```sh
   esphome run firmware/examples/standing-desk.yaml
   ```

## Running the C++17 Host Tests

No ESP32 hardware is needed to verify the arbitration and safety logic:

```sh
c++ -std=c++17 -Wall -Wextra -Wpedantic -Werror \
  -fsanitize=address,undefined \
  -I firmware/components \
  tests/keyboard_lock.cpp \
  -o /tmp/standing_desk_test && /tmp/standing_desk_test && rm -f /tmp/standing_desk_test
```

## 3D-Printed Enclosure

See [`enclosure/README.md`](enclosure/README.md) for the bill of materials, print settings (PLA/PETG, `0.2 mm`, no supports), assembly instructions, and ready-to-print `.3mf`, `.step`, and `.stl` files.

## License

[MIT](LICENSE)
