# Aura AEMET

A Pebble plugin that serves weather in Spain from [AEMET](https://www.aemet.es), the Spanish met office. Choose it under Settings, Weather, Weather provider, and the watch's Weather app, timeline and plugin-aware watchfaces use AEMET data. Needs the Pebble app 2.0.0 or later. [Live on the appstore](https://apps.repebble.com/bd45eabbb9874367905eaed4).

- No API key needed: the forecast comes from the XML files AEMET publishes on its website.
- A free AEMET OpenData API key is optional. Saved on the plugin's settings page, it is a backup for when the website does not answer. It stays on the phone, in encrypted storage, and is only sent to `opendata.aemet.es`.
- It serves your Pebble weather locations that are in Spain. Others keep Pebble's own forecast.
- Forecasts are cached for an hour, and served for up to 12 hours while AEMET is unreachable.
- AEMET OpenData allows 50 requests a minute per key, shared with any other app using it, so the plugin stops at 30. It waits 10 minutes after a 429 and an hour after a rejected key.
- AEMET keys expire every 3 months. The settings page shows the date and warns 3 weeks before, since a new key can take several days to arrive.
- Pebble's condition codes have no thunderstorm or fog: storms are sent as heavy rain and fog as cloudy, with the right condition text.

`npm test` builds the script and runs the tests against AEMET fixtures. `pebble build` produces the plugin-only `.pbw`. The build joins `src/lib/` and the municipality table from `aura-sky` into the one script a plugin ships.

Source of the data: AEMET. Independent, not affiliated with or endorsed by AEMET.
