// The plugin itself: places, the optional AEMET key, fetching and caching. Each request starts afresh,
// so everything kept between runs is in localStorage, and the key in secureStorage.

var BASE = 'https://opendata.aemet.es/opendata/api/prediccion/especifica/municipio/';
var KEY = 'aemet_key';
var FRESH_MS = HOUR_MS;
var STALE_MS = 12 * HOUR_MS;
var VALID_MS = 30 * 60 * 1000;
// AEMET allows 50 requests a minute per key, and the same key may also be in use by
// other apps, so the plugin keeps well below that.
var BUDGET = 30;
var RATE_BACKOFF_MS = 10 * 60 * 1000;
var KEY_BACKOFF_MS = HOUR_MS;
var LOCATIONS = { category: 'preferences', item: 'weather_location' };
var UNITS = { category: 'preferences', item: 'units' };

function fail(code, message) {
  var error = new Error(message);
  error.code = code;
  return error;
}

function stored(name) {
  try { return JSON.parse(localStorage.getItem(name)); } catch (e) { return null; }
}

/** Counts a request against the last minute, and refuses it during a back-off or over budget. */
function spend() {
  var now = Date.now();
  if (now < (stored('backoff') || 0)) throw fail('backoff', 'Waiting before asking AEMET again');
  var calls = (stored('calls') || []).filter(function (at) { return now - at < 60 * 1000; });
  if (calls.length >= BUDGET) throw fail('budget', 'Request budget for this minute used up');
  calls.push(now);
  localStorage.setItem('calls', JSON.stringify(calls));
}

function backOff(ms) {
  localStorage.setItem('backoff', JSON.stringify(Date.now() + ms));
}

async function getJSON(url, options) {
  spend();
  var response = await fetch(url, options);
  if (!response.ok) {
    if (response.status === 429) backOff(RATE_BACKOFF_MS);
    throw fail(response.status, 'AEMET returned ' + response.status);
  }
  return response.json();
}

function rejected(code) {
  return code === 401 || code === 403;
}

/** AEMET accepts a given key either as a header or in the query, so try the one that worked last. */
async function envelopeFor(path, key) {
  var order = localStorage.getItem('scheme') === 'query' ? ['query', 'header'] : ['header', 'query'];
  for (var i = 0; i < order.length; i++) {
    try {
      var envelope = order[i] === 'header'
        ? await getJSON(BASE + path, { headers: { api_key: key } })
        : await getJSON(BASE + path + '?api_key=' + encodeURIComponent(key));
      if (rejected(envelope.estado)) throw fail(envelope.estado, 'AEMET: ' + envelope.descripcion);
      localStorage.setItem('scheme', order[i]);
      return envelope;
    } catch (e) {
      if (!rejected(e.code)) throw e;
      if (i === order.length - 1) {
        backOff(KEY_BACKOFF_MS);
        throw e;
      }
    }
  }
}

/** AEMET answers with an envelope whose `datos` is a short-lived URL holding the data. */
async function aemet(path, key) {
  var envelope = await envelopeFor(path, key);
  if (!envelope.datos) {
    if (envelope.estado === 429) backOff(RATE_BACKOFF_MS);
    throw fail(envelope.estado, 'AEMET: ' + envelope.descripcion);
  }
  return getJSON(envelope.datos);
}

/** When the key lapses, in ms, read from the key itself (a JWT); null if it cannot be read. */
function keyExpiry(key) {
  var part = String(key).split('.')[1];
  if (!part) return null;
  var alphabet = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_';
  var bits = 0, held = 0, text = '';
  for (var i = 0; i < part.length; i++) {
    var value = alphabet.indexOf(part[i]);
    if (value < 0) return null;
    held = ((held << 6) | value) & 0xffffff;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      text += String.fromCharCode((held >> bits) & 0xff);
    }
  }
  var match = /"exp"\s*:\s*(\d+)/.exec(text);
  return match ? Number(match[1]) * 1000 : null;
}

function expiryText(key) {
  var at = keyExpiry(key);
  if (!at) return '';
  var day = new Date(at).toISOString().slice(0, 10);
  if (at <= Date.now()) return 'Your key expired on ' + day + '. Request a new one at opendata.aemet.es.';
  var soon = at - Date.now() < 21 * 24 * HOUR_MS;
  return 'Your key expires on ' + day + (soon ? '. Request a new one at opendata.aemet.es.' : '.');
}

function cached(ine) {
  try { return JSON.parse(localStorage.getItem('forecast:' + ine)); } catch (e) { return null; }
}

/** One file from www.aemet.es. No key, and its own back-off: an OpenData one must not stop it. */
async function webFile(url, since) {
  if (Date.now() < (stored('webBackoff') || 0)) throw fail('backoff', 'Waiting before asking AEMET again');
  var response = await fetch(url, since ? { headers: { 'If-Modified-Since': since } } : undefined);
  if (since && response.status === 304) return null;
  if (!response.ok) {
    if (response.status === 429) localStorage.setItem('webBackoff', JSON.stringify(Date.now() + RATE_BACKOFF_MS));
    throw fail(response.status, 'AEMET returned ' + response.status);
  }
  return {
    text: await response.text(),
    modified: (response.headers && response.headers.get('Last-Modified')) || '',
  };
}

/** When a forecast was produced, in ms; 0 if it does not say. */
function madeAt(entry) {
  var daily = entry && entry.daily && entry.daily[0];
  return (daily && Date.parse(String(daily.elaborado).slice(0, 19) + 'Z')) || 0;
}

/** Both web files, one after the other, reusing the saved one when AEMET says it has not changed. */
async function fromWeb(ine, saved) {
  var since = (saved && saved.modified) || {};
  var daily = await webFile(webDailyURL(ine), since.daily);
  var hourly = await webFile(webHourlyURL(ine), since.hourly);
  return {
    at: Date.now(),
    web: true,
    daily: daily ? parseWebDaily(daily.text, ine) : saved.daily,
    hourly: hourly ? parseWebHourly(hourly.text, ine) : saved.hourly,
    modified: { daily: daily ? daily.modified : since.daily, hourly: hourly ? hourly.modified : since.hourly },
  };
}

async function fromOpenData(ine, key) {
  var daily = await aemet('diaria/' + ine, key);
  var hourly = await aemet('horaria/' + ine, key);
  return { at: Date.now(), daily: daily, hourly: hourly };
}

/**
 * The cached forecast if recent, else a fresh one: from the web files, or from OpenData when they
 * fail and a key is saved. The cached one again if neither answers.
 */
async function forecastFor(ine, key) {
  var saved = cached(ine);
  if (saved && Date.now() - saved.at < FRESH_MS) return saved;
  try {
    var fresh;
    try {
      fresh = await fromWeb(ine, saved);
    } catch (e) {
      console.log('AEMET web forecast for ' + ine + ' failed: ' + e.message);
      if (!key) throw e;
      fresh = await fromOpenData(ine, key);
    }
    // Never swap a forecast for one produced earlier.
    if (madeAt(fresh) && madeAt(fresh) < madeAt(saved)) {
      saved.at = fresh.at;
      fresh = saved;
    }
    localStorage.setItem('forecast:' + ine, JSON.stringify(fresh));
    return fresh;
  } catch (e) {
    if (saved && Date.now() - saved.at < STALE_MS) return saved;
    throw e;
  }
}

async function currentPlace() {
  var position = await new Promise(function (resolve, reject) {
    navigator.geolocation.getCurrentPosition(resolve, reject, { maximumAge: 30 * 60 * 1000, timeout: 20 * 1000 });
  });
  return { id: 'current', name: 'Current location', coords: position.coords };
}

/** The user's weather locations, with the phone's position for the current-location entry. */
async function places() {
  var instances = [];
  try {
    instances = (await Pebble.readSource(LOCATIONS)).instances;
  } catch (e) {
    console.log('No weather locations (' + ((e && e.code) || e) + '); using the current position');
  }
  if (!instances.length) return [await currentPlace()];
  var found = await Promise.all(instances.map(async function (location) {
    var p = location.properties;
    var current = !!(p.current && p.current.boolean && p.current.boolean.value);
    var place = { id: location.instanceId, name: p.name.shortText.text };
    if (!current && p.latitude) {
      place.coords = { latitude: p.latitude.numericValue.value, longitude: p.longitude.numericValue.value };
      return place;
    }
    try {
      place.coords = (await currentPlace()).coords;
    } catch (e) {
      return null;
    }
    return place;
  }));
  return found.filter(Boolean);
}

async function userUnits() {
  try {
    var p = (await Pebble.readSource(UNITS)).instances[0].properties;
    return { temperature: p.temperature.shortText.text, wind: p.wind_speed.shortText.text };
  } catch (e) {
    return { temperature: '°C', wind: 'km/h' };
  }
}

/** Kept for the settings page: the only way to see on a phone that the plugin ran. */
function remember(text) {
  localStorage.setItem('last', JSON.stringify({ at: Date.now(), text: text }));
  console.log(text);
}

function lastText() {
  var last = stored('last');
  if (!last) return 'Pebble has not asked for weather yet.';
  return 'Last request at ' + clockText(last.at) + ': ' + last.text;
}

function clockText(ms) {
  var at = new Date(ms);
  return ('0' + at.getHours()).slice(-2) + ':' + ('0' + at.getMinutes()).slice(-2);
}

Pebble.registerSourceHandler(async function (request, respond) {
  // So this runs again when the user changes their locations or units.
  Pebble.subscribeSource(LOCATIONS);
  Pebble.subscribeSource(UNITS);
  var key = await Pebble.secureStorage.getItem(KEY);
  var where;
  try {
    where = await places();
  } catch (e) {
    remember('no location.');
    respond.error('PERMISSION_DENIED', 'No location.');
    return;
  }
  var units = await userUnits();
  // A place outside Spain is left out, so Pebble's own provider serves it.
  var instances = [];
  var sent = [];
  var made = 0;
  var problem = 'no location in Spain.';
  for (var i = 0; i < where.length; i++) {
    var place = where[i];
    place.ine = nearestINE(MUNICIPALITIES, place.coords.latitude, place.coords.longitude);
    if (!place.ine) continue;
    try {
      var forecast = await forecastFor(place.ine, key);
      var instance = shape(forecast, place, units, Date.now());
      if (instance) {
        instances.push(instance);
        if (forecast.web) made = Math.max(made, madeAt(forecast));
        sent.push(place.name + ' ' + instance.properties.temperature.numericValue.value + '°');
      }
    } catch (e) {
      problem = e.message;
      console.error('AEMET forecast for ' + place.ine + ' failed: ' + e.message);
    }
  }
  if (!instances.length) {
    remember('nothing sent, ' + problem);
    respond.error('PLUGIN_UNAVAILABLE', 'No AEMET forecast for these locations.');
    return;
  }
  remember('sent ' + sent.join(', ') + (made ? '. AEMET forecast of ' + clockText(made) : '') + '.');
  respond.data({ validUntilMs: Date.now() + VALID_MS, instances: instances });
});

// The settings page: { type: 'status' } or { type: 'save', key }.
Pebble.registerConfigHandler(async function (message, respond) {
  if (message.type !== 'save') {
    var saved = await Pebble.secureStorage.getItem(KEY);
    respond({ hasKey: !!saved, expiry: saved ? expiryText(saved) : '', last: lastText() });
    return;
  }
  var key = String(message.key || '').trim();
  if (!key) {
    await Pebble.secureStorage.removeItem(KEY);
    Pebble.refreshSources(['weather/location']);
    respond({ ok: true, hasKey: false, text: 'Key removed.' });
    return;
  }
  // A new key deserves a new try; a rate limit still holds.
  localStorage.setItem('backoff', '0');
  localStorage.setItem('scheme', 'header');
  try {
    await aemet('diaria/28079', key);
  } catch (e) {
    // A mistyped key must not make the saved one wait.
    if (rejected(e.code)) localStorage.setItem('backoff', '0');
    respond({ ok: false, text: rejected(e.code) ? 'AEMET rejected that key.' : 'Could not check the key: ' + e.message });
    return;
  }
  await Pebble.secureStorage.setItem(KEY, key);
  Pebble.refreshSources(['weather/location']);
  respond({ ok: true, hasKey: true, text: 'Key saved. ' + expiryText(key), expiry: expiryText(key) });
});
