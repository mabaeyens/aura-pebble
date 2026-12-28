# Aura LCD

A Pebble Time 2 watchface that keeps the Casio CGW-50 "Cosmo Phase" LCD look and reorganises it for reading at a glance. The time is drawn in sharp slanted 7-segment digits, the date in 14-segment LCD letters, and the rest of the face is quiet: a sun path with the countdown to the next sunset or sunrise, the current weather with the day's low and high, and a 12 hour forecast of temperature and rain chance. After sunset the face turns negative with amber digits. It is display only, because watchfaces do not receive touch events on the current firmware.

## Layouts

Four layouts share the same design and are picked in the settings page. Quiet is the default: date and moon on top, the sun path with its countdown, a large time, then the weather on the left and the forecast on the right. Timeline moves the weather up next to the date and stacks the sun path over a full-width forecast. Stack draws the hours over the minutes, very large, with a narrow column of date and weather beside them, on the right or the left as you choose. Solar draws a dotted sun arc with the sun (or a crescent moon at night) moving along it and the percentage of the day or night gone by, a large time, the sunrise and sunset times, and the temperature with the day's low and high beside a large weather icon. It shows Bluetooth and the battery in the header, draws lit segments only, and has an optional setting for thin separator lines between its blocks.

Thin separator lines split the blocks in every layout. The "Separator lines between the blocks" setting turns them off.

## Settings

The settings page (Clay) shows a live preview and sets the layout, a colour theme (your own colours, one of six fixed ones, or Aura, where the accent and the forecast bars take the colour of the temperature), the mode (automatic, always day, always night, or day between two times you set), the background and digit colours for day and night and the accent colour, each picked from the full 64-colour Pebble palette (or the automatic sky colour by hour for the accent), the date lettering (14-segment LCD, dot matrix, bold dots or Gothic), thin or bold strokes chosen separately for the time, the date, the sunrise and sunset countdown and the temperature, 24 hour or 12 hour time, day-month or month-day, the unlit LCD segments, units, and the weather location (a worldwide city search, manual coordinates or the phone's GPS). If a colour choice leaves almost no contrast, the digits fall back to black or white so the time always stays readable.

## Extra readings

One weather reading, or three side by side, each a symbol and a value: chance of rain (the highest of this hour and the next two), UV index, European air quality, wind (an arrow pointing where it blows) and gusts (a windsock), with wind in km/h, mph or m/s. They are off by default. In Quiet and Timeline one reading takes the sunset countdown's place and three take the countdown and the sun path's; in Stack one takes the moon's place and three the sun line's; in Solar one sits beside the next of sunrise and sunset and three take their row. In the Aura theme and with your own colours each symbol takes the colour of its value; the six fixed themes keep their accent.

## Timeline Quick View

When Quick View covers the bottom of the screen, each layout moves to a shorter arrangement: Quiet and Timeline drop the sunset countdown and the sun path, Stack shrinks its digits and drops the moon and the sun line, and Solar drops the sun path. The chosen readings stay.

## Data

Weather, forecast and sun times come from [Open-Meteo](https://open-meteo.com), with no API key. Weather data by Open-Meteo.com, licensed CC BY 4.0. Air quality, asked for only when it is one of the readings and at most once an hour, comes from the Copernicus Atmosphere Monitoring Service (CAMS) through Open-Meteo.

## Same as the Weather app

In the weather settings, Source can be set to Same as the Weather app: the temperature, sky and forecast then come from the weather provider set on the watch (such as [Aura AEMET](https://apps.repebble.com/bd45eabbb9874367905eaed4)) for your first weather location. Open-Meteo is asked about that same place for what the provider does not have. If the provider has nothing for it, Open-Meteo is used with the face's own location. If that first location is your current position and you have picked a city in the settings, the city wins and Open-Meteo is used.

## Privacy

The watch has no internet. The phone sends your location to Open-Meteo to get the weather: the phone's GPS position rounded to two decimals (about 1 km), the city you picked in the settings, or your first Weather app location with that source chosen. City searches in the settings page are sent to Open-Meteo's geocoder as you type. The face declares exactly the permissions it uses, and the Pebble app asks you to approve them: Internet to `api.open-meteo.com` (the forecast, required), Internet to `geocoding-api.open-meteo.com` (city search in the settings, optional), Internet to `air-quality-api.open-meteo.com` (air quality, optional) and Location (the phone's position for the weather where you are, optional: without it, pick a city in the settings). The permission prompts need the Pebble phone app 2.0.0 or later. Nothing else leaves the phone, there are no accounts, no analytics and no API keys, and the face stores its settings only on the phone and the watch.

## Design origin

The layout and idea come from the Casio CGW-50 "Cosmo Phase" watch. This is an independent, non-commercial reimplementation made as a tribute. It is not affiliated with or endorsed by Casio, and all code here is original except where credited below. Casio and Cosmo Phase are trademarks of their owners.

## Credits

- **PT2-LCD221** by Kicou, <https://github.com/ChocolatineDigitale/PT2-LCD221>, MIT licence (`LICENSES/PT2-LCD221-MIT.txt`). The way the digits are drawn, rasterised straight into the framebuffer as slanted polygons with anti-aliased edges and dithered unlit segments, is ported from that project into `src/c/lcd.h`. It is what makes the numbers sharp on the Pebble Time 2 screen.
- **7-Segment** font by Jan Bobrowski, <https://torinak.com/font/7-segment>, SIL Open Font License 1.1 (`LICENSES/OFL-1.1.txt`). The segment outlines in `src/c/segments.h` come from this font through PT2-LCD221, and stay under the same licence. The font file itself is not part of the built app.
- **DSEG** by Keshikan, <https://github.com/ZanoZ/DSEG>, SIL Open Font License 1.1 (`LICENSES/DSEG-OFL-1.1.txt`). The 14-segment letters in `src/c/seg14.h` are polygons traced from DSEG14 Classic Bold with `tools/gen_seg14.py`. The font file is kept in `fonts/` only to regenerate them and is not part of the built app.
- **Weather Icons** by Erik Flowers, SIL Open Font License 1.1, used for the weather glyph. Licence text: `fonts/WeatherIcons-LICENSE.txt`. Source: <https://github.com/erikflowers/weather-icons>.

Full details are in `THIRD_PARTY_NOTICES.md`.

## Building

```sh
pebble build
pebble install --emulator emery
```

Changing the message keys needs a `pebble clean` first.

## Built with

[Claude Code](https://claude.com/claude-code) (Anthropic).
