# Plugins and the December 2026 update

What the [mega software update](https://repebble.com/blog/mega-pebble-software-update) (2026-12-23) means for the faces and watchapps. Sources: the [plugin guide](https://developer.repebble.com/guides/plugins/preview/), [publishing plugins](https://developer.repebble.com/guides/plugins/publishing-plugins/), the [example apps](https://github.com/coredevices/pebble-apps) at `01b800c`, and the installed SDK 4.44 headers. Options 1 and 2 are built (`aura-aemet/`, and the "Phone reading" slot in Essential); the AEMET plugin has served a forecast on a real phone with a live key (2026-12-28), and the phone readings have not been tried on a real watch. Essential can also take its temperature and condition from the phone's weather provider (a setting, Open-Meteo by default and as fallback), seen working on a real watch with Aura AEMET (2026-12-28). In that mode gusts and air quality still come from Open-Meteo.

## What plugins are

- JavaScript that runs in the Pebble phone app (2.0.0 or later), not on the watch. It serves data (sources) or performs actions.
- Faces and apps use them from PKJS with `Pebble.subscribeToSource`, then forward values over AppMessage. There is no watch-side C API yet.
- A consumer must be manifest v2, which all four apps already are. SDK 4.44 and pebble-tool 5.1.0 or later build plugins, so the current toolchain is enough.
- A plugin ships in a `.pbw`, alone or next to a watch app, and is published with `pebble publish` or the dashboard, with store review.
- It only runs for a subscription, an action or its settings page. It is not a background service.

## Options, in order of value

### 1. An AEMET weather plugin

A plugin serving `weather/location` can be chosen as the watch's weather provider (Settings, Weather), so AEMET data would reach the built-in Weather app, timeline pins and every plugin-aware face, not only mine.

- Needed to qualify: `temperature`, `condition_code`, `utc_offset`, and today's and tomorrow's `daily_high`, `daily_low`, `daily_condition_code`, `daily_sunrise` and `daily_sunset`.
- Reuse: the AEMET client and normalising code in `aura-sky/src/pkjs/`. Each user enters their own AEMET key on the plugin's settings page.
- A location it does not serve (outside Spain) falls back to Pebble's own provider.
- To check first: whether AEMET's data covers every required field, how the current location maps to a municipality, the two-step AEMET fetch within the plugin time limit, and attribution.
- Official avisos have no place in the weather shapes, and a plugin that does not run in the background cannot be relied on to push them.

### 2. Phone readings in Essential

`preferences/complications` lists up to five readings chosen in the Pebble app (phone battery, temperature, next event and so on). Essential could offer them as extra choices for its three complications.

- LECO draws digits, so this suits `numericValue` readings. Text and icons need their own layout work.
- Each underlying source may need its own permission in `package.json`.
- Older phone apps would show nothing in that slot.
- The [complication face example](https://github.com/coredevices/pebble-apps/tree/main/complication-face) already does this end to end.

### 3. Faces reading the weather plugin instead of Open-Meteo: only as a setting

The user would get their preferred provider, but the built-in shape has no air quality and no gusts, and its condition codes have no thunderstorm or fog, so LCD readings and storm icons would regress. It also turns Location into a required permission and drops phone apps older than 2.0.0. Open-Meteo stays the default; Essential offers the provider as a setting.

## The rest of the update

- Dark mode and text size: system menus and notifications. I found no API that tells an app about the theme; `preferred_content_size()` reports the text size and only matters if the watchapps want to follow it.
- Microphone streaming to PKJS (`mic_stream_to_phone_start`): no use for these apps.
- Left-handed orientation: not documented for apps. Worth one check on the watch, especially wrist flick.
- Round 2: more than half of pre-orders have shipped, which counts in favour of publishing for it.

## Coming in the next phone app release

`hourly_precipitation` and `hourly_precipitation_amount` on `weather/location`, hourly `uv_index` in place of the day's peak, and a `first` flag on a subscription's first request so a plugin can answer quickly from cache.

## From the forum (read 2026-12-28)

- [PBLKit](https://forum.repebble.com/t/pblkit-nicer-graphics-for-your-pebble-projects/2316): MIT C libraries for anti-aliased vector drawing, scalable and curved text (`pebble-fctx`) and cached screen redraws (`pebble-frame-cache`), from [pblkit.com](https://pblkit.com/). Not used by any app here. Worth a trial for the circular Round 2 layouts (arcs and curved text), at about 34 KB of buffer on gabbro. Posted that day, with no replies.
- [Backlight on wrist look](https://forum.repebble.com/t/library-turn-the-light-on-when-you-look-at-the-watch/2312): a small C library, new.
- [Storm condition request](https://forum.repebble.com/t/built-in-weather-could-we-get-a-storm-thunderstorm-condition/2206): others are asking for the missing storm code.
- [PKJS timers suspended on iOS](https://forum.repebble.com/t/crimsonbear-glucose-data-on-pebble-pebblekit-js-timers-suspended-on-ios/1557): periodic polling stops when the app is in the background. Essential already has the watch ask for stale weather; phone readings are hidden after six hours without news.
