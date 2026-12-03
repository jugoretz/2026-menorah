# Electronic Chanukah Menorah

<img width="1200" height="688" alt="2026-12-02 16 54 19 copy" src="https://github.com/user-attachments/assets/b7a49a88-fc7b-4569-954d-bee72fe44f17" />

https://youtu.be/b6OsfDGuAX0

If you'd like, [you can buy me a coffee](https://buymeacoffee.com/jugoretz)

An ESP32-controlled, nine-candle electronic Chanukah menorah with illuminated candle bodies, independently flickering LED-filament flames, and softly changing RGBW light at the base of each flame.

The finished project uses eight ordinary candles and a raised central **shamash**. Each candle has three separately controlled lighting elements:

- A rear-mounted WS2812B RGB LED strip illuminating a diffusing acrylic candle body.
- SK6812 RGBW NeoPixels providing a warm glow beneath the flame.
- A warm-white LED filament with its own PWM-controlled flicker.

This repository contains the Arduino sketch for the completed build. The software is written for the **original ESP32-WROOM-32**, selected as **ESP32 Dev Module** in the Arduino IDE; it is not intended as a drop-in configuration for other ESP32 boards.

## Features

- **Nine independently controlled flames.** Each filament selects its own changing brightness targets, with occasional dips and flares and smooth transitions.
- **Three candle-body display modes:**
  1. **Uniform color:** All lit candle bodies share one color, selected from a nine-color palette.
  2. **Blue and white:** White shamash with either all-blue ordinary candles or alternating blue/white ordinary candles.
  3. **Different colors:** Nine palette colors distributed across the candles, rotating with each step.
- **Automatic display cycling:** Advances every five minutes through all nine uniform colors, both blue/white arrangements, and nine different-color arrangements (20 steps, approximately 100 minutes per complete cycle).
- **Night selection:** The shamash remains lit; the other candles are added in sequence. Night `0` is shamash-only.
- **Physical buttons:** Single-click to advance the current color arrangement; double-click to change modes; a second button advances the night.
- **Serial Monitor controls** for testing and manual control.
- **Nonblocking animation** built around `millis()` rather than long delays.

## Hardware used in this build

| Component | Configuration |
| --- | --- |
| Microcontroller | Original ESP32-WROOM-32 development board |
| Candle bodies | 9 opaque-white acrylic tubes with rear-mounted WS2812B strips |
| Body LEDs | 307 total: 34 per ordinary candle, 35 for the shamash |
| Flame-base LEDs | 18 SK6812 RGBW pixels: 2 per candle |
| Flames | 9 warm-white LED filaments, each driven by a transistor and PWM output |
| Power | External regulated 5 V supply; 10 A rated supply planned/used for the build |
| Controls | 2 normally-open pushbuttons to ground and a separate main power switch |

**Power note:** Approximately 3.1 A was observed in a bright yellow-orange arrangement; a blue-and-white arrangement with several white candle bodies drew approximately 3.5 A. These are observations from this build, **not** guaranteed worst-case consumption. Size the supply, wiring, connectors, and protection appropriately for your actual configuration.

### GPIO assignments

Candle indices run **right to left when viewed from the front**, `0` through `8`, with the shamash at index `4`.

| ESP32 GPIO | Function |
| --- | --- |
| 4 | Night-advance pushbutton (to GND) |
| 13 | Filament PWM — candle 3 |
| 14 | Filament PWM — candle 2 |
| 17 | Shamash RGBW base data |
| 18 | WS2812B body-strip data |
| 19 | Ordinary-candle RGBW base data |
| 21 | Filament PWM — candle 7 |
| 22 | Filament PWM — candle 6 |
| 23 | Filament PWM — candle 5 |
| 25 | Filament PWM — candle 0 |
| 26 | Filament PWM — shamash (candle 4) |
| 27 | Filament PWM — candle 1 |
| 32 | Filament PWM — candle 8 |
| 33 | Color / mode pushbutton (to GND) |

The final filament mapping in the sketch is:

```cpp
constexpr uint8_t FILAMENT_PINS[9] = {25, 27, 14, 13, 26, 23, 22, 21, 32};
```

The ordinary flame bases are chained in increasing physical-index order, *skipping* the shamash, whose two base pixels have their own data output. The body strips form a separate chain.

**Electrical cautions:**

- Do **not** connect LED filaments directly to ESP32 GPIOs. Use suitable transistor drivers, current limiting, and a common ground. Check resistor values against the actual filament specifications and supply voltage.
- Use proper 3.3 V-to-5 V logic-level shifting as needed for the addressable LED data lines. In this build, a **10 kΩ pull-down** on the GPIO-side input of the level shifter was essential for reliable body-strip operation.
- Distribute LED power through adequately rated wires and connections; avoid relying on breadboard contacts or weak power connectors for several amperes. A 1,000 µF / 16 V capacitor was used across the main 5 V distribution rail.
- **GPIO4 is an ESP32 strapping pin.** Avoid holding the night-advance button during startup until you've verified your board's boot behavior.
- The board's USB power and the external 5 V feed must be managed safely; don't casually tie two independent 5 V sources together.

## Software setup

1. Install the **Arduino IDE** and Espressif's **esp32** board package.
2. Install the **Adafruit NeoPixel** library using Library Manager.
3. Select **ESP32 Dev Module** as the board.
4. Open `Menorah_final.ino` in the Arduino IDE. If the IDE requests a matching sketch folder, allow it to create one.
5. Verify the GPIO assignments and pixel counts against your own hardware before uploading.
6. Upload to the ESP32.

The sketch contains compatibility code for Arduino-ESP32 **2.x and 3.x** LEDC PWM APIs, but this repository does not claim independent testing on every core release.

## Operating controls

| Input | Action |
| --- | --- |
| Color button (GPIO33), single-click | Next arrangement **within** the current mode |
| Color button (GPIO33), double-click | Next mode (1 → 2 → 3 → 1), starting at its first arrangement |
| Night button (GPIO4), press | Advance `8 → 0 → 1 → … → 8` |
| Automatic timer | Advance to the next arrangement every five minutes; proceed to the next mode after the final arrangement |

The sketch starts with **night 8** and **mode 1**. The color-button single-click is delayed slightly to distinguish it from a double-click (300 ms window). Manual color changes restart the five-minute timer.

### Serial Monitor

Set the baud rate to **115200** and send commands with a newline.

| Command | Action |
| --- | --- |
| `n0` … `n8` | Select night 0 through 8 (`n0` = shamash only) |
| `+` | Advance to the next night |
| `m1`, `m2`, `m3` | Select a display mode |
| `c` | Advance the arrangement within the current mode |
| `s` | Print current state and lit indices |
| `?` | Print help |

## Customization

Most settings are near the top of `Menorah_final.ino`:

- `BODY_PIXEL_COUNTS`: Number of WS2812B pixels assigned to each of the nine candle bodies. **If you change the total**, also update the sketch's compile-time `TOTAL_BODY_PIXELS == 307` check.
- `BODY_PALETTE`: Nine RGB colors used in modes 1 and 3.
- `BLUE_WHITE_BLUE` and `BLUE_WHITE_WHITE`: Colors for mode 2.
- `AMBIENT_PALETTE`: Three warm RGB colors that transition under the flames; the RGBW white channel is unused in the current effect.
- `BODY_BRIGHTNESS`, `BASE_BRIGHTNESS`: Addressable LED brightness settings.
- `BODY_INTERVAL_MS`: Time between automatic body-display changes.
- `INITIAL_NIGHT`, `INITIAL_MODE`: Startup choices.
- `FILAMENT_PINS`: Physical filament driver mapping, which may differ in another installation.

The filament flicker logic is in `chooseTarget()` and `updateFlames()`; the RGBW ambient fades are in `updateBases()`.

## Repository contents

```text
Menorah_final.ino   Arduino sketch
README.md           Project description and operating instructions
LICENSE             MIT license
```

## License

The code is released under the [MIT License](LICENSE). See `LICENSE` for the full terms.
