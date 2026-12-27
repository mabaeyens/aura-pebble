# Round 2 design

Starting point for bringing the faces to the Pebble Round 2 (platform `gabbro`, 260 x 260, round, 64 colours). Nothing is released for it yet.

![First drafts of Essential, LCD Quiet and Pixel Board on the round screen](preview.png)

## What is known

- The screen has about the same density as the Time 2 (200 against 202 dpi). Pebble describes its panel as newer, with much better contrast and darker blacks than the Time Round. The Time 2 uses the older display technology of the Time Steel, so legibility should still be judged on the Time 2.
- The settings library `pebble-clay` 1.0.4 has no `gabbro` support. `@rebble/clay` 1.1.0 does: swap the dependency and the `require` in `src/pkjs/index.js`. Essential builds with it; the settings page has not been opened or saved on `gabbro`.
- The emulator screenshot is square. Apply a round mask before judging what is clipped.

## First drafts

`patch.py` produced them from emery-only copies of the faces (run it from a folder that holds copies of `aura-essential`, `aura-led-CGW-50` and `aura-pixel`). It drops Clay, forces one layout and hard-codes offsets, so it is a record of what was moved, not code to merge. It was written before Essential 1.8.2, so its Essential edits may need adjusting.

- **Essential:** carries over best. Complications move down and inwards. The bottom strip becomes a small cap and could be taller. The 1.8.2 clock size fits.
- **Pixel Board:** works well. Date and sunset lines centred, city name dropped from the header. The clock nearly touches the edge at its top corners.
- **LCD Quiet:** the tightest. Forecast bars narrowed, moon moved to the top, date and weather nudged inwards. Needs its own circular layout.

## Current mockups

One self-contained script per face builds a patched copy, runs the `gabbro` emulator and composes the sheet: `uv run docs/round2/essential.py` (also `lcd.py` and `pixel.py`). The faces' own source is never touched, and weather and sun times are fixed sample values.

![Essential on the round screen, arc and tower layouts, light and dark](essential.png)

The other sheets are records of the LCD and Pixel explorations: [all layouts](layouts.png), [dark](layouts-dark.png), [curved text](curved.png), [23:58](late.png) and [the 24 hour crown](crown.png).

## Open

- Lay each face out for the circle, from the bounds, without losing the Time 2 layout.
- Other layouts, colour schemes, dark mode and animations are untried. So are Aura Sky and Aura Cityscape.
- Round screenshots for the store listings, and a check on a real Round 2 if one is available.
