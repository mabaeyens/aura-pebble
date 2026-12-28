// The weather provider chosen in the Pebble app (for example the Aura AEMET plugin), laid over
// the Open-Meteo answer: temperature, sky, high and low, and hour by hour where it has them,
// for the user's first weather location, and says where that is so Open-Meteo can be asked about
// the same place. Everything it lacks stays as Open-Meteo sent it; with no usable answer for that
// location nothing changes and the face keeps its own.

var WAIT_MS = 20 * 1000;   // how long a fetch waits for the first answer

// Pebble's condition codes as the WMO codes the watch already draws.
var WMO = {
  sun: 0, partly_cloudy: 2, cloudy: 3, light_rain: 61, heavy_rain: 65,
  light_snow: 71, heavy_snow: 75, rain_and_snow: 66
};

var subscriptions = [];
var answer;              // the provider's last data; null if it failed, undefined until known
var places;              // the user's weather locations, likewise
var reading = null;      // what the two make together
var settled = false;     // that has been worked out once, or time ran out
var waiting = [];        // fetches held until then
var timer = null;
var changed = null;

function textOf(text) { return text ? String(text.text !== undefined ? text.text : text) : ''; }

function numberOf(property) {
  var n = property && property.numericValue;
  return n && typeof n.value === 'number' ? n : null;
}

// There is no condition code for thunderstorm or fog, so those come from the wording.
function wmo(code, words) {
  if (/thunder|tormenta/i.test(words) || (/storm/i.test(words) && !/snow|sand|dust/i.test(words))) { return 95; }
  if (/fog|niebla/i.test(words)) { return 45; }
  return WMO[code];
}

/** A series property as {start, step, values, unit}, or null. */
function series(property, kind) {
  var s = property && property.series, part = s && s[kind];
  if (!part || !part.values || !s.stepSec) { return null; }
  return { start: s.start, step: s.stepSec, values: part.values, unit: part.unit };
}

function at(s, time) {
  if (!s) { return undefined; }
  var i = Math.floor((time - s.start) / s.step);
  return i >= 0 && i < s.values.length && s.values[i] !== null ? s.values[i] : undefined;
}

/** What the face can use from an answer; null without a temperature. An unknown sky stays undefined. */
function parse(data, id) {
  var found = ((data && data.instances) || []).filter(function (i) { return id === undefined || i.instanceId === id; });
  var p = found[0] && found[0].properties;
  var temp = p && numberOf(p.temperature);
  if (!temp) { return null; }
  var code = wmo(textOf(p.condition_code && p.condition_code.longText),
                 textOf(p.condition && (p.condition.longText || p.condition.shortText)));
  return {
    temp: temp, code: code, high: numberOf(p.high), low: numberOf(p.low),
    wind: numberOf(p.wind_speed), dir: numberOf(p.wind_direction), rain: numberOf(p.precipitation),
    temps: series(p.hourly_temperature, 'numericValue'),
    codes: series(p.hourly_condition_code, 'longText'),
    words: series(p.hourly_condition, 'longText'),
    rains: series(p.hourly_precipitation, 'numericValue')
  };
}

function degrees(value, unit, fahrenheit) {
  var inF = String(unit).indexOf('F') >= 0;
  if (inF && !fahrenheit) { return (value - 32) * 5 / 9; }
  if (!inF && fahrenheit) { return value * 9 / 5 + 32; }
  return value;
}

// windUnit is the face's setting: 0 km/h, 1 mph, 2 m/s.
function speed(value, unit, windUnit) {
  var kmh = unit === 'mph' ? value / 0.621371 : unit === 'm/s' ? value * 3.6 :
            /^(kn|kt|knots?)$/i.test(unit) ? value * 1.852 : value;
  return windUnit === 1 ? kmh * 0.621371 : windUnit === 2 ? kmh / 3.6 : kmh;
}

/** Writes a reading into an Open-Meteo response. times holds the epoch seconds of its hours. */
function overlay(d, r, times, fahrenheit, windUnit) {
  if (!r) { return d; }
  var current = d.current, hourly = d.hourly || {};
  current.temperature_2m = degrees(r.temp.value, r.temp.unit, fahrenheit);
  if (r.code !== undefined) { current.weather_code = r.code; }
  if (r.wind && current.wind_speed_10m !== undefined) {
    current.wind_speed_10m = speed(r.wind.value, r.wind.unit, windUnit);
  }
  if (r.dir && current.wind_direction_10m !== undefined) { current.wind_direction_10m = r.dir.value; }
  if (r.high && d.daily.temperature_2m_max) {
    d.daily.temperature_2m_max[0] = degrees(r.high.value, r.high.unit, fahrenheit);
  }
  if (r.low && d.daily.temperature_2m_min) {
    d.daily.temperature_2m_min[0] = degrees(r.low.value, r.low.unit, fahrenheit);
  }
  if (r.rain && current.precipitation_probability !== undefined) {
    current.precipitation_probability = r.rain.value;
  }
  times.forEach(function (time, k) {
    var temp = at(r.temps, time);
    if (temp !== undefined && hourly.temperature_2m) {
      hourly.temperature_2m[k] = degrees(temp, r.temps.unit, fahrenheit);
    }
    var code = wmo(textOf(at(r.codes, time)), textOf(at(r.words, time)));
    if (code !== undefined && hourly.weather_code) { hourly.weather_code[k] = code; }
    var rain = at(r.rains, time);
    if (rain !== undefined && hourly.precipitation_probability) { hourly.precipitation_probability[k] = rain; }
  });
  // The provider gives the wind for now only: it goes on the hour that holds now.
  var now = Date.now() / 1000;
  times.forEach(function (time, k) {
    if (time > now || now - time >= 3600) { return; }
    if (r.wind && hourly.wind_speed_10m) { hourly.wind_speed_10m[k] = speed(r.wind.value, r.wind.unit, windUnit); }
    if (r.dir && hourly.wind_direction_10m) { hourly.wind_direction_10m[k] = r.dir.value; }
    if (r.rain && hourly.precipitation_probability && !r.rains) {
      hourly.precipitation_probability[k] = r.rain.value;
    }
  });
  return d;
}

/** {lat, lon, name}, {current: true} for the phone's own position, or null if it cannot be read. */
function placeOf(location) {
  var p = location && location.properties;
  if (!p) { return null; }
  if (p.current && p.current.boolean && p.current.boolean.value) { return { current: true }; }
  var lat = numberOf(p.latitude), lon = numberOf(p.longitude);
  var name = textOf(p.name && (p.name.shortText || p.name.longText));
  return lat && lon ? { lat: lat.value, lon: lon.value, name: name } : null;
}

// The reading is for the first weather location only: a provider that does not serve it (AEMET
// abroad) must not put the next city on the face.
function combine() {
  var first = places && places[0];
  var place = placeOf(first);
  var next = answer && place ? parse(answer, first.instanceId) : null;
  if (next) { next.place = place; }
  return next;
}

function release() {
  if (timer) { clearTimeout(timer); timer = null; }
  reading = combine();
  settled = true;
  waiting.splice(0).forEach(function (done) { done(reading); });
}

function update() {
  if (answer === undefined || places === undefined) { return; }
  if (!settled) { release(); return; }
  var next = combine();
  // news after the face was already served: fetch again
  if (JSON.stringify(next) === JSON.stringify(reading)) { return; }
  reading = next;
  if (changed) { changed(); }
}

function stop() {
  subscriptions.splice(0).forEach(function (s) { s.unsubscribe(); });
  if (timer) { clearTimeout(timer); }
  timer = null;
  answer = undefined;
  places = undefined;
  reading = null;
  settled = false;
  waiting = [];
}

function subscribe(category, item, properties, onData, onError) {
  subscriptions.push(Pebble.subscribeToSource({
    category: category, item: item, properties: properties, onData: onData,
    onError: function (error) {
      console.log(category + '/' + item + ': ' + error.code);
      onError();
    }
  }));
}

/** done(reading or null) once the phone has answered or had its time; onChange() on later news. */
function get(wanted, done, onChange) {
  if (!wanted || !Pebble.subscribeToSource) { stop(); done(null); return; }
  changed = onChange;
  if (settled) { done(reading); return; }
  waiting.push(done);
  if (subscriptions.length) { return; }
  timer = setTimeout(release, WAIT_MS);
  subscribe('preferences', 'weather_location', ['name', 'latitude', 'longitude', 'current'],
    function (data) { places = (data && data.instances) || []; update(); },
    function () { places = places || []; update(); });
  subscribe('weather', 'location',
    ['temperature', 'condition_code', 'condition', 'high', 'low', 'precipitation', 'wind_speed',
     'wind_direction', 'hourly_temperature', 'hourly_condition_code', 'hourly_condition',
     'hourly_precipitation'],
    function (data) { answer = data; update(); },
    function () { answer = answer || null; update(); });
}

module.exports = { get: get, stop: stop, parse: parse, overlay: overlay };
