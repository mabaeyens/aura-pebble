// Aura Essential PebbleKit JS: Clay settings + Open-Meteo weather bridge.
// The watch has no internet; this runs on the phone, fetches weather, and pushes
// temperature + WMO weather code to the watch over AppMessage. Open-Meteo needs
// no API key, which keeps this free for anyone installing the face.

var Clay = require('pebble-clay');
var clayConfig = require('./config');
var clayCustom = require('./clay-custom');
var phone = require('./phone');

var clay = new Clay(clayConfig, clayCustom);

function settings() {
  try { return JSON.parse(localStorage.getItem('clay-settings')) || {}; }
  catch (e) { return {}; }
}

var REFRESH_MS = 30 * 60 * 1000;
var SENT_KEY = 'wx-sent';   // when the watch last acknowledged the weather

// A failed refresh keeps the last good reading on the watch instead of blanking it.
function sendError() { console.log('weather refresh failed'); }

function fetchWeather(lat, lon) {
  var s = settings();
  var unit = s.UNITS ? '&temperature_unit=fahrenheit' : '';
  // Two decimals (about 1 km) is plenty for weather and shares less than the exact GPS fix.
  var url = 'https://api.open-meteo.com/v1/forecast?latitude=' + Number(lat).toFixed(2) +
            '&longitude=' + Number(lon).toFixed(2) + '&current=temperature_2m,weather_code' + unit;
  var xhr = new XMLHttpRequest();
  xhr.timeout = 15000;
  xhr.onload = function () {
    try {
      var d = JSON.parse(xhr.responseText);
      Pebble.sendAppMessage({
        'WX_TEMP': Math.round(d.current.temperature_2m),
        'WX_CODE': d.current.weather_code | 0,
        'WX_OK': 1
      }, function () {
        localStorage.setItem(SENT_KEY, String(Date.now()));
      });
    } catch (e) { sendError(); }
  };
  xhr.onerror = function () { sendError(); };
  xhr.ontimeout = function () { sendError(); };
  xhr.open('GET', url);
  xhr.send();
}

// Nothing is fetched, and no location asked for, unless a slot shows the weather.
function weatherShown(s) {
  return [s.SLOT1, s.SLOT2, s.SLOT3].some(function (v) { return String(v) === '5'; });
}

function locateAndFetch() {
  var s = settings();
  if (!weatherShown(s)) { return; }
  var lat = parseFloat(s.LAT), lon = parseFloat(s.LON);
  // USE_GPS defaults on when unset. Off means use the searched city / manual
  // coordinates, which the typeahead fills into LAT/LON (CITY is display only).
  var useGps = (s.USE_GPS === undefined) ? true : s.USE_GPS;
  if (!useGps && !isNaN(lat) && !isNaN(lon)) {
    fetchWeather(lat, lon);
    return;
  }
  navigator.geolocation.getCurrentPosition(        // else the phone's GPS
    function (pos) { fetchWeather(pos.coords.latitude, pos.coords.longitude); },
    function () { sendError(); },
    { timeout: 15000, maximumAge: 600000 }
  );
}

Pebble.addEventListener('ready', function () {
  // The face restarts after every visit to the menu, so skip the fetch while the
  // last weather is fresh. A watch that has lost it asks for one itself.
  var age = Date.now() - Number(localStorage.getItem(SENT_KEY) || 0);
  if (age < 0 || age >= REFRESH_MS) { locateAndFetch(); }
  setInterval(locateAndFetch, REFRESH_MS);
  phone.start(settings());
});

// Saving the settings fetches right away, so a new weather slot, city or unit doesn't wait.
// Clay stores the settings in its own handler, registered first; the delay lets it send them.
Pebble.addEventListener('webviewclosed', function (e) {
  if (e && e.response) {
    localStorage.removeItem(SENT_KEY);   // new settings: the last weather no longer counts
    setTimeout(function () {
      locateAndFetch();
      phone.start(settings());
    }, 2000);
  }
});

// The watch messages us to ask for weather.
Pebble.addEventListener('appmessage', function () {
  locateAndFetch();
});
