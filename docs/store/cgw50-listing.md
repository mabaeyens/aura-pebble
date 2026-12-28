# Aura LCD: store listing

Built file: `aura-led-CGW-50/build/aura-led-CGW-50.pbw` (emery only).

## Title

Aura LCD

## Short description

A calm LCD watchface for the Pebble Time 2: sharp 7-segment time, a sun path with the countdown to sunset, weather and a 12 hour forecast.

## Description

A watchface that keeps the look of a classic Casio LCD and reorganises it for reading at a glance. The time is drawn in sharp slanted 7-segment digits and the date in 14-segment LCD letters. A dotted arc shows the path of the sun, or the moon at night, with a countdown or the sunrise and sunset times. The bottom shows the current temperature with the day's low and high, and the next 12 hours of temperature and rain chance. After sunset the face turns negative with amber digits. Thin lines separate the blocks, and you can turn them off.

Four layouts (Quiet, Timeline, Stack and Solar), your own colours, six fixed themes and the Aura theme that follows the temperature, each with a day and a night look, accent, date lettering, 24 hour or 12 hour time and units are all set in the settings page. Weather, forecast and sun times come from Open-Meteo, with a worldwide city search or the phone's GPS. Or set the source to Same as the Weather app, to take the temperature and sky from the weather provider on your watch. No account or API key.

You can also add one weather reading, or three side by side: chance of rain, UV index, air quality, wind with its direction, and gusts. The face makes room for Timeline Quick View.

Inspired by the Casio CGW-50 "Cosmo Phase". An independent, non-commercial tribute, not affiliated with or endorsed by Casio. Free and open source.

Credits: digit rendering adapted from PT2-LCD221 by Kicou (MIT); segment shapes from the 7-Segment font by Jan Bobrowski and DSEG14 by Keshikan, and Weather Icons by Erik Flowers (all SIL OFL 1.1); weather data by Open-Meteo.com (CC BY 4.0).

## Release notes (1.12.1)

With the weather source set to Same as the Weather app, a city you pick is no longer ignored when your first Weather app location is your current position: the weather is for that city.

## Release notes (1.12.0)

Same as the Weather app: a new weather Source setting takes the temperature and sky from the weather provider set on your watch, such as Aura AEMET, for your first weather location. Open-Meteo fills in the rest for that same place.

## Release notes (1.11.0)

Pick an extra weather reading, or three side by side: chance of rain, UV index, air quality, wind (an arrow pointing where it blows) and gusts, with wind in km/h, mph or m/s. All four layouts now make room for Timeline Quick View. A new mode keeps the day colours between two times you set. The default face looks as before; the readings are off until you choose one.

## Release notes (1.10.2)

Weather is not fetched again every time you return to the face, and the watch now asks the phone for it when its data gets old.

## Release notes (1.10.1)

A simpler settings page: it folds into sections and only shows the settings that apply to the layout and options you have chosen.

## Release notes (1.10.0)

New: the settings page shows a live preview of the face as you change layout, colours and separator lines. The sun path in Quiet, Timeline and Stack is now a dotted arc with the sun, or a crescent moon at night, travelling along it, so it no longer looks like the forecast. New Aura colour theme: the accent follows the current temperature and each forecast bar takes the colour of its hour. It replaces the mood themes and "Follow the weather", and anyone using one of those moves to it. Fixed: the weather icons are now centred whatever the weather.

## Release notes (1.9.0)

New: thin separator lines in all four layouts, meeting each other like the lines on an old LCD watch. A single "Separator lines between the blocks" setting turns them off; it is on by default and replaces the Solar-only one. Quiet and Timeline draw the sun path with the same blocks as the 12 hour forecast, and Stack does the same along the bottom. Spacing is evened out in every layout, and the forecast sits centred when no rain is due. Fixed: in Timeline the partly cloudy icon showed as three dots.

## Release notes (1.8.0)

New: a Solar layout. A dotted arc shows the sun's path, with the sun moving along it by day and a crescent moon by night, and how far through the day or night you are. Under the large time are the sunrise and sunset times, then the temperature with the day's low and high next to a big weather icon. The header shows the date, Bluetooth and the battery. Solar draws lit segments only. A new "Solar: separator lines between the blocks" setting adds thin lines between the groups if you want them.

## Release notes (1.7.0)

Rebuilt with the current Pebble SDK, so the face now declares the permissions it uses and the Pebble app asks you to approve them: Internet to Open-Meteo for the forecast (required) and for city search in the settings (optional), and Location for the weather where you are (optional, pick a city in the settings instead).

The 5x7 dot-matrix date is much easier to read in the Timeline layout: lit dots are bigger and the unlit ones are stronger.

## Release notes (1.6.0)

New: a "Stack: show sun line" setting. Turn it off and Stack drops the sun strip and centres the time, date and weather with more room around the digits. Thanks to Craig Oliver (PurpleGuitar) for the idea and the pull request. Fixed: in Timeline the Dot matrix, Bold dots and hybrid date styles showed the system font instead of dots. They now draw as dots. Changed: in Timeline the temperature at the top right and the low and high under the sun strip are now in the same 7-segment digits as the time, instead of two different system font sizes.

## Release notes (1.5.0)

Fixed: changing units, the city or GPS in the settings now updates the weather straight away instead of up to 30 minutes later. If the phone cannot refresh the weather for 6 hours, the temperature, high and low and the forecast are hidden instead of showing old numbers. The high and low now cover the location's own day, wherever it is. In polar night and midnight sun the face shows a label instead of a countdown that makes no sense. Privacy: the location sent to Open-Meteo is rounded to about 1 km, and the README and the settings page now say what is shared. The city search ignores late replies and times out, and the settings message has more headroom.

## Release notes (1.4.0)

The face itself is unchanged from 1.3. This release replaces the store screenshots, which showed every theme in the same grey on black by mistake. They now show the real colours: black on white by day, amber and mint at night, and the pink and grey themes.

## Release notes (1.3.0)

New: the date now uses bold LCD letters, and the settings page lets you choose thin or bold strokes separately for the time, the date, the sunrise and sunset countdown and the temperature. Custom colours are picked from the full 64-colour Pebble palette instead of a list of names, and the accent can stay automatic or be picked by hand. Your saved colours carry over. If a colour choice leaves almost no contrast, the digits fall back to black or white.

## Release notes (1.2.0)

New: Stack can put its date and weather column on the left or the right of the time, and the column now uses the LCD lettering. The Timeline date uses the LCD lettering too. The unlit LCD segments are much fainter, so they no longer fight with the time. The forecast chart is taller and the small hour numbers under it are gone. Weather icons stay readable on every theme. Quiet, Timeline and Stack are re-spaced so the top and bottom margins match.

## Release notes (1.1.0)

13 colour themes, a sliced moon phase, the Panel layout removed, SUNSET IN and SUNRISE IN labels, credits on the settings page.

## Release notes (1.0.0)

First release.

## Screenshots (emery, 200 x 228)

- `cgw50-sun.png` (High contrast, direct sunlight)
- `cgw50-night.png` (Sand and amber, dark night)
- `cgw50-indoor.png` (Classic LCD, low light indoors)
- `cgw50-weather.png` (Mood: sunny, Timeline)
- `cgw50-stack.png` (Mood: sunset, Stack)
- `cgw50-*-clean.png`: the same five without the unlit LCD segments (not uploaded to the store)

## Menu icon

`cgw50-menu-icon.png` (25 x 25, white on transparent), also bundled as `resources/images/menu-icon.png`.

## Links

- Source: the public GitHub repo, folder `aura-led-CGW-50/`.
- Support email: to fill in at submission.

## Attributions required

PT2-LCD221 (MIT), the 7-Segment font and DSEG (SIL OFL 1.1), Weather Icons (SIL OFL 1.1), Open-Meteo (CC BY 4.0). Details in `aura-led-CGW-50/THIRD_PARTY_NOTICES.md`.
