const Clay = require('@rebble/clay');
const clay = new Clay(require('./config.json'), null, {autoHandleEvents: false});
const airports = require('./airports.json');

const WEATHER_CONDITIONS = [
  'sun', 'partly_cloudy', 'cloudy', 'light_rain', 'heavy_rain', 'light_snow', 'heavy_snow', 'rain_and_snow', 'unknown'
];
const PHONE_BATTERY_UNKNOWN = -1;
const BATTERY_SOURCE_PHONE = 1;
const MAX_NAME_BYTES = 128;
const RETRY_BASE_MS = 2000;
const RETRY_MAX_MS = 60000;
const LOCATION_TIMEOUT_MS = 15000;
const LOCATION_MAX_AGE_MS = 10 * 60 * 1000;
const REFRESH_INTERVAL_MS = 30 * 60 * 1000;

const lastSent = new Map();
const pending = new Map();
let sending = false;
let failures = 0;
let currentPlaceId = null;
let lastWeather = null;
let phoneBatteryPercent = PHONE_BATTERY_UNKNOWN;

function sendNext() {
  if (sending || !pending.size) return;
  const [keySet, payload] = pending.entries().next().value;
  pending.delete(keySet);
  sending = true;
  Pebble.sendAppMessage(
      payload,
      () => {
        failures = 0;
        sending = false;
        sendNext();
      },
      (error) => {
        console.log(`send failed: ${JSON.stringify(error)}`);
        if (!pending.has(keySet)) pending.set(keySet, payload);
        setTimeout(() => {
          sending = false;
          sendNext();
        }, Math.min(RETRY_BASE_MS * Math.pow(2, failures++), RETRY_MAX_MS));
      });
}

function send(payload) {
  const keySet = Object.keys(payload).sort().join();
  const json = JSON.stringify(payload);
  if (lastSent.get(keySet) === json) return;
  lastSent.set(keySet, json);
  pending.set(keySet, payload);
  sendNext();
}

function int32Bytes(value) {
  return [value & 255, (value >> 8) & 255, (value >> 16) & 255, (value >>> 24) & 255];
}

function onWeather(update) {
  lastWeather = update;
  const instance = update.instances.find((candidate) => candidate.instanceId === currentPlaceId) || update.instances[0];
  if (!instance) return;
  const {temperature, condition_code: condition, sunrise, sunset} = instance.properties;
  const payload = {TEMP: temperature.shortText.text, COND: WEATHER_CONDITIONS.indexOf(condition.longText.text)};
  if (sunrise) payload.RISE = sunrise.timestamp.value;
  if (sunset) payload.SET = sunset.timestamp.value;
  send(payload);
}

function onPlaces(update) {
  const current = update.instances.find((instance) => instance.properties.current.boolean.value);
  currentPlaceId = current ? current.instanceId : null;
  if (lastWeather) onWeather(lastWeather);
}

function onCalendar(update) {
  const bytes = [update.instances.length];
  for (const {properties} of update.instances) {
    const name = unescape(encodeURIComponent(properties.name.shortText.text)).slice(0, MAX_NAME_BYTES);
    bytes.push(
        ...int32Bytes(properties.starts_at.timestamp.value), ...int32Bytes(properties.ends_at.timestamp.value),
        properties.all_day.boolean.value ? 1 : 0, name.length);
    for (const char of name) bytes.push(char.charCodeAt(0));
  }
  send({EVENTS: bytes});
}

function sendPhoneBattery() {
  const settings = JSON.parse(localStorage.getItem('clay-settings') || '{}');
  if (Number(settings.BATT_SRC) === BATTERY_SOURCE_PHONE) send({PBATT: phoneBatteryPercent});
}

function onPhone(update) {
  const [instance] = update.instances;
  const level = instance && instance.properties.battery_level;
  phoneBatteryPercent = level ? level.numericValue.value : PHONE_BATTERY_UNKNOWN;
  sendPhoneBattery();
}

function subscribe(category, item, properties, onData) {
  if (!Pebble.subscribeToSource) {
    console.log('plugins unavailable');
    return;
  }
  const onError = (error) => console.log(`${category} unavailable: ${error.code} ${error.message}`);
  Pebble.subscribeToSource({category, item, properties, onData, onError});
}

function nearestAirport({latitude, longitude}) {
  const longitudeScale = Math.cos(latitude * Math.PI / 180);
  const nearest = airports.latitudes.reduce((best, airportLatitude, index) => {
    const deltaLatitude = airportLatitude / 100 - latitude;
    const deltaLongitude = ((airports.longitudes[index] / 100 - longitude + 540) % 360 - 180) * longitudeScale;
    const distance = deltaLatitude * deltaLatitude + deltaLongitude * deltaLongitude;
    return distance < best.distance ? {index, distance} : best;
  }, {index: 0, distance: Infinity});
  return airports.codes.substr(nearest.index * 3, 3);
}

function timezoneText() {
  const offset = -new Date().getTimezoneOffset();
  const hours = Math.floor(Math.abs(offset) / 60);
  const minutes = Math.abs(offset) % 60;
  return `UTC${offset < 0 ? '-' : '+'}${hours}${minutes ? `:${String(minutes).padStart(2, '0')}` : ''}`;
}

function updateLocation() {
  navigator.geolocation.getCurrentPosition(
      (position) => send({PLACE: nearestAirport(position.coords)}),
      (error) => console.log(`location error: ${error.code} ${error.message}`),
      {timeout: LOCATION_TIMEOUT_MS, maximumAge: LOCATION_MAX_AGE_MS});
  send({TZ: timezoneText()});
}

Pebble.addEventListener('ready', () => {
  subscribe('preferences', 'weather_location', ['current'], onPlaces);
  subscribe('weather', 'location', ['temperature', 'condition_code', 'sunrise', 'sunset'], onWeather);
  subscribe('calendar', 'event', ['name', 'starts_at', 'ends_at', 'all_day'], onCalendar);
  subscribe('phone', 'phone_state', ['battery_level'], onPhone);
  updateLocation();
  setInterval(updateLocation, REFRESH_INTERVAL_MS);
});

Pebble.addEventListener('showConfiguration', () => Pebble.openURL(clay.generateUrl()));

Pebble.addEventListener('webviewclosed', (event) => {
  if (!event || !event.response) return;
  send(clay.getSettings(event.response));
  sendPhoneBattery();
});
