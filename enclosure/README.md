# Solderless ESP32 + Dual RJ45 Enclosure

Compact 3D-printed enclosure (`143.5 × 64.5 × 38.9 mm`) holding a **38-pin ESP32 DevKit** in the center and **two RJ45 screw-terminal breakout boards** (`24.3 × 33 mm` PCBs) at opposite ends, wired with 10 cm male-to-female Dupont jumpers. No soldering required.

![ESP32 + Dual RJ45 Enclosure Preview](preview.png)

## Ready-to-Print Files

- [`esp32-rj45-case.3mf`](esp32-rj45-case.3mf) — two named parts (`base` and `tampa` / lid), already oriented for printing.
- [`esp32-rj45-case.step`](esp32-rj45-case.step) — editable B-Rep STEP geometry if you need to adjust dimensions for a different ESP32 DevKit or breakout board.
- [`esp32-rj45-case.stl`](esp32-rj45-case.stl) — ready-to-slice mesh.

## Bill of Materials

- 1 × 38-pin ESP32 DevKit (PCB `~48.5 × 28.3 mm` excluding antenna/USB overhang)
- 2 × RJ45 screw-terminal breakout boards (PCB `24.3 × 33 mm`, standard `16 × 13.5 mm` jack)
- 10 cm male-to-female Dupont jumper wires (male ends into screw terminals, female ends under the ESP32 header pins)
- 4 × M2 heat-set threaded inserts (`Ø3.2 × 6 mm` boss holes)
- 4 × M2 machine screws for the lid (`Ø2.4 mm` through-holes with `Ø4.4 × 1.2 mm` counterbores)

## Print Settings

- **Material:** PLA or PETG
- **Layer height:** `0.2 mm`
- **Supports:** None required (jack and USB cutouts bridge `≤ 17 mm`)
- **Orientation:** Base open-side up, lid top-face down (pre-oriented in the `.3mf`)
- **Outer dimensions:** `143.5 × 64.5 × 38.9 mm` (`36.5 mm` base + `2.4 mm` lid, `2 mm` walls/floor, `R4` corners)

## Assembly Notes

1. Press the four **M2 heat-set inserts** into the corner bosses of the base.
2. Snap both **RJ45 breakouts** into the end pockets with the screw terminals facing inward toward the ESP32. Four snap latches per board (`0.6 mm` tooth) retain the PCB against cable insertion/pull forces; lid ribs reinforce the jack tops once closed.
3. Attach the **10 cm male-to-female Dupont jumpers** between the RJ45 screw terminals and the ESP32 header pins (see the wiring table in the [root README](../README.md)). There is `22 mm` of horizontal gap between each terminal block and the ESP32, `26 mm` of clearance under the ESP32 PCB for female connectors and bend radius, and `~11 mm` above the jacks for excess wire slack.
4. Snap the **ESP32 DevKit** onto the center rails (components facing up, pins facing down). Four snap clips (`0.8 mm` tooth, positioned between the EN/BOOT buttons and pin headers) hold and center the board. A `12 × 8 mm` side window leaves the micro-USB port accessible for serial debugging while everyday updates run over OTA.
5. Close the lid with the four **M2** screws.
