// Temperature and condition from the weather provider chosen in the Pebble app (for
// example the Aura AEMET plugin), instead of Open-Meteo. Uses the first of the
// user's weather locations. Without a usable answer the caller falls back.

var WAIT_MS = 20 * 1000;   // how long the phone gets before Open-Meteo is used

// Pebble's condition codes as the WMO codes the watch already draws.
var WMO = {
  sun: 0, partly_cloudy: 2, cloudy: 3, light_rain: 61, heavy_rain: 65,
  light_snow: 71, heavy_snow: 75, rain_and_snow: 66
};

var subscription = null;
var reading = null;     // the last usable answer
var waiting = null;     // timer for the first one
var onReading = null;
var onNothing = null;

function textOf(property) {
  var text = property && (property.longText || property.shortText);
  return text ? String(text.text) : '';
}

function valueOf(property) {
  var n = property && property.numericValue;
  return n && typeof n.value === 'number' ? n.value : undefined;
}

function kmh(property) {
  var value = valueOf(property);
  if (value === undefined) { return undefined; }
  var unit = String(property.numericValue.unit);
  return unit === 'mph' ? value / 0.621371 : unit === 'm/s' ? value * 3.6 : value;
}

/** {temp, code} in the face's unit, plus rain, uv, wind (km/h) and dir where given;
 *  null if the instance lacks the temperature or the condition. */
function parse(data, fahrenheit) {
  var p = data && data.instances && data.instances[0] && data.instances[0].properties;
  var temperature = p && p.temperature && p.temperature.numericValue;
  if (!temperature) { return null; }
  var code = WMO[textOf(p.condition_code)];
  // There is no code for thunderstorm or fog, so those come from the wording.
  var words = textOf(p.condition);
  if (/thunder|storm|tormenta/i.test(words)) { code = 95; }
  else if (/fog|niebla/i.test(words)) { code = 45; }
  if (code === undefined) { return null; }
  var temp = temperature.value;
  var inF = String(temperature.unit).indexOf('F') >= 0;
  if (inF && !fahrenheit) { temp = (temp - 32) * 5 / 9; }
  if (!inF && fahrenheit) { temp = temp * 9 / 5 + 32; }
  return {
    temp: Math.round(temp), code: code, rain: valueOf(p.precipitation), uv: valueOf(p.uv_index),
    wind: kmh(p.wind_speed), dir: valueOf(p.wind_direction)
  };
}

function stop() {
  if (subscription) { subscription.unsubscribe(); }
  if (waiting) { clearTimeout(waiting); }
  subscription = null;
  waiting = null;
  reading = null;
}

/** options: {fahrenheit, onReading(reading), onNothing()} */
function start(options) {
  stop();
  onReading = options.onReading;
  onNothing = options.onNothing;
  if (!Pebble.subscribeToSource) { onNothing(); return; }
  waiting = setTimeout(function () { waiting = null; onNothing(); }, WAIT_MS);
  function settle(next) {
    reading = next;
    if (waiting) { clearTimeout(waiting); waiting = null; }
    if (reading) { onReading(reading); } else { onNothing(); }
  }
  subscription = Pebble.subscribeToSource({
    category: 'weather',
    item: 'location',
    properties: ['temperature', 'condition_code', 'condition', 'precipitation', 'uv_index',
                 'wind_speed', 'wind_direction'],
    onData: function (data) { settle(parse(data, options.fahrenheit)); },
    onError: function (error) {
      console.log('phone weather: ' + error.code);
      settle(null);
    }
  });
}

/** Sends the last answer again, or falls back; waits if the first is still coming. */
function refresh() {
  if (waiting) { return; }
  if (reading) { onReading(reading); } else if (onNothing) { onNothing(); }
}

module.exports = { start: start, stop: stop, refresh: refresh, parse: parse };
