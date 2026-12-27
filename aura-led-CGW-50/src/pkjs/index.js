// Aura LCD PebbleKit JS: Clay settings + Open-Meteo weather bridge.
// The watch has no internet; this runs on the phone, fetches weather, and pushes
// temperature + WMO weather code to the watch over AppMessage. Open-Meteo needs
// no API key, which keeps this free for anyone installing the face.

var Clay = require('pebble-clay');
var clayConfig = require('./config');
var previewData = require('./preview-data');

// Runs on the generated config page (injected via toString, so it must be fully
// self-contained): a one line header, sections that fold under their headings and
// only the settings that do something with the current choices.
function clayStyle() {
  var clayConfig = this;
  var css = [
    'body{background:#0e1116;color:#e6edf3;}',
    '#aura-hd{padding:10px 16px;text-align:center;font-size:15px;font-weight:700;',
      'letter-spacing:5px;color:#fff;background:linear-gradient(160deg,#20344f,#0e1116);}',
    '.section.fold>.component-heading{cursor:pointer;position:relative;}',
    '.section.fold>.component-heading:after{content:"\u25BE";display:block !important;position:absolute;right:18px;left:auto;top:50%;bottom:auto;',
      'width:auto;height:auto;border:0;background:none;margin:-.6em 0 0;font-size:20px;line-height:1.2;color:#c3d0de;}',
    '.section.fold.shut>.component-heading:after{content:"\u25B8";}',
    '.section.fold.shut>:not(.component-heading){display:none !important;}',
    '.section{margin:16px 12px;border-radius:16px;overflow:hidden;',
      'background:#171d27;box-shadow:0 1px 6px rgba(0,0,0,.45);}',
    '.item{padding:15px 18px;}',
    '.label{font-size:16px;letter-spacing:.2px;color:#e6edf3;}',
    '.description{color:#8aa0b6;}',
    '.input{border-radius:10px;padding:12px;}',
    '.component-submit .button,.button{margin:18px 12px;border:0;border-radius:14px;',
      'padding:15px;font-size:17px;letter-spacing:2px;text-transform:uppercase;color:#04222b;',
      'background:linear-gradient(90deg,#2ec4b6,#1f8fb0);}'
  ].join('');
  var st = document.createElement('style');
  st.innerHTML = css;
  document.head.appendChild(st);

  this.on(this.EVENTS.AFTER_BUILD, function () {
    if (document.getElementById('aura-hd')) { return; }
    var hd = document.createElement('div');
    hd.id = 'aura-hd';
    hd.innerHTML = 'AURA LCD';
    document.body.insertBefore(hd, document.body.firstChild);
  });

  // Live preview under the header: a capture of the chosen layout, recoloured the way the watch would
  // (the preset table, contrast rules and automatic accent mirror apply_theme in the C).
  clayConfig.on(clayConfig.EVENTS.AFTER_BUILD, function () {
    var shots = clayConfig.meta && clayConfig.meta.userData && clayConfig.meta.userData.preview;
    if (!shots) { return; }

    // [day bg, day fg, day accent, night bg, night fg, night accent]
    var PRESETS = {
      1: [0xAAFFAA, 0x000000, 0x005500, 0x005500, 0xAAFFAA, 0xAAFF00],
      2: [0xFFFFFF, 0x000000, 0xAA0000, 0x000000, 0xFFFFFF, 0xFFFF00],
      3: [0xFFFF00, 0x000000, 0x0000AA, 0x000000, 0xFFFF00, 0xFFFFFF],
      4: [0xFFFFFF, 0x000000, 0x0055AA, 0x000000, 0xFFFFFF, 0x00AAFF],
      5: [0xFFFFAA, 0x000000, 0xAA0000, 0x000000, 0xFFAA00, 0xFF5500],
      6: [0xAAFFFF, 0x000055, 0x0055FF, 0x000055, 0xAAFFFF, 0x00AAFF],
      13: [0xFFFFFF, 0x000000, 0x555500, 0x000000, 0xFFFFFF, 0xAAFF00]   // Aura at 18 degrees
    };
    // separator lines as [x, y, width, height], painted out when the setting is off
    var LINES = {
      '0': [[0, 35, 200, 1], [0, 73, 200, 1], [0, 160, 200, 1], [103, 35, 1, 38], [103, 160, 1, 68]],
      '2': [[0, 35, 200, 1], [0, 124, 200, 1], [0, 165, 200, 1], [103, 124, 1, 41]],
      '4': [[0, 25, 200, 1], [0, 57, 200, 1], [0, 140, 200, 1], [0, 168, 200, 1], [56, 168, 1, 60], [138, 168, 1, 60]],
      '3_0_1': [[140, 0, 1, 206], [140, 88, 60, 1], [140, 120, 60, 1], [0, 206, 200, 1]],
      '3_1_1': [[59, 0, 1, 206], [0, 88, 59, 1], [0, 120, 59, 1], [0, 206, 200, 1]],
      '3_0_0': [[140, 0, 1, 228], [140, 96, 60, 1], [140, 132, 60, 1]],
      '3_1_0': [[59, 0, 1, 228], [0, 96, 59, 1], [0, 132, 59, 1]]
    };

    var wrap = document.createElement('div');
    wrap.id = 'aura-preview';
    wrap.style.cssText = 'display:flex;justify-content:center;gap:12px;margin:16px 12px 4px;';
    var note = document.createElement('div');
    note.style.cssText = 'text-align:center;color:#8aa0b6;font-size:12px;margin:0 16px;';
    var hd = document.getElementById('aura-hd');
    var anchor = hd ? hd.nextSibling : document.body.firstChild;
    document.body.insertBefore(wrap, anchor);
    document.body.insertBefore(note, anchor);

    function val(key, fallback) {
      var item = clayConfig.getItemByMessageKey(key);
      return item ? item.get() : fallback;
    }
    function num(key, fallback) {
      var n = parseInt(val(key, fallback), 10);
      return isNaN(n) ? fallback : n;
    }
    function rgb(c) { return [(c >> 16) & 255, (c >> 8) & 255, c & 255]; }
    function luma(c) { var a = rgb(c); return (a[0] * 299 + a[1] * 587 + a[2] * 114) / 85; }   // 0..3000, as in the C
    function mix(a, b, t) {   // t of a, the rest of b, snapped to the 64 colours
      return [0, 1, 2].map(function (i) { return Math.round((a[i] * t + b[i] * (1 - t)) / 85) * 85; });
    }

    function colours(night) {
      var preset = num('PRESET', 0);
      if (preset >= 7) { preset = 13; }
      var p = PRESETS[preset];
      var bg = p ? p[night ? 3 : 0] : num(night ? 'NIGHT_BG' : 'DAY_BG', night ? 0 : 0xFFFFFF);
      var fg = p ? p[night ? 4 : 1] : num(night ? 'NIGHT_FG' : 'DAY_FG', night ? 0xFFAA00 : 0);
      if (Math.abs(luma(fg) - luma(bg)) < 600) { fg = luma(bg) > 1500 ? 0 : 0xFFFFFF; }
      var acc;
      var auto = val('ACCENT_AUTO', true);
      if (!auto) { acc = num('ACCENT', 0xFF5500); }
      else if (p) { acc = p[night ? 5 : 2]; }
      else {
        var h = new Date().getHours();
        acc = night ? 0xFF5500 : h < 5 || h >= 21 ? 0x5500AA : h < 7 ? 0xFF00AA : h < 10 ? 0x0055FF :
              h < 15 ? 0x0055AA : h < 18 ? 0xFF5500 : 0xFF0055;
      }
      if (!(preset === 13 && auto) && Math.abs(luma(acc) - luma(bg)) < 600) { acc = fg; }
      return { bg: rgb(bg), fg: rgb(fg), acc: rgb(acc) };
    }

    var images = {};
    function image(key, done) {
      if (images[key]) { if (images[key].complete) { done(images[key]); } return; }
      var img = new Image();
      img.onload = function () { done(img); };
      images[key] = img;
      img.src = shots[key];
    }

    function paint(canvas, img, key, c, lines) {
      var ctx = canvas.getContext('2d');
      ctx.drawImage(img, 0, 0);
      var data = ctx.getImageData(0, 0, 200, 228);
      var d = data.data, seen = {};
      for (var i = 0; i < d.length; i += 4) {
        var id = (d[i] << 16) | (d[i + 1] << 8) | d[i + 2];
        var out = seen[id];
        if (!out) {
          var r = d[i], g = d[i + 1], b = d[i + 2];
          // grey is text colour over background, red to pink is accent over background
          out = r - g > 40 ? mix(c.acc, c.bg, 1 - g / 255) : mix(c.fg, c.bg, 1 - (r + g + b) / 765);
          seen[id] = out;
        }
        d[i] = out[0]; d[i + 1] = out[1]; d[i + 2] = out[2];
      }
      ctx.putImageData(data, 0, 0);
      if (!lines) {
        ctx.fillStyle = 'rgb(' + c.bg.join(',') + ')';
        LINES[key].forEach(function (l) { ctx.fillRect(l[0], l[1], l[2], l[3]); });
      }
    }

    function render() {
      var layout = String(val('LAYOUT', '0'));
      var key = layout === '3' ? '3_' + num('STACK_SIDE', 0) + '_' + (val('STACK_SUN', true) ? 1 : 0) : layout;
      if (!shots[key]) { key = '0'; }
      var theme = num('THEME', 0);
      var faces = theme === 1 ? [false] : theme === 2 ? [true] : [false, true];
      var lines = val('DIVIDERS', true);
      image(key, function (img) {
        wrap.innerHTML = '';
        faces.forEach(function (night) {
          var canvas = document.createElement('canvas');
          canvas.width = 200;
          canvas.height = 228;
          canvas.style.cssText = 'width:46%;max-width:200px;border-radius:12px;border:3px solid #2a3340;';
          wrap.appendChild(canvas);
          paint(canvas, img, key, colours(night), lines);
        });
      });
      note.textContent = (theme === 0 || theme === 3 ? 'Day and night' : 'Preview') +
        ' with sample data. Date lettering, bold digits and unlit segments are not shown.';
    }

    ['LAYOUT', 'STACK_SIDE', 'STACK_SUN', 'DIVIDERS', 'THEME', 'PRESET', 'DAY_BG', 'DAY_FG', 'NIGHT_BG', 'NIGHT_FG',
     'ACCENT_AUTO', 'ACCENT'].forEach(function (k) {
      var item = clayConfig.getItemByMessageKey(k);
      if (item) { item.on('change', render); }
    });
    render();
  });

  // Each section with a heading folds under it, all but the first closed. A setting
  // that does nothing with the current choices is hidden. The rules mirror what each
  // layout draws and apply_theme in the C: change them together.
  clayConfig.on(clayConfig.EVENTS.AFTER_BUILD, function () {
    var sections = document.querySelectorAll('.section'), open = true;
    Array.prototype.forEach.call(sections, function (section) {
      var head = section.firstElementChild;
      if (!head || head.className.indexOf('component-heading') < 0) { return; }
      section.classList.add('fold');
      if (!open) { section.classList.add('shut'); }
      open = false;
      head.onclick = function () { section.classList.toggle('shut'); };
    });

    function get(key) { var item = clayConfig.getItemByMessageKey(key); return item ? item.get() : undefined; }
    function show(key, on) {
      var item = clayConfig.getItemByMessageKey(key);
      if (item) { if (on) { item.show(); } else { item.hide(); } }
    }
    function sync() {
      var layout = +get('LAYOUT'), theme = +get('THEME'), custom = +get('PRESET') === 0;
      var stack = layout === 3, solar = layout === 4, rows = !stack && !solar;   // Quiet and Timeline
      show('STACK_SIDE', stack);
      show('STACK_SUN', stack);
      show('DATE_STYLE', rows);
      show('DATE_BOLD', !rows || +get('DATE_STYLE') >= 3);   // only the styles with LCD segments
      show('SUN_BOLD', rows);
      show('GHOSTS', !solar);
      show('DAY_BG', custom && theme !== 2);
      show('DAY_FG', custom && theme !== 2);
      show('NIGHT_BG', custom && theme !== 1);
      show('NIGHT_FG', custom && theme !== 1);
      show('ACCENT', !get('ACCENT_AUTO'));
      show('LIGHT_FROM', theme === 3);
      show('DARK_FROM', theme === 3);
      ['SEARCH', 'CITY', 'LAT', 'LON'].forEach(function (key) { show(key, !get('USE_GPS')); });
    }
    ['LAYOUT', 'THEME', 'PRESET', 'DATE_STYLE', 'ACCENT_AUTO', 'USE_GPS'].forEach(function (key) {
      var item = clayConfig.getItemByMessageKey(key);
      if (item) { item.on('change', sync); }
    });
    sync();
  });

  // Worldwide city typeahead under the "Search a city" box. A declarative Clay
  // config cannot do this, so it is wired here (this whole function is injected
  // into the config page as a string, so it must stay self-contained: no
  // require, no closures over module scope). Debounced query against the keyless
  // Open-Meteo geocoder; a tap fills CITY / LAT / LON and turns GPS off.
  clayConfig.on(clayConfig.EVENTS.AFTER_BUILD, function () {
    var searchItem = clayConfig.getItemByMessageKey('SEARCH');
    if (!searchItem || !searchItem.$element) { return; }

    var box = document.createElement('div');
    box.style.margin = '0 0 6px 0';
    box.style.background = '#171d27';
    searchItem.$element[0].appendChild(box);   // minified list: [0] is the raw node (not jQuery .get(0))

    var timer = null;

    function setVal(key, value) {
      var item = clayConfig.getItemByMessageKey(key);
      if (item) { try { item.set(value); } catch (e) {} }
    }

    function pick(r) {
      setVal('CITY', r.name);
      setVal('LAT', String(r.lat));
      setVal('LON', String(r.lon));
      setVal('USE_GPS', false);   // picking a city means "use this city"
      box.innerHTML = '';
    }

    function render(rows) {
      box.innerHTML = '';
      for (var i = 0; i < rows.length; i++) {
        (function (r) {
          var row = document.createElement('div');
          row.textContent = r.label;
          row.style.padding = '12px 18px';
          row.style.borderBottom = '1px solid #2a3340';
          row.style.color = '#e6edf3';
          row.style.cursor = 'pointer';
          row.onclick = function () { pick(r); };
          box.appendChild(row);
        })(rows[i]);
      }
    }

    var seq = 0;   // only the newest query may draw results (replies can arrive out of order)

    function search(q) {
      var url = 'https://geocoding-api.open-meteo.com/v1/search?name=' +
        encodeURIComponent(q) + '&count=8&language=en&format=json';
      var my = ++seq;
      var req = new XMLHttpRequest();
      req.open('GET', url, true);
      req.timeout = 8000;
      req.ontimeout = function () { if (my === seq) { render([]); } };
      req.onload = function () {
        if (my !== seq) { return; }
        if (req.status < 200 || req.status >= 300) { render([]); return; }
        var rows = [];
        try {
          var j = JSON.parse(req.responseText);
          var res = j.results || [];
          for (var i = 0; i < res.length; i++) {
            var x = res[i];
            var parts = [x.name];
            if (x.admin1) { parts.push(x.admin1); }
            if (x.country) { parts.push(x.country); }
            rows.push({ name: x.name, lat: x.latitude, lon: x.longitude, label: parts.join(', ') });
          }
        } catch (e) {}
        render(rows);
      };
      req.onerror = function () { if (my === seq) { render([]); } };
      req.send();
    }

    searchItem.$manipulatorTarget.on('keyup', function () {
      if (timer) { clearTimeout(timer); }
      var q = String(searchItem.get() || '').trim();
      if (q.length < 2) { box.innerHTML = ''; return; }
      timer = setTimeout(function () { search(q); }, 300);
    });
  });
}

// Settings saved before 1.3 hold palette indices as strings ("0".."12", ACCENT "-1" for automatic).
// The colour pickers want 0xRRGGBB numbers, so convert them once, in place.
(function migrateColours() {
  var OLD = [0xFFFFFF, 0x000000, 0xAAAAAA, 0x555555, 0xFF0000, 0xFF5500, 0xFFFF00, 0x00FF00,
             0x00FFFF, 0x0000FF, 0xAA00FF, 0xFFFFAA, 0xFFAA00];
  try {
    var s = JSON.parse(localStorage.getItem('clay-settings'));
    if (!s) { return; }
    var changed = false;
    // the mood themes (7..12) became Aura (13)
    if (parseInt(s.PRESET, 10) >= 7 && s.PRESET !== '13') { s.PRESET = '13'; changed = true; }
    ['DAY_BG', 'DAY_FG', 'NIGHT_BG', 'NIGHT_FG', 'ACCENT'].forEach(function (k) {
      if (typeof s[k] !== 'string') { return; }
      var i = parseInt(s[k], 10);
      if (k === 'ACCENT') { s.ACCENT_AUTO = i < 0; }
      if (!isNaN(i) && i >= 0 && i < OLD.length) { s[k] = OLD[i]; }
      else { delete s[k]; }
      changed = true;
    });
    if (changed) { localStorage.setItem('clay-settings', JSON.stringify(s)); }
  } catch (e) {}
})();

var clay = new Clay(clayConfig, clayStyle, { userData: { preview: previewData } });

function settings() {
  try { return JSON.parse(localStorage.getItem('clay-settings')) || {}; }
  catch (e) { return {}; }
}

// A failed refresh keeps the last good reading on the watch instead of blanking it.
function sendError() { console.log('weather refresh failed'); }

// timezone=auto: Open-Meteo returns the location's own calendar day (so "today" high and low are
// right anywhere) with times in the location's local time plus utc_offset_seconds. Turning a
// location-local ISO string into a real instant, then reading it on the phone's clock, gives
// the watch sunrise and sunset in its own time of day.
function instant(iso, off) {
  return Date.parse(iso + 'Z') - off * 1000;
}

function localMinutes(iso, off) {
  var d = new Date(instant(iso, off));
  return d.getHours() * 60 + d.getMinutes();
}

// Polar day and night: the API reports sunrise equal to sunset. daylight_duration tells them
// apart. Sent as 0..1440 (sun up all day) or 0..0 (never up), which the watch labels.
function sunTimes(d, off) {
  var rise = d.daily.sunrise[0], set = d.daily.sunset[0];
  if (!rise || !set || rise === set) {
    var up = (d.daily.daylight_duration && d.daily.daylight_duration[0] > 0);
    return { rise: 0, set: up ? 1440 : 0 };
  }
  return { rise: localMinutes(rise, off), set: localMinutes(set, off) };
}

var fetchSeq = 0;   // only the newest request may update the watch
var REFRESH_MS = 30 * 60 * 1000;
var SENT_KEY = 'wx-sent';   // when the watch last acknowledged a forecast

function fetchWeather(lat, lon) {
  var s = settings();
  var unit = s.UNITS ? '&temperature_unit=fahrenheit' : '';
  // Two decimals (about 1 km) is plenty for weather and shares less than the exact GPS fix.
  var url = 'https://api.open-meteo.com/v1/forecast?latitude=' + Number(lat).toFixed(2) +
            '&longitude=' + Number(lon).toFixed(2) + '&current=temperature_2m,weather_code' +
            '&hourly=temperature_2m,precipitation_probability' +
            '&daily=temperature_2m_max,temperature_2m_min,sunrise,sunset,daylight_duration' +
            '&timezone=auto&forecast_days=2' + unit;
  var my = ++fetchSeq;
  var xhr = new XMLHttpRequest();
  xhr.timeout = 15000;
  xhr.onload = function () {
    if (my !== fetchSeq) { return; }
    if (xhr.status !== 200) { console.log('weather http ' + xhr.status); sendError(); return; }
    try {
      var d = JSON.parse(xhr.responseText);
      var off = d.utc_offset_seconds | 0;
      var now = Date.now(), start = 0, ft = [], fp = [];
      for (var k = 0; k < d.hourly.time.length; k++) {
        if (instant(d.hourly.time[k], off) > now - 3600000) { start = k; break; }
      }
      for (var h = 0; h < 18; h++) {
        ft.push(Math.max(0, Math.min(255, Math.round(d.hourly.temperature_2m[start + h]) + 50)));
        fp.push(Math.max(0, Math.min(100, d.hourly.precipitation_probability[start + h] | 0)));
      }
      var sun = sunTimes(d, off);
      Pebble.sendAppMessage({
        'FC_H': new Date(instant(d.hourly.time[start], off)).getHours(),
        'FC_T': ft,
        'FC_P': fp,
        'WX_TEMP': Math.round(d.current.temperature_2m),
        'WX_CODE': d.current.weather_code | 0,
        'WX_HI': Math.round(d.daily.temperature_2m_max[0]),
        'WX_LO': Math.round(d.daily.temperature_2m_min[0]),
        'SUNRISE': sun.rise,
        'SUNSET': sun.set,
        'WX_OK': 1
      }, function () {
        localStorage.setItem(SENT_KEY, String(Date.now()));
      });
    } catch (e) { console.log('weather parse: ' + e); sendError(); }
  };
  xhr.onerror = function () { sendError(); };
  xhr.ontimeout = function () { sendError(); };
  xhr.open('GET', url);
  xhr.send();
}

function locateAndFetch() {
  var s = settings();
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
  console.log('ready');
  // The face restarts after every visit to the menu, so skip the fetch while the
  // last forecast is fresh. A watch that has lost it asks for one itself.
  var age = Date.now() - Number(localStorage.getItem(SENT_KEY) || 0);
  if (age < 0 || age >= REFRESH_MS) { locateAndFetch(); }
  setInterval(locateAndFetch, REFRESH_MS);
});

// A settings save (units, city, GPS) must show up now, not at the next 30 minute tick. Clay has
// already written the new values to localStorage by the time this fires (its own listener is
// registered first), so a short delay is enough.
Pebble.addEventListener('webviewclosed', function (e) {
  if (e && e.response) {
    localStorage.removeItem(SENT_KEY);   // new settings: the last forecast no longer counts
    setTimeout(locateAndFetch, 500);
  }
});

// The watch only messages the phone to ask for weather.
Pebble.addEventListener('appmessage', function () {
  locateAndFetch();
});
