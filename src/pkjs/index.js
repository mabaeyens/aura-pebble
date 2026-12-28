// Aura Essential PebbleKit JS: Clay settings + Open-Meteo weather bridge.
// The watch has no internet; this runs on the phone, fetches weather, and pushes
// temperature + WMO weather code to the watch over AppMessage. Open-Meteo needs
// no API key, which keeps this free for anyone installing the face.

var Clay = require('pebble-clay');
var clayConfig = require('./config');
var clayCustom = require('./clay-custom');
var phone = require('./phone');
var phoneWeather = require('./phone-weather');

var clay = new Clay(clayConfig, clayCustom);

function settings() {
  try { return JSON.parse(localStorage.getItem('clay-settings')) || {}; }
  catch (e) { return {}; }
}

var REFRESH_MS = 30 * 60 * 1000;
var AQI_MS = 60 * 60 * 1000;   // the model is hourly, so there is nothing newer to ask for
var SENT_KEY = 'wx-sent';      // when the watch last acknowledged the weather
var AQI_KEY = 'aqi';           // the last air quality reading, with its place and time
// Slot kinds that show the weather, as config.js and the watch number them.
var WEATHER = 5, RAIN = 7, UV = 8, AQI = 9, WIND = 10, GUSTS = 11;
var WIND_FACTOR = [1, 0.621371, 1 / 3.6];   // km/h to the chosen unit: km/h, mph, m/s

// A failed refresh keeps the last good reading on the watch instead of blanking it.
function sendError() { console.log('weather refresh failed'); }

function slots(s) {
  return [s.SLOT1, s.SLOT2, s.SLOT3].map(Number);
}

function shows(s, kind) { return slots(s).indexOf(kind) >= 0; }

// Nothing is fetched, and no location asked for, unless a slot shows the weather.
function weatherShown(s) {
  return slots(s).some(function (kind) { return kind === WEATHER || (kind >= RAIN && kind <= GUSTS); });
}

function number(value) { return typeof value === 'number' ? Math.round(value) : -1; }

// w: temp in the chosen unit, WMO code, and whatever else is known: rain (%), uv,
// aqi, wind and gusts (km/h), dir (degrees the wind comes from).
function send(w) {
  var factor = WIND_FACTOR[+settings().WIND_UNIT || 0];
  var wind = function (kmh) { return typeof kmh === 'number' ? Math.round(kmh * factor) : -1; };
  Pebble.sendAppMessage({
    'WX_TEMP': Math.round(w.temp),
    'WX_CODE': w.code | 0,
    'WX_RAIN': number(w.rain),
    'WX_UV': number(w.uv),
    'WX_AQI': number(w.aqi),
    'WX_WIND': wind(w.wind),
    'WX_GUSTS': wind(w.gusts),
    'WX_DIR': typeof w.dir === 'number' ? Math.round(w.dir + 180) % 360 : -1,
    'WX_OK': 1
  }, function () {
    localStorage.setItem(SENT_KEY, String(Date.now()));
  });
}

function getJson(url, done, failed) {
  var xhr = new XMLHttpRequest();
  xhr.timeout = 15000;
  xhr.onload = function () {
    var data;
    try { data = JSON.parse(xhr.responseText); } catch (e) { failed(); return; }
    if (xhr.status < 200 || xhr.status >= 300) { failed(); return; }
    done(data);
  };
  xhr.onerror = xhr.ontimeout = failed;
  xhr.open('GET', url);
  xhr.send();
}

// Calls done with the place to use, rounded to about 1 km so that no more is shared.
function withPlace(done, failed) {
  var s = settings();
  var lat = parseFloat(s.LAT), lon = parseFloat(s.LON);
  var use = function (a, b) { done(Number(a).toFixed(2), Number(b).toFixed(2)); };
  // USE_GPS defaults on when unset. Off means use the searched city / manual
  // coordinates, which the typeahead fills into LAT/LON (CITY is display only).
  var useGps = (s.USE_GPS === undefined) ? true : s.USE_GPS;
  if (!useGps && !isNaN(lat) && !isNaN(lon)) { use(lat, lon); return; }
  navigator.geolocation.getCurrentPosition(        // else the phone's GPS
    function (pos) { use(pos.coords.latitude, pos.coords.longitude); },
    failed,
    { timeout: 15000, maximumAge: 600000 }
  );
}

// The European air quality index, only when a slot shows it, and at most hourly
// for a place. `done` gets -1 when it is not wanted or not to be had.
function airQuality(lat, lon, done) {
  if (!shows(settings(), AQI)) { done(-1); return; }
  var place = lat + ',' + lon, last = null;
  try { last = JSON.parse(localStorage.getItem(AQI_KEY)); } catch (e) {}
  if (last && last.place === place && Date.now() - last.at >= 0 && Date.now() - last.at < AQI_MS) { done(last.value); return; }
  getJson('https://air-quality-api.open-meteo.com/v1/air-quality?latitude=' + lat + '&longitude=' + lon + '&current=european_aqi',
    function (d) {
      var value = d.current && d.current.european_aqi;
      if (typeof value !== 'number') { done(-1); return; }
      localStorage.setItem(AQI_KEY, JSON.stringify({ place: place, at: Date.now(), value: value }));
      done(value);
    },
    function () { done(-1); });
}

function forecast(lat, lon, fields, done, failed) {
  var unit = settings().UNITS ? '&temperature_unit=fahrenheit' : '';
  getJson('https://api.open-meteo.com/v1/forecast?latitude=' + lat + '&longitude=' + lon +
          '&current=' + fields.join(',') + unit,
    function (d) { if (d.current) { done(d.current); } else { failed(); } }, failed);
}

function openMeteo() {
  var s = settings();
  var fields = ['temperature_2m', 'weather_code'];
  if (shows(s, RAIN)) { fields.push('precipitation_probability'); }
  if (shows(s, UV)) { fields.push('uv_index'); }
  if (shows(s, WIND)) { fields.push('wind_speed_10m', 'wind_direction_10m'); }
  if (shows(s, GUSTS)) { fields.push('wind_gusts_10m'); }
  withPlace(function (lat, lon) {
    forecast(lat, lon, fields, function (c) {
      airQuality(lat, lon, function (aqi) {
        send({
          temp: c.temperature_2m, code: c.weather_code, rain: c.precipitation_probability,
          uv: c.uv_index, aqi: aqi, wind: c.wind_speed_10m, gusts: c.wind_gusts_10m, dir: c.wind_direction_10m
        });
      });
    }, sendError);
  }, sendError);
}

// The phone's weather has no gusts and no air quality: those still come from Open-Meteo.
function fillAndSend(reading) {
  var s = settings();
  if (!shows(s, GUSTS) && !shows(s, AQI)) { send(reading); return; }
  withPlace(function (lat, lon) {
    airQuality(lat, lon, function (aqi) {
      reading.aqi = aqi;
      if (!shows(s, GUSTS)) { send(reading); return; }
      forecast(lat, lon, ['wind_gusts_10m'], function (c) {
        reading.gusts = c.wind_gusts_10m;
        send(reading);
      }, function () { send(reading); });
    });
  }, function () { send(reading); });
}

function fromPhone(s) { return String(s.WX_SOURCE) === '1'; }

function locateAndFetch() {
  var s = settings();
  if (!weatherShown(s)) { return; }
  if (fromPhone(s)) { phoneWeather.refresh(); return; }
  openMeteo();
}

// Subscribes to the phone's weather when the settings ask for it.
function startPhoneWeather() {
  var s = settings();
  if (!weatherShown(s) || !fromPhone(s)) { phoneWeather.stop(); return; }
  phoneWeather.start({
    fahrenheit: !!s.UNITS,
    onReading: function (r) {
      console.log('phone weather: ' + r.temp + ' degrees, code ' + r.code);
      fillAndSend({ temp: r.temp, code: r.code, rain: r.rain, uv: r.uv, wind: r.wind, dir: r.dir });
    },
    onNothing: openMeteo
  });
}

Pebble.addEventListener('ready', function () {
  // The face restarts after every visit to the menu, so skip the fetch while the
  // last weather is fresh. A watch that has lost it asks for one itself.
  var age = Date.now() - Number(localStorage.getItem(SENT_KEY) || 0);
  startPhoneWeather();   // sends as soon as the phone answers
  if (!fromPhone(settings()) && (age < 0 || age >= REFRESH_MS)) { locateAndFetch(); }
  setInterval(locateAndFetch, REFRESH_MS);
  phone.start(settings());
});

// Saving the settings fetches right away, so a new weather slot, city or unit doesn't wait.
// Clay stores the settings in its own handler, registered first; the delay lets it send them.
Pebble.addEventListener('webviewclosed', function (e) {
  if (e && e.response) {
    localStorage.removeItem(SENT_KEY);   // new settings: the last weather no longer counts
    setTimeout(function () {
      startPhoneWeather();
      locateAndFetch();
      phone.start(settings());
    }, 2000);
  }
});

// The watch messages us to ask for weather.
Pebble.addEventListener('appmessage', function () {
  locateAndFetch();
});
