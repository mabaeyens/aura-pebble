// The keyless forecast files on www.aemet.es, parsed into the shape of the OpenData JSON.
// Pure functions, no DOMParser: a file that does not look right throws, it never gives an empty
// forecast. The files are ISO-8859-15 and everything read here is ASCII.

var WEB_HOST = 'https://www.aemet.es';

function webDailyURL(ine) { return WEB_HOST + '/xml/municipios/localidad_' + ine + '.xml'; }
function webHourlyURL(ine) { return WEB_HOST + '/xml/municipios_h/localidad_h_' + ine + '.xml'; }

/** Every `<name>` element as { attributes, body }, with '' as the body of an empty one. */
function xmlAll(xml, name) {
  var pattern = new RegExp('<' + name + '(?=[\\s/>])([^>]*?)(?:/>|>([\\s\\S]*?)</' + name + '>)', 'g');
  var out = [];
  var match;
  while ((match = pattern.exec(xml))) {
    var attributes = {};
    match[1].replace(/([\w:]+)="([^"]*)"/g, function (all, key, value) { attributes[key] = value; });
    out.push({ attributes: attributes, body: (match[2] || '').trim() });
  }
  return out;
}

function xmlText(xml, name) {
  var found = xmlAll(xml, name)[0];
  return found ? found.body : '';
}

/** The filled `<name periodo="..">value</name>` entries: an empty one means no data, never 0. */
function xmlValues(xml, name) {
  return xmlAll(xml, name)
    .filter(function (e) { return e.body !== '' && e.attributes.periodo; })
    .map(function (e) { return { value: e.body, periodo: e.attributes.periodo }; });
}

function xmlDaily(day) {
  var temperature = xmlText(day.body, 'temperatura');
  var out = {
    fecha: day.attributes.fecha,
    temperatura: {},
    estadoCielo: xmlValues(day.body, 'estado_cielo'),
    probPrecipitacion: xmlValues(day.body, 'prob_precipitacion'),
  };
  var high = xmlText(temperature, 'maxima');
  var low = xmlText(temperature, 'minima');
  var uv = xmlText(day.body, 'uv_max');
  if (high !== '') out.temperatura.maxima = high;
  if (low !== '') out.temperatura.minima = low;
  if (uv !== '') out.uvMax = uv;
  return out;
}

function xmlHourly(day) {
  // OpenData mixes wind and gust entries in one list; the XML has two elements.
  var wind = [];
  xmlAll(day.body, 'viento').forEach(function (e) {
    var speed = xmlText(e.body, 'velocidad');
    if (speed !== '') {
      wind.push({ periodo: e.attributes.periodo, direccion: [xmlText(e.body, 'direccion')], velocidad: [speed] });
    }
  });
  return {
    fecha: day.attributes.fecha,
    orto: day.attributes.orto,
    ocaso: day.attributes.ocaso,
    temperatura: xmlValues(day.body, 'temperatura'),
    sensTermica: xmlValues(day.body, 'sens_termica'),
    humedadRelativa: xmlValues(day.body, 'humedad_relativa'),
    precipitacion: xmlValues(day.body, 'precipitacion'),
    probPrecipitacion: xmlValues(day.body, 'prob_precipitacion'),
    estadoCielo: xmlValues(day.body, 'estado_cielo'),
    vientoAndRachaMax: wind.concat(xmlValues(day.body, 'racha_max')),
  };
}

function xmlForecast(xml, ine, shapeDay, usable) {
  var root = xmlAll(String(xml || ''), 'root')[0];
  if (!root || root.attributes.id !== String(ine)) throw new Error('AEMET web: not the forecast for ' + ine);
  var days = xmlAll(root.body, 'dia')
    .filter(function (d) { return /^\d{4}-\d{2}-\d{2}/.test(d.attributes.fecha || ''); })
    .map(shapeDay);
  if (!days.some(usable)) throw new Error('AEMET web: no temperatures in the forecast');
  // `elaborado` carries no zone and is UTC.
  return [{ elaborado: xmlText(root.body, 'elaborado'), nombre: xmlText(root.body, 'nombre'), prediccion: { dia: days } }];
}

/** The daily file as the OpenData `municipio/diaria` JSON. */
function parseWebDaily(xml, ine) {
  return xmlForecast(xml, ine, xmlDaily, function (d) { return d.temperatura.maxima !== undefined; });
}

/** The hourly file as the OpenData `municipio/horaria` JSON. */
function parseWebHourly(xml, ine) {
  return xmlForecast(xml, ine, xmlHourly, function (d) { return d.temperatura.length > 0; });
}

// The plugin joins this file into its one script; the watchapps require() it.
if (typeof module !== 'undefined') {
  module.exports = {
    webDailyURL: webDailyURL, webHourlyURL: webHourlyURL,
    parseWebDaily: parseWebDaily, parseWebHourly: parseWebHourly,
  };
}
