# Race tyre display

A round touch display in a 3D printed race tyre. It counts down to the next Formula 1 race, replays the last one as dots on a ring, and shows the podium and the standings.

![The display](docs/pages.png)

**Status: v0.8, early test version.** It runs on a real board. Updates over the air have not been tried yet. The housing is still being tested. The files to print it will be on MakerWorld, this repository holds the software.

## What you need

- Waveshare **ESP32-S3-Touch-LCD-2.1** (480 x 480, round)
- a USB-C cable and Wi-Fi (2.4 GHz)

No account, no key, no server of your own.

## Install

**[Open the install page](https://bugosaurus.github.io/race-tyre-display/)** in Chrome or Edge on a computer, connect the board and press Install. The display then asks for language, Wi-Fi, time zone and pages.

From then on it looks for new versions once a day by itself. You can switch that off under Device, Software.

<details><summary>By hand</summary>

Download `race-tyre-v….bin` from [Releases](../../releases) (not the one ending in `-update`, that is for displays that already run). Until the first release it is under [Actions](../../actions), "Build firmware". Open <https://espressif.github.io/esptool-js/>, erase the flash and write the file to address `0x0`.
</details>

## How it works

- [`firmware/`](firmware): the display. Swipe sideways for pages, tap for the replay, swipe down for settings.
- [`pipeline/`](pipeline): a small script that GitHub runs by itself. After a race it asks the Jolpica API for the result and all lap times and writes them to `data/`.
- [`data/`](data): the files every display reads.

The replay is worked out from lap times. The order at the end of every lap comes from the data, the movement within a lap is estimated. It is not live.

## Data and licences

- Race data: [Jolpica F1 API](https://jolpi.ca), [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/), modified. Everything in `data/` and the race files in `firmware/assets/` stay under this licence: name the source, no commercial use, share alike.
- Fonts, each with its licence in `firmware/assets/`: Barlow Condensed (SIL Open Font License 1.1), Noto Sans CJK for Japanese and Chinese (SIL Open Font License 1.1), DejaVu Sans Condensed for Arabic (Bitstream Vera and DejaVu licence).

Unofficial fan project. Not associated with Formula 1, the FIA, any team or tyre maker.
