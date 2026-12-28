var pkg = require('../../package.json');

// Clay settings schema for the Aura Essential watchface.
// Values are strings that the C parses as ints (see tuple_int in aura-essential.c).
//  - SLOT1/2/3 pick each top complication (0 none, 1 steps, 2 heart rate,
//    3 battery, 4 day, 5 weather, 6 phone reading); matches the C_* enum.
//  - TOPCOLOR / BANDCOLOR / BOTCOLOR pick the three block colours; the C derives
//    black or white content from each block's luminance so text stays readable.
//  - SEPCOLOR colours the separator line; "-1" turns it off.
var SLOT_OPTIONS = [
  { "label": "Nothing", "value": "0" },
  { "label": "Steps", "value": "1" },
  { "label": "Heart rate", "value": "2" },
  { "label": "Battery", "value": "3" },
  { "label": "Day of week", "value": "4" },
  { "label": "Weather", "value": "5" },
  { "label": "Phone reading", "value": "6" },
  { "label": "Chance of rain", "value": "7" },
  { "label": "UV index", "value": "8" },
  { "label": "Air quality", "value": "9" },
  { "label": "Wind", "value": "10" },
  { "label": "Wind gusts", "value": "11" }
];

var COLOR_OPTIONS = [
  { "label": "Orange", "value": "0" },
  { "label": "Blue", "value": "1" },
  { "label": "Green", "value": "2" },
  { "label": "Yellow", "value": "3" },
  { "label": "Red", "value": "4" },
  { "label": "Purple", "value": "5" },
  { "label": "Black", "value": "6" },
  { "label": "White", "value": "7" },
  { "label": "Dark grey", "value": "8" },
  { "label": "Light grey", "value": "9" }
];

// How often heart rate and steps may redraw the face. Every minute needs no health events at all
// (best battery); the shorter periods are for workouts.
var REFRESH_OPTIONS = [
  { "label": "Every minute (best battery)", "value": "60" },
  { "label": "Every 30 seconds", "value": "30" },
  { "label": "Every 15 seconds", "value": "15" },
  { "label": "Every 5 seconds (workouts)", "value": "5" }
];

var SEP_OPTIONS = [{ "label": "Off", "value": "-1" }].concat(COLOR_OPTIONS);

// Time digits can follow the band automatically or take a fixed colour.
var TIME_COLOR_OPTIONS = [{ "label": "Auto (by band)", "value": "-1" }].concat(COLOR_OPTIONS);

// The weather location is a worldwide city search (SEARCH), not a fixed list:
// the typeahead in index.js queries the keyless Open-Meteo geocoder and fills
// CITY / LAT / LON on tap. USE_GPS off means "use the searched city / manual
// coordinates below"; on means the phone's GPS.
module.exports = [
  {
    "type": "section",
    "items": [
      { "type": "heading", "defaultValue": "Look" },
      { "type": "select", "messageKey": "TOPCOLOR", "label": "Top block", "defaultValue": "0", "options": COLOR_OPTIONS },
      { "type": "select", "messageKey": "BANDCOLOR", "label": "Time band", "defaultValue": "7", "options": COLOR_OPTIONS },
      { "type": "select", "messageKey": "BOTCOLOR", "label": "Bottom block", "defaultValue": "0", "options": COLOR_OPTIONS },
      { "type": "select", "messageKey": "TIMECOLOR", "label": "Time digits", "defaultValue": "-1", "options": TIME_COLOR_OPTIONS },
      { "type": "select", "messageKey": "COMPCOLOR", "label": "Icons and labels", "defaultValue": "7", "options": COLOR_OPTIONS },
      { "type": "select", "messageKey": "SEPCOLOR", "label": "Separator", "defaultValue": "6", "options": SEP_OPTIONS }
    ]
  },
  {
    "type": "section",
    "items": [
      { "type": "heading", "defaultValue": "Content" },
      { "type": "text", "defaultValue": "Phone reading shows the numbers you pick in the Pebble app under Settings, Plugins, Complications, in that order from left to right." },
      { "type": "select", "messageKey": "SLOT1", "label": "Left", "defaultValue": "4", "options": SLOT_OPTIONS },
      { "type": "select", "messageKey": "SLOT2", "label": "Middle", "defaultValue": "1", "options": SLOT_OPTIONS },
      { "type": "select", "messageKey": "SLOT3", "label": "Right", "defaultValue": "3", "options": SLOT_OPTIONS },
      { "type": "select", "messageKey": "REFRESH", "label": "Health updates", "defaultValue": "60", "options": REFRESH_OPTIONS,
        "description": "Heart rate and steps. Shorter periods use more battery." }
    ]
  },
  {
    "type": "section",
    "items": [
      { "type": "heading", "id": "HD_WEATHER", "defaultValue": "Weather" },
      { "type": "toggle", "messageKey": "UNITS", "label": "Fahrenheit", "defaultValue": false },
      { "type": "select", "messageKey": "WX_SOURCE", "label": "Source", "defaultValue": "0",
        "options": [ { "label": "Open-Meteo", "value": "0" }, { "label": "Same as the Weather app", "value": "1" } ],
        "description": "Same as the Weather app: the temperature and sky from the weather provider set on your watch, such as Aura AEMET, for your first weather location. Open-Meteo adds the rest for that same place. If the provider has nothing for it, Open-Meteo is used with the location below. If that first location is your current position and you have picked a city below, the city wins and Open-Meteo is used." },
      { "type": "select", "messageKey": "WIND_UNIT", "label": "Wind in", "defaultValue": "0",
        "options": [ { "label": "km/h", "value": "0" }, { "label": "mph", "value": "1" }, { "label": "m/s", "value": "2" } ] },
      { "type": "toggle", "messageKey": "USE_GPS", "label": "Use phone location", "defaultValue": true },
      { "type": "input", "messageKey": "SEARCH", "label": "Search a city",
        "attributes": { "placeholder": "e.g. Tokyo, Teruel", "autocomplete": "off" } },
      { "type": "input", "messageKey": "CITY", "label": "Selected",
        "attributes": { "placeholder": "none yet" } },
      { "type": "input", "messageKey": "LAT", "label": "Latitude", "attributes": { "placeholder": "40.4168", "type": "text" } },
      { "type": "input", "messageKey": "LON", "label": "Longitude", "attributes": { "placeholder": "-3.7038", "type": "text" } },
      { "type": "text", "defaultValue": "Open-Meteo receives your location, the city you search for or your first Weather app location, rounded to about 1 km. Nothing else is sent to it." }
    ]
  },
  {
    "type": "section",
    "items": [
      { "type": "heading", "defaultValue": "Credits" },
      { "type": "text", "defaultValue": "A homage to Essential by Kiezel, with the shoe and calendar icons redrawn after it. All the code is original. Not affiliated with or endorsed by Kiezel." },
      { "type": "text", "defaultValue": "Symbols drawn with pebble-fctx by J. R. Mobley and Eduardo Chiaro. LECO 1976 by Samuel Čarnoký. Weather data by Open-Meteo.com (CC BY 4.0). Air quality from the Copernicus Atmosphere Monitoring Service (CAMS)." }
    ]
  },
  {
    "type": "section",
    "items": [
      { "type": "text", "defaultValue": "Aura Essential v" + pkg.version,
        "attributes": { "style": "text-align:center;color:#8aa0b6;font-size:12px;" } }
    ]
  },
  { "type": "submit", "defaultValue": "Save" }
];
