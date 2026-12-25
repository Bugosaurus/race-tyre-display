# Firmware

Countdown, replay, podium and standings on a round touch display. ESP-IDF 5.3.2, plain C, no graphics library.

**Use**
- First start: language, Wi-Fi, time zone and pages, then the countdown. Wi-Fi can be left for later.
- Swipe left or right: next page. Tap: start the replay. Swipe down: settings.
- Settings: favourite driver, Wi-Fi, brightness, language, night, time, pages, replay, data source, device and software.
- The clock comes from `pool.ntp.org`. Local time follows the rules of the chosen time zone (`main/zones.h`), summer time included. Zones that change their clocks for Ramadan are off by an hour during that month.
- Every replay shows another race of the season, in turn, and then its result with one line that tells the race, worked out from grid, result and gaps. Under Settings, Replay, Races you can take races out with the switch, or tap a name to play that race now. In the three days after a race only the new one runs. With all races switched off it is always the last one.
- The race data comes from `data/` of this repository, about four times a day and every 15 to 20 minutes after a race until the result is there. It is stored on the device, so everything works without Wi-Fi too. "Last fetched" is on the page of the data source. OpenF1 can be chosen, but has no data yet.

**Updates**
- The device asks once a day for `version.txt` of the latest release of `Bugosaurus/race-tyre-display`. If it is newer, it loads `race-tyre-v<version>-update.bin` in the background and restarts between 3 and 5 in the morning. Under Device, Software this can be switched off or started by hand.
- A new version is only kept after it has run for 30 seconds and found the Wi-Fi again. If it crashes before that, the next start goes back to the old one.
- To publish: raise `version.txt`, push, then start the workflow by hand with the box "Publish" ticked.

**Files**
`gfx.c` (drawing), `race.c` (data file), `app.c` (pages and plan), `menu.c` (settings), `ui.c` and `texts.h` (languages), `tz.c` (time zones) are plain C and run on a PC: `host/test.c` draws every page in every language, taps through the menu and compares partial repaints with full ones. `net.c` (Wi-Fi, clock, updates, race data) and `main.c` need the board. `board.c` is the only file that knows the pins.

The Wi-Fi password is stored on the device without encryption, as on most small devices. "Factory reset" removes it.

Fonts: Barlow Condensed, Noto Sans CJK, DejaVu Sans Condensed, licences in `assets/`. The texts of all twelve languages are in `tools/texts.json`; `tools/make_texts.py` turns them into `texts.h` and the pictures of the letters.
Data: Jolpica F1 API (jolpi.ca), CC BY-NC-SA 4.0, modified. Unofficial fan project, not associated with Formula 1.
