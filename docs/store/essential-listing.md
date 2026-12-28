## What is new in 1.9.1

The weekday is now the same size as the numbers next to it.

With the weather source set to Same as the Weather app, a city you pick is no longer ignored when your first Weather app location is your current position: the weather is for that city.

## What is new in 1.9.0

New symbols, redrawn with smooth edges, and the date now sits exactly in the middle of the calendar.

Five new complications: chance of rain, UV index, air quality, wind with its direction, and gusts.

Phone reading: a slot can show a number from a plugin, picked in the Pebble app under Settings, Plugins, Complications.

Same as the Weather app: a new weather Source setting takes the temperature and sky from the weather provider set on your watch, such as Aura AEMET, for your first weather location. Open-Meteo fills in the rest for that same place.

## What is new in 1.8.2

A bigger clock. The digits are about 15% taller and fill the white band, with the same space on every side.

## What is new in 1.8.1

A little easier on the battery. A failed weather update keeps the last reading (for up to 6 hours) instead of showing dashes, weather is not fetched again every time you return to the face, and the watch asks the phone for it when its data gets old.

## What is new in 1.8.0

A cleaner top block: the three complications are spaced evenly with equal margins, and an empty slot gives its room to the others. The heart is smaller, the storm icon is redrawn, and labels turn black on light colours so they stay readable.

The clock is now always LECO. The font setting and Atkinson Hyperlegible Next are gone.

The settings page has a live preview, folds into sections and only shows what applies.

Your phone's location is rounded to two decimals (about 1 km) before it is sent for the forecast, and weather is only requested while a slot shows it.

## What is new in 1.7.0

- Rebuilt with the current Pebble SDK, so the face now declares the permissions it uses and the Pebble app asks you to approve them: Internet to Open-Meteo for the forecast (required) and for city search in the settings (optional), Location for the weather where you are (optional, pick a city in the settings instead), and Health for the steps and heart rate complications (optional, read on the watch and never sent anywhere).

## What is new in 1.6.0

Much lighter on the battery: the face now redraws once a minute. Before, every heart rate reading and every step change redrew it, and each redraw is a lot of work.

New setting, "Heart rate and steps update": every minute (the default), every 30 seconds, every 15 seconds or every 5 seconds. Pick a short one during a workout, then go back.

With the default, the heart rate and the steps can be up to a minute behind. This replaces the 1.5.0 behaviour of showing a new heart rate as soon as it arrives.

The black outline around the complication icons is drawn with a third of the work and looks the same.

## What is new in 1.5.0

Bigger complication icons, and the step-count shoe is redrawn at its real size so it no longer looks stretched.

Step counts keep three significant digits (3,88 or 10,1), so they always fit under the icon.

Atkinson Hyperlegible Next joins the clock font choices, and the weekday word and the calendar number follow whichever font you pick.

The heart rate now appears as soon as the sensor reports a new reading, instead of waiting for the next minute.

The weekday word is slightly larger with even strokes, so the A has two equal legs.

The settings page shows the installed version.

Under the hood: drawing no longer crashes if the watch is low on memory, and the face asks for far less memory for phone messages.

There is also a new purple and white dusk theme in the store screenshots.
