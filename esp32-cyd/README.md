# DopeWars 2.4.6 — ESP32 "Cheap Yellow Display" port

Native C++ (Arduino/PlatformIO) port of the DopeWars 2.4.6 web remake for the
**ESP32-2432S028 CYD** (2.8" 320x240 TFT, XPT2046 resistive touch; both board
revisions supported - see "Build & flash").

The game logic in `src/game.cpp` is a line-by-line port of the web port's
`game.js` (itself a function-by-function port of the Palm OS 68k code), so
prices, odds, wording and the original's bugs all match. The same source file
compiles unchanged on the host for headless testing (`host/main.cpp`).

## Features

* Full game: 8 drugs, 6 locations, Loan Shark, Bank, Officer Hardass,
  trenchcoat/gun/shotgun offers, all 17 random events, game over + high scores,
  score verification codes (same codes as the web version).
* Palm-faithful alert texts and odds; the original's Palm OS `SysRandom` LCG is
  reproduced exactly, seeded from hardware entropy.
* Saves (game state + high scores) persist in NVS flash and survive reboots.
* Screen-view UI: only the plain 160x160 Palm game screen is ported (the web
  app's "Screen" view, scaled 1.5x to 240x240 on the 320x240 display) - no Palm
  device chrome, no Modern restyling. It uses the same drawing rules as
  `palmos.js`: black title bars, dithered selector-trigger frames, dotted field
  underlines, 2px dialog frames, round-frame buttons.
* On-screen keyboard: slides over the bottom of the screen for field edits and
  alternates between letters (`abc`) and numerals (`123`) to match the field
  being edited (amount fields open in `123`, the high-score name in `abc`),
  with a manual toggle. The original form buttons work too: Ok / Max /
  `"000"` / Cancel, Entire Debt (repay) and Max Amount (borrow).
* On the market screen tap a **quantity to sell**, a **price to buy** (as in
  the Palm original), **Jet** to travel, and the title bar for the menu
  (New Game / High Scores / Verify Scores / About / Calibrate Touch /
  Display Setup).

## Build & flash

```bash
cd esp32-cyd
pio run -t upload               # CYD2USB board (micro-USB + USB-C ports)
pio run -e cyd-ili9341 -t upload  # 1x micro-USB board (ILI9341)
pio device monitor              # serial monitor
```

Plain `pio run`/`pio run -t upload` uses the default `cyd2usb` environment
(set via `default_envs` in `platformio.ini`), so only the matching firmware is
flashed.

The two board revisions need different display drivers: the CYD2USB
(micro-USB **and** USB-C ports) uses an **ST7789** controller with an inverted
panel, the 1x-micro-USB revision uses an **ILI9341**. The default `cyd2usb`
environment matches the CYD2USB board; the pins (display on HSPI, touch on
CLK 25 / MISO 39 / MOSI 32 / CS 33 / IRQ 36) are in `platformio.ini` and
`src/main.cpp` and are the same for both.

On first boot the firmware asks for the display orientation: tap the screen to
flip the view 180 degrees and hold the **BOOT** button when the text is
upright. It then runs a 4-point touch calibration: touch the four crosshairs
when prompted. Both settings are saved to NVS, so this happens only once per
device. Re-run them any time via Menu > Display Setup (which also re-runs the
touch calibration) or Menu > Calibrate Touch - the menu opens by tapping the
location-name title bar on the market screen. Holding the **BOOT** button for
about a second at any time also re-runs the full setup.

## Host test

Verifies the port against ground truth produced by the original JS (RNG
sequence, number formatting, score verification codes) and plays 300 bot games
checking state invariants:

```bash
g++ -std=c++17 -I src src/game.cpp host/main.cpp -o hosttest && ./hosttest
```

## Hardware notes

* ILI9341 on HSPI (MISO 12, MOSI 13, SCK 14, CS 15, DC 2, BL 21).
* XPT2046 on its own VSPI bus — TFT_eSPI's built-in touch support is not used.
* The USB-C variant is identical for this purpose.

## Credits

* Original concept: "Drug Wars" by John E. Dell
* Palm version: Matthew Lee; 2.4.6 update by Michael Hallett
* Web port: Jeff Ulicny
