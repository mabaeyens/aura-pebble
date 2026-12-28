var pkg = require('../../package.json');

// Clay settings schema for the Aura LCD watchface.
// Values are strings that the C parses as ints (see tuple_int in aura-led-cgw-50.c).
//  - THEME: 0 automatic (negative after sunset), 1 always day, 2 always night, 3 day between two set times.
//  - PRESET: 0 custom, 1-6 pre-built themes, 13 Aura (accent and forecast follow the temperature) (table in the C).
//  - DAY_* / NIGHT_* pick background and digit colours for each theme from the full 64-colour
//    Pebble palette (Clay colour pickers, sent as 0xRRGGBB). If a pick leaves almost no contrast the
//    C falls back to black or white digits, so a bad choice can never hide the time.
//  - ACCENT colours the rules, weekday, daylight bar and weather icon; it is only used when
//    ACCENT_AUTO is off, otherwise the accent follows the Aura sky ramp by hour.

var THEME_OPTIONS = [
  { "label": "Automatic (night after sunset)", "value": "0" },
  { "label": "Always day", "value": "1" },
  { "label": "Always night", "value": "2" },
  { "label": "Day between set times", "value": "3" }
];

var PRESET_OPTIONS = [
  { "label": "Custom", "value": "0" },
  { "label": "Classic LCD", "value": "1" },
  { "label": "High contrast", "value": "2" },
  { "label": "Black on yellow (most readable)", "value": "3" },
  { "label": "Paper and ink", "value": "4" },
  { "label": "Sand and amber", "value": "5" },
  { "label": "Sky", "value": "6" },
  { "label": "Aura (colours follow the temperature)", "value": "13" }
];

// The optional weather readings, shown as a symbol and a value; ids match the C.
var READINGS = [{ "label": "Chance of rain", "value": "1" }, { "label": "UV index", "value": "2" }, { "label": "Air quality", "value": "3" }, { "label": "Wind", "value": "4" }, { "label": "Gusts", "value": "5" }];

// The weather location is a worldwide city search (SEARCH), not a fixed list:
// the typeahead in index.js queries the keyless Open-Meteo geocoder and fills
// CITY / LAT / LON on tap. USE_GPS off means "use the searched city / manual
// coordinates below"; on means the phone's GPS.
module.exports = [
  {
    "type": "section",
    "items": [
      { "type": "heading", "defaultValue": "Look" },
      { "type": "select", "messageKey": "LAYOUT", "label": "Layout", "defaultValue": "0", "options": [{ "label": "Quiet", "value": "0" }, { "label": "Timeline", "value": "2" }, { "label": "Stack", "value": "3" }, { "label": "Solar", "value": "4" }] },
      { "type": "select", "messageKey": "STACK_SIDE", "label": "Date and weather column", "defaultValue": "0", "options": [{ "label": "Right", "value": "0" }, { "label": "Left", "value": "1" }] },
      { "type": "select", "messageKey": "THEME", "label": "Mode", "defaultValue": "0", "options": THEME_OPTIONS },
      { "type": "input", "messageKey": "LIGHT_FROM", "label": "Light from", "defaultValue": "06:00", "attributes": { "type": "time" } },
      { "type": "input", "messageKey": "DARK_FROM", "label": "Dark from", "defaultValue": "23:00", "attributes": { "type": "time" } },
      { "type": "select", "messageKey": "PRESET", "label": "Colour scheme", "defaultValue": "0", "options": PRESET_OPTIONS },
      { "type": "color", "messageKey": "DAY_BG", "label": "Day background", "defaultValue": "0xFFFFFF", "sunlight": true, "layout": "COLOR" },
      { "type": "color", "messageKey": "DAY_FG", "label": "Day digits", "defaultValue": "0x000000", "sunlight": true, "layout": "COLOR" },
      { "type": "color", "messageKey": "NIGHT_BG", "label": "Night background", "defaultValue": "0x000000", "sunlight": true, "layout": "COLOR" },
      { "type": "color", "messageKey": "NIGHT_FG", "label": "Night digits", "defaultValue": "0xFFAA00", "sunlight": true, "layout": "COLOR" },
      { "type": "toggle", "messageKey": "ACCENT_AUTO", "label": "Automatic accent", "defaultValue": true },
      { "type": "color", "messageKey": "ACCENT", "label": "Accent", "defaultValue": "0xFF5500", "sunlight": true, "layout": "COLOR" },
      { "type": "toggle", "messageKey": "DIVIDERS", "label": "Separator lines", "defaultValue": true },
      { "type": "toggle", "messageKey": "GHOSTS", "label": "Unlit segments", "defaultValue": true },
      { "type": "toggle", "messageKey": "TIME_BOLD", "label": "Bold time", "defaultValue": false },
      { "type": "toggle", "messageKey": "DATE_BOLD", "label": "Bold date", "defaultValue": true },
      { "type": "toggle", "messageKey": "SUN_BOLD", "label": "Bold sun countdown", "defaultValue": false },
      { "type": "toggle", "messageKey": "WX_BOLD", "label": "Bold temperature", "defaultValue": false }
    ]
  },
  {
    "type": "section",
    "items": [
      { "type": "heading", "defaultValue": "Content" },
      { "type": "select", "messageKey": "DATE_STYLE", "label": "Date lettering", "defaultValue": "4", "options": [{ "label": "14-segment LCD", "value": "4" }, { "label": "Dot matrix 5 x 7", "value": "1" }, { "label": "Bold dots", "value": "2" }, { "label": "Dots + LCD day number", "value": "3" }, { "label": "Gothic", "value": "0" }] },
      { "type": "toggle", "messageKey": "STACK_SUN", "label": "Sun line", "defaultValue": true },
      { "type": "toggle", "messageKey": "TIME24", "label": "24 hour clock", "defaultValue": true },
      { "type": "toggle", "messageKey": "DATE_MDY", "label": "Month before day", "defaultValue": true }
    ]
  },
  {
    "type": "section",
    "items": [
      { "type": "heading", "defaultValue": "Weather" },
      { "type": "toggle", "messageKey": "UNITS", "label": "Fahrenheit", "defaultValue": false },
      { "type": "select", "messageKey": "READING", "label": "Extra reading", "defaultValue": "0",
        "options": [{ "label": "None", "value": "0" }].concat(READINGS, [{ "label": "Three side by side", "value": "6" }]) },
      { "type": "select", "messageKey": "SLOT1", "label": "Left", "defaultValue": "1", "options": READINGS },
      { "type": "select", "messageKey": "SLOT2", "label": "Middle", "defaultValue": "4", "options": READINGS },
      { "type": "select", "messageKey": "SLOT3", "label": "Right", "defaultValue": "2", "options": READINGS },
      { "type": "select", "messageKey": "WIND_UNIT", "label": "Wind unit", "defaultValue": "0",
        "options": [{ "label": "km/h", "value": "0" }, { "label": "mph", "value": "1" }, { "label": "m/s", "value": "2" }] },
      { "type": "select", "messageKey": "WX_SOURCE", "label": "Source", "defaultValue": "0",
        "options": [ { "label": "Open-Meteo", "value": "0" }, { "label": "Same as the Weather app", "value": "1" } ],
        "description": "Same as the Weather app: the temperature and sky from the weather provider set on your watch, such as Aura AEMET, for your first weather location. Open-Meteo adds the rest for that same place. If the provider has nothing for it, Open-Meteo is used with the location below. If that first location is your current position and you have picked a city below, the city wins and Open-Meteo is used." },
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
      { "type": "text", "defaultValue": "Inspired by the Casio CGW-50 Cosmo Phase. An independent, non-commercial tribute, not affiliated with or endorsed by Casio." },
      { "type": "text", "defaultValue": "Digit rendering adapted from PT2-LCD221 by Kicou (MIT). Segment shapes from the 7-Segment font by Jan Bobrowski and DSEG14 by Keshikan (SIL OFL 1.1). Weather icons by Erik Flowers (SIL OFL 1.1). Weather data by Open-Meteo.com (CC BY 4.0). Air quality from the Copernicus Atmosphere Monitoring Service (CAMS)." }
    ]
  },
  {
    "type": "section",
    "items": [
      { "type": "text", "defaultValue": "Aura LCD v" + pkg.version,
        "attributes": { "style": "text-align:center;color:#8aa0b6;font-size:12px;" } }
    ]
  },
  { "type": "submit", "defaultValue": "Save" }
];
