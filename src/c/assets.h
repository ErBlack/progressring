#pragma once
#include <pebble.h>

typedef struct {
  uint8_t width;
  uint8_t height;
  const char *pixels;
} Icon;

#define ICON_MAX_HEIGHT 13

extern const Icon ICON_STEPS;
extern const Icon ICON_PIN;
extern const Icon ICON_CALENDAR;
extern const Icon ICON_BATTERY;
extern const Icon ICON_PHONE;
extern const Icon ICON_PHONE_DISCONNECTED;
extern const Icon ICON_QUIET_TIME;
extern const Icon ICON_CLEAR;
extern const Icon ICON_NIGHT;
extern const Icon ICON_PARTLY_CLOUDY;
extern const Icon ICON_CLOUDY;
extern const Icon ICON_LIGHT_RAIN;
extern const Icon ICON_HEAVY_RAIN;
extern const Icon ICON_LIGHT_SNOW;
extern const Icon ICON_HEAVY_SNOW;
extern const Icon ICON_SLEET;
extern const Icon ICON_UNKNOWN;
