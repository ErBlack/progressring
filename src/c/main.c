#include <pebble.h>

#include "face.h"

enum {
  STORAGE_VERSION_KEY = 1,
  STORAGE_INFO_KEY = 2,
  STORAGE_EVENT_COUNT_KEY = 3,
  STORAGE_THEME_KEY = 4,
  STORAGE_SHOW_WEEK_KEY = 5,
  STORAGE_BATTERY_SOURCE_KEY = 6,
  STORAGE_FIRST_EVENT_KEY = 10
};
#define STORAGE_VERSION 3

enum {
  EVENT_RECORD_START = 0,
  EVENT_RECORD_END = 4,
  EVENT_RECORD_ALL_DAY = 8,
  EVENT_RECORD_NAME_LENGTH = 9,
  EVENT_RECORD_NAME = 10
};

static Window *s_window;
static Layer *s_face_layer;
static PhoneData s_phone, s_previous_phone;
static uint8_t s_theme, s_show_week, s_battery_source;
static int s_phone_battery_percent = PHONE_BATTERY_UNKNOWN;

static void save_phone_data(void) {
  if (memcmp(&s_previous_phone.info, &s_phone.info, sizeof s_phone.info))
    persist_write_data(STORAGE_INFO_KEY, &s_phone.info, sizeof s_phone.info);
  if (s_previous_phone.event_count != s_phone.event_count)
    persist_write_int(STORAGE_EVENT_COUNT_KEY, s_phone.event_count);
  for (int index = 0; index < MAX_EVENTS; index++) {
    if (index >= s_phone.event_count) {
      if (index < s_previous_phone.event_count) persist_delete(STORAGE_FIRST_EVENT_KEY + index);
    } else if (index >= s_previous_phone.event_count ||
               memcmp(&s_previous_phone.events[index], &s_phone.events[index], sizeof(FaceEvent)))
      persist_write_data(STORAGE_FIRST_EVENT_KEY + index, &s_phone.events[index], sizeof(FaceEvent));
  }
}

static void load_state(void) {
  s_theme = persist_read_int(STORAGE_THEME_KEY);
  s_show_week = persist_read_int(STORAGE_SHOW_WEEK_KEY);
  s_battery_source = persist_read_int(STORAGE_BATTERY_SOURCE_KEY);
  memset(&s_phone, 0, sizeof s_phone);
  s_phone.info.condition = WEATHER_UNKNOWN;
  if (persist_read_int(STORAGE_VERSION_KEY) != STORAGE_VERSION) {
    persist_write_int(STORAGE_VERSION_KEY, STORAGE_VERSION);
    persist_write_data(STORAGE_INFO_KEY, &s_phone.info, sizeof s_phone.info);
    persist_write_int(STORAGE_EVENT_COUNT_KEY, 0);
    return;
  }
  persist_read_data(STORAGE_INFO_KEY, &s_phone.info, sizeof s_phone.info);
  int event_count = persist_read_int(STORAGE_EVENT_COUNT_KEY);
  s_phone.event_count = event_count < 0 ? 0 : event_count > MAX_EVENTS ? MAX_EVENTS : event_count;
  for (int index = 0; index < s_phone.event_count; index++)
    persist_read_data(STORAGE_FIRST_EVENT_KEY + index, &s_phone.events[index], sizeof(FaceEvent));
}

static void copy_string_tuple(char *destination, size_t size, const Tuple *tuple) {
  if (tuple && tuple->type == TUPLE_CSTRING) snprintf(destination, size, "%s", tuple->value->cstring);
}

static void copy_event_name(char *destination, const uint8_t *source, int length) {
  if (length >= EVENT_NAME_SIZE) {
    length = EVENT_NAME_SIZE - 1;
    while (length > 0 && (source[length] & 0xC0) == 0x80) length--;
  }
  memcpy(destination, source, length);
  destination[length] = 0;
}

static void apply_setting(DictionaryIterator *message, uint32_t message_key, uint32_t storage_key, uint8_t *setting,
                          int max_value) {
  Tuple *tuple = dict_find(message, message_key);
  if (!tuple) return;
  int value = tuple->value->int32;
  if (value < 0 || value > max_value || value == *setting) return;
  *setting = value;
  persist_write_int(storage_key, value);
  layer_mark_dirty(s_face_layer);
}

static void on_message(DictionaryIterator *message, void *context) {
  Tuple *tuple;
  memcpy(&s_previous_phone, &s_phone, sizeof s_phone);
  if ((tuple = dict_find(message, MESSAGE_KEY_TEMP))) {
    copy_string_tuple(s_phone.info.temperature, sizeof s_phone.info.temperature, tuple);
    s_phone.info.have_weather = true;
  }
  if ((tuple = dict_find(message, MESSAGE_KEY_COND))) s_phone.info.condition = tuple->value->int32;
  if ((tuple = dict_find(message, MESSAGE_KEY_RISE))) s_phone.info.sunrise = tuple->value->int32;
  if ((tuple = dict_find(message, MESSAGE_KEY_SET))) s_phone.info.sunset = tuple->value->int32;
  if ((tuple = dict_find(message, MESSAGE_KEY_PLACE)))
    copy_string_tuple(s_phone.info.airport, sizeof s_phone.info.airport, tuple);
  if ((tuple = dict_find(message, MESSAGE_KEY_TZ)))
    copy_string_tuple(s_phone.info.timezone, sizeof s_phone.info.timezone, tuple);
  if ((tuple = dict_find(message, MESSAGE_KEY_EVENTS)) && tuple->type == TUPLE_BYTE_ARRAY && tuple->length) {
    const uint8_t *data = tuple->value->data, *record = data + 1, *end = data + tuple->length;
    int event_count = 0, total = *data;
    while (event_count < total && event_count < MAX_EVENTS && end - record >= EVENT_RECORD_NAME &&
           end - record >= EVENT_RECORD_NAME + record[EVENT_RECORD_NAME_LENGTH]) {
      FaceEvent *event = &s_phone.events[event_count++];
      memcpy(&event->start, record + EVENT_RECORD_START, sizeof event->start);
      memcpy(&event->end, record + EVENT_RECORD_END, sizeof event->end);
      event->all_day = record[EVENT_RECORD_ALL_DAY];
      copy_event_name(event->name, record + EVENT_RECORD_NAME, record[EVENT_RECORD_NAME_LENGTH]);
      record += EVENT_RECORD_NAME + record[EVENT_RECORD_NAME_LENGTH];
    }
    s_phone.event_count = event_count;
  }
  apply_setting(message, MESSAGE_KEY_THEME, STORAGE_THEME_KEY, &s_theme, THEME_LIGHT);
  apply_setting(message, MESSAGE_KEY_WEEK, STORAGE_SHOW_WEEK_KEY, &s_show_week, 1);
  apply_setting(message, MESSAGE_KEY_BATT_SRC, STORAGE_BATTERY_SOURCE_KEY, &s_battery_source, BATTERY_SOURCE_PHONE);
  if ((tuple = dict_find(message, MESSAGE_KEY_PBATT)) && tuple->value->int32 != s_phone_battery_percent) {
    s_phone_battery_percent = tuple->value->int32;
    layer_mark_dirty(s_face_layer);
  }
  if (memcmp(&s_previous_phone, &s_phone, sizeof s_phone)) {
    save_phone_data();
    layer_mark_dirty(s_face_layer);
  }
}

static void draw_face(Layer *layer, GContext *context) {
  FaceState state;
  state.now = time(NULL);
  state.local_time = *localtime(&state.now);
  state.steps = STEPS_UNKNOWN;
#if defined(PBL_HEALTH)
  time_t start_of_day = time_start_of_today();
  if (health_service_metric_accessible(HealthMetricStepCount, start_of_day, state.now) &
      HealthServiceAccessibilityMaskAvailable)
    state.steps = (int)health_service_sum_today(HealthMetricStepCount);
#endif
  BatteryChargeState battery = battery_state_service_peek();
  state.battery_percent = battery.charge_percent;
  state.charging = battery.is_charging;
  state.connected = connection_service_peek_pebble_app_connection();
  state.quiet_time = quiet_time_is_active();
  state.visible_height = layer_get_unobstructed_bounds(layer).size.h;
  state.phone = &s_phone;
  state.theme = s_theme;
  state.show_week = s_show_week;
  state.battery_source = s_battery_source;
  state.phone_battery_percent = s_phone_battery_percent;
  face_render(context, &state);
}

static void on_tick(struct tm *tick_time, TimeUnits changed) { layer_mark_dirty(s_face_layer); }
static void on_battery(BatteryChargeState battery) { layer_mark_dirty(s_face_layer); }
static void on_connection(bool connected) { layer_mark_dirty(s_face_layer); }
static void on_visible_area_change(void *context) { layer_mark_dirty(s_face_layer); }

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  s_face_layer = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_face_layer, draw_face);
  layer_add_child(root, s_face_layer);
}

static void window_unload(Window *window) { layer_destroy(s_face_layer); }

static void init(void) {
  load_state();
  s_window = window_create();
  window_set_window_handlers(s_window, (WindowHandlers){.load = window_load, .unload = window_unload});
  window_stack_push(s_window, false);
  tick_timer_service_subscribe(MINUTE_UNIT, on_tick);
  battery_state_service_subscribe(on_battery);
  connection_service_subscribe((ConnectionHandlers){.pebble_app_connection_handler = on_connection});
  unobstructed_area_service_subscribe((UnobstructedAreaHandlers){.did_change = on_visible_area_change}, NULL);
  app_message_register_inbox_received(on_message);
  app_message_open(app_message_inbox_size_maximum(), 0);
}

static void deinit(void) {
  tick_timer_service_unsubscribe();
  battery_state_service_unsubscribe();
  connection_service_unsubscribe();
  unobstructed_area_service_unsubscribe();
  window_destroy(s_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
