# aura-essential

A Pebble watchapp/watchface written in C using the Pebble SDK.

## Building & running

```sh
pebble build                          # build for all targetPlatforms
pebble install --emulator emery       # install on the emery emulator
pebble install --phone <ip>           # install to a paired phone
```

## Target platforms

`targetPlatforms` in `package.json` controls which watches you build for. The
modern Pebble hardware is **emery** (Pebble Time 2), **gabbro** (Pebble Round
2), and **flint** (Pebble 2 Duo); the original Pebble platforms (aplite,
basalt, chalk, diorite) are included by default for backwards compatibility.

## Project layout

```
src/c/           C source for the watchapp
src/pkjs/        PebbleKit JS (phone-side) source, if any
worker_src/c/    Background worker source, if any
resources/       Images, fonts, and other bundled resources
package.json     Project metadata (UUID, platforms, resources, message keys)
wscript          Build rules — usually no need to edit
```

By default this project is configured as a watchapp. To make it a watchface,
set `pebble.watchapp.watchface` to `true` in `package.json`.

## Same as the Weather app

In the weather settings, Source can be set to Same as the Weather app: the temperature, sky and readings then come from the weather provider set on the watch (such as [Aura AEMET](https://apps.repebble.com/bd45eabbb9874367905eaed4)) for your first weather location. Open-Meteo is asked about that same place for what the provider does not have. If the provider has nothing for it, Open-Meteo is used with the face's own location. If that first location is your current position and you have picked a city in the settings, the city wins and Open-Meteo is used.

## Privacy

The watch has no internet. While a slot is set to Weather, the phone fetches the weather from Open-Meteo, using the phone's GPS position or the city you picked in the settings (or your first Weather app location with that source chosen), and city searches in the settings page go to Open-Meteo's geocoder. The face declares exactly the permissions it uses, and the Pebble app asks you to approve them: Internet to `api.open-meteo.com` (the forecast, required), Internet to `geocoding-api.open-meteo.com` (city search, optional), Location (the weather where you are, optional: without it, pick a city in the settings) and Health (steps and heart rate for the complications, optional, read on the watch and never sent anywhere). The permission prompts need the Pebble phone app 2.0.0 or later. There are no accounts, no analytics and no API keys, and the face stores its settings only on the phone and the watch.

## Third party

The complication symbols are filled with [pebble-fctx](https://github.com/eduardochiaro/pblkit) (MIT), see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Documentation

Full SDK docs, tutorials, and API reference: <https://developer.repebble.com>
