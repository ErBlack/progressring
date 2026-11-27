#pragma once
#include <pebble.h>

#define MAX_EVENTS 10
#define EVENT_NAME_SIZE 128

enum { THEME_DARK, THEME_LIGHT };
enum { BATTERY_SOURCE_WATCH, BATTERY_SOURCE_PHONE };
enum { WEATHER_UNKNOWN = 8, WEATHER_CONDITION_COUNT };
#define PHONE_BATTERY_UNKNOWN -1
#define STEPS_UNKNOWN -1

typedef struct {
  int32_t start;
  int32_t end;
  bool all_day;
  char name[EVENT_NAME_SIZE];
} FaceEvent;

typedef struct {
  bool have_weather;
  char temperature[12];
  int8_t condition;
  int32_t sunrise;
  int32_t sunset;
  char airport[8];
  char timezone[12];
} PhoneInfo;

typedef struct {
  PhoneInfo info;
  uint8_t event_count;
  FaceEvent events[MAX_EVENTS];
} PhoneData;

typedef struct {
  time_t now;
  struct tm local_time;
  int steps;
  int battery_percent;
  bool charging;
  bool connected;
  bool quiet_time;
  int visible_height;
  uint8_t theme;
  bool show_week;
  uint8_t battery_source;
  int phone_battery_percent;
  const PhoneData *phone;
} FaceState;

void face_render(GContext *context, const FaceState *state);
