// Runs the built script the way the phone would, with AEMET answered from the fixtures.
var test = require('node:test');
var assert = require('node:assert');
var fs = require('node:fs');
var path = require('node:path');
var vm = require('node:vm');

function read(file) { return fs.readFileSync(path.join(__dirname, file), 'utf8'); }
var SOURCE = read('../src/plugin/index.js');
var DAILY = JSON.parse(read('fixtures/municipio_diaria_28079.json'));
var HOURLY = JSON.parse(read('fixtures/municipio_horaria_28079.json'));
// The fixtures are from 2026-08-25; 10:30 UTC is 12:30 in Madrid.
var NOW = Date.parse('2026-08-25T10:30:00Z');

var MADRID = { id: 'a', lat: 40.4168, lon: -3.7038 };
var PARIS = { id: 'b', lat: 48.8566, lon: 2.3522 };

function load(options) {
  options = options || {};
  var local = new Map();
  var secure = new Map(options.key === null ? [] : [['aemet_key', options.key || 'k']]);
  var handlers = {};
  var requests = [];
  var clock = { now: NOW, down: false };
  var sent = [];
  var locations = (options.places || [MADRID]).map(function (p) {
    return { instanceId: p.id, properties: {
      name: { shortText: { text: p.id } },
      latitude: { numericValue: { value: p.lat } },
      longitude: { numericValue: { value: p.lon } },
    } };
  });
  class FakeDate extends Date {
    constructor() { super(...(arguments.length ? arguments : [clock.now])); }
    static now() { return clock.now; }
  }
  var context = {
    Date: FakeDate,
    console: { log() {}, error() {} },
    localStorage: {
      getItem: (k) => (local.has(k) ? local.get(k) : null),
      setItem: (k, v) => local.set(k, String(v)),
    },
    fetch: async function (url, init) {
      requests.push(url);
      var header = init && init.headers && init.headers.api_key;
      sent.push(header ? 'header' : 'other');
      if (clock.down) return { ok: false, status: 429 };
      var body;
      var bad = header === 'bad' || url.indexOf('api_key=bad') >= 0;
      if (bad || (header && options.queryOnly)) return { ok: false, status: 401 };
      if (url.indexOf('datos:') === 0) body = url === 'datos:diaria' ? DAILY : HOURLY;
      else body = { estado: 200, datos: url.indexOf('/diaria/') >= 0 ? 'datos:diaria' : 'datos:horaria' };
      return { ok: true, status: 200, json: async () => body };
    },
    Pebble: {
      secureStorage: {
        getItem: async (k) => secure.get(k) || null,
        setItem: async (k, v) => secure.set(k, v),
        removeItem: async (k) => secure.delete(k),
      },
      readSource: async (s) => {
        if (s.item === 'weather_location') return { instances: locations };
        throw new Error('no units');
      },
      subscribeSource() {},
      refreshSources() {},
      registerSourceHandler: (h) => (handlers.source = h),
      registerConfigHandler: (h) => (handlers.config = h),
    },
  };
  vm.createContext(context);
  vm.runInContext(SOURCE, context);
  var ask = () => new Promise(function (resolve) {
    handlers.source({ category: 'weather', item: 'location' }, {
      data: (d) => resolve(JSON.parse(JSON.stringify(d))),
      error: (code, message) => resolve({ error: code, message: message }),
    });
  });
  var config = (m) => new Promise((resolve) => handlers.config(m, resolve));
  return { ask, config, clock, requests, sent, secure, context };
}

test('serves Madrid with what a weather provider needs', async () => {
  var reply = await load().ask();
  var p = reply.instances[0].properties;
  assert.equal(p.temperature.numericValue.value, 22);
  assert.equal(p.utc_offset.numericValue.value, 120);
  assert.equal(p.condition_code.longText.text, 'sun');
  assert.equal(p.sunrise.timestamp.value, Date.parse('2026-08-25T05:35:00Z') / 1000);
  assert.equal(p.wind_speed.numericValue.value > 0, true);
  ['daily_high', 'daily_low'].forEach((name) => {
    assert.equal(p[name].series.numericValue.values.slice(0, 2).every(Number.isFinite), true, name);
  });
  ['daily_condition_code', 'daily_sunrise', 'daily_sunset'].forEach((name) => {
    var s = p[name].series.longText || p[name].series.timestamp;
    assert.equal(s.values.slice(0, 2).every(Boolean), true, name);
  });
  assert.equal(p.hourly_temperature.series.start, Date.parse('2026-08-24T22:00:00Z') / 1000);
  assert.equal(p.hourly_temperature.series.numericValue.values.length, 48);
});

test('sends only what the manifest declares', async () => {
  var declared = JSON.parse(read('../package.json')).pebble.plugin.sources[0].properties;
  var reply = await load().ask();
  Object.keys(reply.instances[0].properties).forEach((name) => assert.ok(declared[name], name));
});

test('leaves out places outside Spain', async () => {
  var reply = await load({ places: [PARIS, MADRID] }).ask();
  assert.deepEqual(reply.instances.map((i) => i.instanceId), ['a']);
  assert.equal((await load({ places: [PARIS] }).ask()).error, 'PLUGIN_UNAVAILABLE');
});

test('without a key nothing is requested', async () => {
  var plugin = load({ key: null });
  assert.equal((await plugin.ask()).error, 'PLUGIN_UNAVAILABLE');
  assert.equal(plugin.requests.length, 0);
});

test('caches for an hour, then serves the stale forecast while AEMET fails', async () => {
  var plugin = load();
  await plugin.ask();
  await plugin.ask();
  assert.equal(plugin.requests.length, 4);
  plugin.clock.now += 2 * 3600 * 1000;
  plugin.clock.down = true;
  assert.equal((await plugin.ask()).instances.length, 1);
  plugin.clock.now += 11 * 3600 * 1000;
  assert.equal((await plugin.ask()).error, 'PLUGIN_UNAVAILABLE');
});

test('saves a key only when AEMET accepts it', async () => {
  var plugin = load({ key: null });
  assert.equal((await plugin.config({ type: 'save', key: 'bad' })).ok, false);
  assert.equal(plugin.secure.size, 0);
  assert.equal((await plugin.config({ type: 'save', key: ' good ' })).ok, true);
  assert.equal(plugin.secure.get('aemet_key'), 'good');
});

test('offsets and storms', () => {
  var c = load().context;
  assert.equal(c.offsetMinutes('38038', Date.parse('2026-12-28T12:00:00Z')), 0);
  assert.equal(c.offsetMinutes('28079', Date.parse('2026-03-29T00:59:00Z')), 60);
  assert.equal(c.offsetMinutes('28079', Date.parse('2026-03-29T01:00:00Z')), 120);
  assert.equal(c.skyOf('51n'), 'storm');
  assert.equal(c.codeOf('storm'), 'heavy_rain');
});

test('uses the query form for a key that needs it, and remembers it', async () => {
  var plugin = load({ queryOnly: true });
  assert.equal((await plugin.ask()).instances.length, 1);
  assert.equal(plugin.requests.length, 5);
});

test('waits after a 429', async () => {
  var plugin = load();
  plugin.clock.down = true;
  await plugin.ask();
  await plugin.ask();
  assert.equal(plugin.requests.length, 1);
  plugin.clock.down = false;
  plugin.clock.now += 11 * 60 * 1000;
  assert.equal((await plugin.ask()).instances.length, 1);
});

test('waits an hour after a rejected key, until a new one is saved', async () => {
  var plugin = load({ key: 'bad' });
  await plugin.ask();
  await plugin.ask();
  assert.equal(plugin.requests.length, 2);
  assert.equal((await plugin.config({ type: 'save', key: 'good' })).ok, true);
  assert.equal((await plugin.ask()).instances.length, 1);
});

test('stays inside the request budget', async () => {
  var places = [];
  for (var i = 0; i < 12; i++) places.push({ id: 'p' + i, lat: 36.8 + i * 0.5, lon: -4.4 + (i % 3) });
  var plugin = load({ places: places });
  await plugin.ask();
  assert.equal(plugin.requests.length <= 30, true);
});

test('reads the expiry date from the key', async () => {
  var part = Buffer.from(JSON.stringify({ sub: 'x@y.z', exp: Date.parse('2026-08-28T00:00:00Z') / 1000 })).toString('base64url');
  var plugin = load({ key: 'h.' + part + '.s' });
  var status = await plugin.config({ type: 'status' });
  assert.match(status.expiry, /expires on 2026-08-28\. Request a new one/);
});

test('tells the settings page what it last did', async () => {
  var plugin = load();
  assert.match((await plugin.config({ type: 'status' })).last, /not asked/);
  await plugin.ask();
  assert.match((await plugin.config({ type: 'status' })).last, /sent a 22°\.$/);
});
