// AEMET municipal forecasts shaped into Pebble's weather/location instance. Pure functions:
// no network, no storage, and the clock is passed in.

var HOUR_MS = 3600 * 1000;
var DAY_MS = 24 * HOUR_MS;
var HOURS = 48;
var DAYS = 7;
var MAX_KM = 30;

// ---------------------------------------------------------------- places

/**
 * The INE code of the municipality nearest to a point, or '' when none is within MAX_KM, which
 * covers everywhere outside Spain. `table` is "ine,lat,lon;..." as build.js writes it.
 */
function nearestINE(table, lat, lon) {
  var kx = Math.cos(lat * Math.PI / 180);
  var best = '';
  var bestD = Math.pow(MAX_KM / 111.2, 2);
  var rows = table.split(';');
  for (var i = 0; i < rows.length; i++) {
    var row = rows[i].split(',');
    var dlat = row[1] - lat;
    var dlon = (row[2] - lon) * kx;
    var d = dlat * dlat + dlon * dlon;
    if (d < bestD) { bestD = d; best = row[0]; }
  }
  return best;
}

// ---------------------------------------------------------------- time

function lastSunday(year, month) {
  var end = new Date(Date.UTC(year, month + 1, 0));
  return Date.UTC(year, month, end.getUTCDate() - end.getUTCDay(), 1);
}

/** Minutes east of UTC at `ms` for a municipality: the Canaries (INE 35, 38) run an hour behind. */
function offsetMinutes(ine, ms) {
  var year = new Date(ms).getUTCFullYear();
  var summer = ms >= lastSunday(year, 2) && ms < lastSunday(year, 9);
  var canary = /^(35|38)/.test(ine);
  return (canary ? 0 : 60) + (summer ? 60 : 0);
}

// ---------------------------------------------------------------- sky

var SKY = {
  sun: ['Sunny', 'Clear'],
  partly_cloudy: ['Partly', 'Partly cloudy'],
  cloudy: ['Cloudy', 'Cloudy'],
  fog: ['Fog', 'Fog', 'cloudy'],
  haze: ['Haze', 'Haze', 'cloudy'],
  light_rain: ['Showers', 'Light rain'],
  heavy_rain: ['Rain', 'Rain'],
  storm: ['Storm', 'Thunderstorm', 'heavy_rain'],
  light_snow: ['Snow', 'Light snow'],
  heavy_snow: ['Snow', 'Snow'],
  unknown: ['--', 'Unknown'],
};

/** AEMET's estadoCielo code ('n' suffix at night) to a key of SKY. */
function skyOf(value) {
  var n = parseInt(value, 10);
  if (n === 11) return 'sun';
  if (n === 12 || n === 13 || n === 17) return 'partly_cloudy';
  if (n >= 14 && n <= 16) return 'cloudy';
  if (n === 81 || n === 82) return 'fog';
  if (n === 83) return 'haze';
  if (n === 23 || n === 24 || (n >= 43 && n <= 46) || (n >= 61 && n <= 64)) return 'light_rain';
  if (n === 25 || n === 26) return 'heavy_rain';
  if (n >= 51 && n <= 54) return 'storm';
  if (n === 33 || n === 34 || (n >= 71 && n <= 74)) return 'light_snow';
  if (n === 35 || n === 36) return 'heavy_snow';
  return 'unknown';
}

/** The condition code Pebble knows: it has none for fog, haze or storms. */
function codeOf(sky) { return SKY[sky][2] || sky; }

// ---------------------------------------------------------------- values

/** A number, or null for AEMET's empty strings and "Ip" (inappreciable). */
function num(value) {
  if (value === null || value === undefined || value === '') return null;
  var n = Number(value);
  return isNaN(n) ? null : n;
}

/** An hourly {value, periodo} list by hour of day. */
function byHour(list) {
  var out = {};
  (list || []).forEach(function (e) { out[parseInt(e.periodo, 10)] = e.value; });
  return out;
}

/** A {value, periodo: "0814"} list (blocks of hours, the last one wrapping midnight) by hour. */
function byBlock(list) {
  var out = {};
  (list || []).forEach(function (e) {
    var from = parseInt(String(e.periodo).slice(0, 2), 10);
    var to = parseInt(String(e.periodo).slice(2, 4), 10);
    if (to <= from) to += 24;
    for (var h = from; h < to; h++) if (h < 24) out[h] = e.value;
  });
  return out;
}

/** Wind and gust are separate entries with the same hour: the one with velocidad is the wind. */
function windByHour(list) {
  var out = {};
  (list || []).forEach(function (e) {
    if (!e.velocidad) return;
    var speed = Array.isArray(e.velocidad) ? e.velocidad[0] : e.velocidad;
    var dir = Array.isArray(e.direccion) ? e.direccion[0] : e.direccion;
    out[parseInt(e.periodo, 10)] = { speed: num(speed), dir: dir };
  });
  return out;
}

var COMPASS = { N: 0, NE: 45, E: 90, SE: 135, S: 180, SO: 225, O: 270, NO: 315 };

function dayOf(days, date) {
  for (var i = 0; i < days.length; i++) {
    if (String(days[i].fecha).slice(0, 10) === date) return i;
  }
  return -1;
}

/** The daily product's daytime sky, falling back to whichever block still has one. */
function daySky(blocks) {
  var order = ['12-24', '00-24', '12-18', '06-12', '18-24'];
  var filled = (blocks || []).filter(function (b) { return b.value; });
  for (var i = 0; i < order.length; i++) {
    for (var j = 0; j < filled.length; j++) {
      if (filled[j].periodo === order[i]) return skyOf(filled[j].value);
    }
  }
  return filled.length ? skyOf(filled[0].value) : 'unknown';
}

function maxOf(blocks) {
  var values = (blocks || []).map(function (b) { return num(b.value); })
    .filter(function (v) { return v !== null; });
  return values.length ? Math.max.apply(null, values) : null;
}

// ---------------------------------------------------------------- shapes

function degrees(celsius, unit) {
  if (celsius === null) return null;
  return Math.round(unit === '°F' ? celsius * 9 / 5 + 32 : celsius) + unit;
}

function windText(kmh, unit) {
  var factor = { 'km/h': 1, mph: 0.621371, knots: 0.539957, 'm/s': 1 / 3.6 }[unit];
  return factor ? Math.round(kmh * factor) + ' ' + unit : Math.round(kmh) + ' km/h';
}

function temperature(celsius, unit) {
  var text = degrees(celsius, unit);
  return { numericValue: { value: celsius, unit: '°C' }, shortText: { text: text }, longText: { text: text } };
}

function percent(value) {
  return { numericValue: { value: value, unit: '%', min: 0, max: 100 }, shortText: { text: Math.round(value) + '%' } };
}

function series(startMs, stepMs, shapes) {
  shapes.start = startMs / 1000;
  shapes.stepSec = stepMs / 1000;
  return { series: shapes };
}

function degreeSeries(start, step, values, unit) {
  return series(start, step, {
    numericValue: { values: values, unit: '°C' },
    shortText: { values: values.map(function (v) { return degrees(v, unit); }) },
  });
}

function skySeries(start, step, skies) {
  return {
    text: series(start, step, {
      shortText: { values: skies.map(function (s) { return s && SKY[s][0]; }) },
      longText: { values: skies.map(function (s) { return s && SKY[s][1]; }) },
    }),
    code: series(start, step, { longText: { values: skies.map(function (s) { return s && codeOf(s); }) } }),
  };
}

// ---------------------------------------------------------------- instance

/**
 * One weather/location instance, or null when the forecast no longer covers today.
 * `forecast` is { daily, hourly } as AEMET serves them; `place` is { id, name, ine };
 * `units` is { temperature, wind }.
 */
function shape(forecast, place, units, now) {
  var offset = offsetMinutes(place.ine, now);
  var local = new Date(now + offset * 60000);
  var date = local.toISOString().slice(0, 10);
  var hour = local.getUTCHours();
  var midnight = Date.parse(date + 'T00:00:00Z') - offset * 60000;

  var dailyDays = forecast.daily[0].prediccion.dia;
  var hourlyDays = forecast.hourly[0].prediccion.dia;
  var today = dayOf(dailyDays, date);
  if (today < 0) return null;

  // 48 hours from local midnight, null where the hourly product has nothing.
  var hours = [];
  var sun = [];
  for (var d = 0; d < DAYS; d++) {
    var iso = new Date(Date.parse(date + 'T00:00:00Z') + d * DAY_MS).toISOString().slice(0, 10);
    var at = dayOf(hourlyDays, iso);
    var day = at < 0 ? {} : hourlyDays[at];
    sun.push({ rise: clock(iso, day.orto, offset), set: clock(iso, day.ocaso, offset) });
    if (d > 1) continue;
    var temp = byHour(day.temperatura);
    var feels = byHour(day.sensTermica);
    var humidity = byHour(day.humedadRelativa);
    var sky = byHour(day.estadoCielo);
    var rain = byHour(day.precipitacion);
    var chance = byBlock(day.probPrecipitacion);
    var wind = windByHour(day.vientoAndRachaMax || day.viento);
    for (var h = 0; h < 24; h++) {
      hours.push({
        temp: num(temp[h]), feels: num(feels[h]), humidity: num(humidity[h]),
        sky: sky[h] ? skyOf(sky[h]) : null,
        rain: rain[h] === 'Ip' ? 0 : num(rain[h]),
        chance: num(chance[h]), wind: wind[h] || null,
      });
    }
  }

  // The current hour, or the first one after it that the forecast still has.
  var current = null;
  for (var i = hour; i < HOURS && !current; i++) if (hours[i].temp !== null) current = hours[i];
  if (!current) return null;

  var week = dailyDays.slice(today, today + DAYS).map(function (dd) {
    var t = dd.temperatura || {};
    return {
      high: num(t.maxima), low: num(t.minima), sky: daySky(dd.estadoCielo),
      chance: maxOf(dd.probPrecipitacion), uv: num(dd.uvMax),
    };
  });
  var first = week[0];
  var unit = units.temperature;
  var nowSky = current.sky || first.sky;

  var properties = {
    name: { shortText: { text: place.name } },
    temperature: temperature(current.temp, unit),
    condition: { shortText: { text: SKY[nowSky][0] }, longText: { text: SKY[nowSky][1] } },
    condition_code: { longText: { text: codeOf(nowSky) } },
    utc_offset: { numericValue: { value: offset, unit: 'min' } },
  };
  if (current.feels !== null) properties.feels_like = temperature(current.feels, unit);
  if (first.high !== null) properties.high = temperature(first.high, unit);
  if (first.low !== null) properties.low = temperature(first.low, unit);
  if (first.uv !== null) {
    properties.uv_index = { numericValue: { value: first.uv, min: 0, max: 11 }, shortText: { text: String(first.uv) } };
  }
  if (current.chance !== null) properties.precipitation = percent(current.chance);
  if (current.humidity !== null) properties.humidity = percent(current.humidity);
  if (current.wind && current.wind.speed !== null) {
    properties.wind_speed = {
      numericValue: { value: current.wind.speed, unit: 'km/h' },
      shortText: { text: windText(current.wind.speed, units.wind) },
    };
    if (COMPASS[current.wind.dir] !== undefined) {
      properties.wind_direction = { numericValue: { value: COMPASS[current.wind.dir], unit: '°', min: 0, max: 360 } };
    }
  }
  if (sun[0].rise !== null) properties.sunrise = { timestamp: { value: sun[0].rise } };
  if (sun[0].set !== null) properties.sunset = { timestamp: { value: sun[0].set } };

  var chances = hours.map(function (x) { return x.chance; });
  var amounts = hours.map(function (x) { return x.rain; });
  var hourSky = skySeries(midnight, HOUR_MS, hours.map(function (x) { return x.sky; }));
  properties.hourly_temperature = degreeSeries(midnight, HOUR_MS, hours.map(function (x) { return x.temp; }), unit);
  properties.hourly_condition = hourSky.text;
  properties.hourly_condition_code = hourSky.code;
  properties.hourly_precipitation = series(midnight, HOUR_MS, { numericValue: { values: chances, unit: '%', min: 0, max: 100 } });
  properties.hourly_precipitation_amount = series(midnight, HOUR_MS, { numericValue: { values: amounts, unit: 'mm', min: 0 } });

  var daySkies = skySeries(midnight, DAY_MS, week.map(function (x) { return x.sky; }));
  properties.daily_high = degreeSeries(midnight, DAY_MS, week.map(function (x) { return x.high; }), unit);
  properties.daily_low = degreeSeries(midnight, DAY_MS, week.map(function (x) { return x.low; }), unit);
  properties.daily_condition = daySkies.text;
  properties.daily_condition_code = daySkies.code;
  properties.daily_precipitation = series(midnight, DAY_MS, {
    numericValue: { values: week.map(function (x) { return x.chance; }), unit: '%', min: 0, max: 100 },
  });
  properties.daily_sunrise = series(midnight, DAY_MS, { timestamp: { values: sun.slice(0, week.length).map(function (s) { return s.rise; }) } });
  properties.daily_sunset = series(midnight, DAY_MS, { timestamp: { values: sun.slice(0, week.length).map(function (s) { return s.set; }) } });

  return { instanceId: place.id, properties: properties };
}

/** A local "HH:MM" on a date as epoch seconds, or null. */
function clock(date, hhmm, offset) {
  if (!hhmm) return null;
  return Date.parse(date + 'T' + hhmm + ':00Z') / 1000 - offset * 60;
}
