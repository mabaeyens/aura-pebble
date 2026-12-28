// Readings from the phone for the complications. The user orders their favourites in the Pebble
// app (Settings, Plugins, Complications); each slot set to "Phone reading" takes the next one
// that is a number, left to right. Needs Pebble app 2.0.0 or later; older ones show "--".

var PHONE_SLOT = '6';
var RESEND_MS = 30 * 60 * 1000;   // the watch hides a reading it has not heard of for hours
var KIND_PHONE = 0, KIND_THERMOMETER = 1, KIND_GAUGE = 2;

var subscriptions = [];
var values = {};     // slot -> { text, kind, fill }
var timer = null;
var generation = 0;  // callbacks from dropped subscriptions are ignored

// LECO has digits only, so a number is all a slot can show: "62", "3,5", "12,3".
function format(value) {
  var size = Math.abs(value);
  if (size >= 1000) { return (value / 1000).toFixed(size >= 100000 ? 0 : 1).replace('.', ','); }
  if (size < 10 && value % 1) { return value.toFixed(1).replace('.', ','); }
  return String(Math.round(value));
}

function kindOf(category) {
  if (category === 'phone') { return KIND_PHONE; }
  return category === 'weather' ? KIND_THERMOMETER : KIND_GAUGE;
}

function fillOf(number) {
  if (number.min === undefined || number.max === undefined || number.max <= number.min) { return -1; }
  var fill = Math.round((number.value - number.min) / (number.max - number.min) * 100);
  return Math.max(0, Math.min(100, fill));
}

function send() {
  var message = {};
  Object.keys(values).forEach(function (slot) {
    var n = Number(slot) + 1;
    message['PH' + n] = values[slot].text;
    message['PH_KIND' + n] = values[slot].kind;
    message['PH_FILL' + n] = values[slot].fill;
  });
  if (Object.keys(message).length) { Pebble.sendAppMessage(message); }
}

function set(slot, text, kind, fill) {
  var old = values[slot];
  if (old && old.text === text && old.kind === kind && old.fill === fill) { return; }
  values[slot] = { text: text, kind: kind, fill: fill };
  send();
}

function textOf(property) { return property && property.shortText ? property.shortText.text : ''; }

function watch(slot, reading, current) {
  var kind = kindOf(reading.category);
  subscriptions.push(Pebble.subscribeToSource({
    category: reading.category,
    item: reading.item,
    properties: [reading.property],
    onData: function (data) {
      if (current !== generation) { return; }
      var instance = data.instances[reading.index];
      var property = instance && instance.properties[reading.property];
      var number = property && property.numericValue;
      if (number) { set(slot, format(number.value), kind, fillOf(number)); }
    },
    // A failed refresh keeps the last reading; a refused one has nothing to show.
    onError: function (error) {
      if (current === generation && error.code === 'PERMISSION_DENIED') { set(slot, '--', kind, -1); }
    }
  }));
}

// Which preferred readings are numbers is only known once read, so each is asked for in turn.
function assign(preferred, slots, current) {
  var next = 0;
  function take(at) {
    if (current !== generation || at >= slots.length) { return; }
    if (next >= preferred.length) {
      set(slots[at], '--', KIND_GAUGE, -1);
      take(at + 1);
      return;
    }
    var reading = preferred[next++];
    var probe;
    var done = false;
    function settle(isNumber) {
      if (done || current !== generation) { return; }
      done = true;
      setTimeout(function () { if (probe) { probe.unsubscribe(); } }, 0);
      if (isNumber) { watch(slots[at], reading, current); }
      take(isNumber ? at + 1 : at);
    }
    probe = Pebble.subscribeToSource({
      category: reading.category,
      item: reading.item,
      properties: [reading.property],
      onData: function (data) {
        var instance = data.instances[reading.index];
        var property = instance && instance.properties[reading.property];
        settle(!!(property && property.numericValue));
      },
      onError: function () { settle(false); }
    });
  }
  take(0);
}

function stop() {
  generation++;
  subscriptions.forEach(function (s) { s.unsubscribe(); });
  subscriptions = [];
  values = {};
  if (timer) { clearInterval(timer); timer = null; }
}

function start(settings) {
  stop();
  var slots = [settings.SLOT1, settings.SLOT2, settings.SLOT3].reduce(function (out, value, i) {
    if (String(value) === PHONE_SLOT) { out.push(i); }
    return out;
  }, []);
  if (!slots.length) { return; }
  timer = setInterval(send, RESEND_MS);
  if (!Pebble.subscribeToSource) {
    slots.forEach(function (slot) { set(slot, '--', KIND_PHONE, -1); });
    return;
  }
  var current = generation;
  var list = '';
  subscriptions.push(Pebble.subscribeToSource({
    category: 'preferences',
    item: 'complications',
    onData: function (data) {
      if (current !== generation) { return; }
      var preferred = data.instances.map(function (instance) {
        var p = instance.properties;
        return {
          category: textOf(p.category),
          item: textOf(p.item),
          property: textOf(p.property),
          index: p.index && p.index.numericValue ? p.index.numericValue.value : 0
        };
      });
      // Start over only when the list itself changed.
      var now = JSON.stringify(preferred);
      if (list && now !== list) { start(settings); return; }
      if (list) { return; }
      list = now;
      assign(preferred, slots, current);
    },
    onError: function (error) {
      console.log('phone readings: ' + error.code);
    }
  }));
}

module.exports = { start: start, stop: stop, format: format };
