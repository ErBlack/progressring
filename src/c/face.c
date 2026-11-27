#include "face.h"

#include "assets.h"
#include "font.h"

#define SCREEN_WIDTH 200
#define SCREEN_HEIGHT 228
#define MAX_CODEPOINTS 48

enum { RING_WIDTH = 4, HOUR_TICK_WIDTH = 2, MARK_WIDTH = 2, MARK_OVERHANG = 2, RING_GAP = 5 };
enum { TILE_GAP = 5, TILE_PADDING = 5, ICON_TEXT_GAP = 6, LINE_GAP = 5 };
enum { DIGIT_WIDTH = 37, DIGIT_THICKNESS = 9, DIGIT_GAP = 5, COLON_SLOT_WIDTH = 12, COLON_SIZE = 6 };
enum { GLYPH_ADVANCE = 8, TEXT_HEIGHT = 10, GLYPH_TOP_OFFSET = 3 };
enum { TILE_BORDER = 1 };
enum { EVENT_NAME_LINES = 2, EVENT_TEXT_ROWS = EVENT_NAME_LINES + 1 };
enum { BATTERY_LEVELS = 8, BATTERY_FILL_BOTTOM_ROW = 10, CHARGING_BOLT_TOP = 3, CHARGING_BOLT_LEFT = 2 };
enum { EMOJI_BOX_WIDTH = 32, EMOJI_BOX_HEIGHT = 48 };

#define COLOR_BLACK 0xC0
#define COLOR_WHITE 0xFF
#define COLOR_DARK_GRAY 0xD5
#define COLOR_LIGHT_GRAY 0xEA
#define COLOR_EVENT 0xF4
#define COLOR_DAY 0xF9
#define COLOR_NIGHT 0xC6

static uint8_t *s_rows[SCREEN_HEIGHT];
static uint8_t s_background, s_foreground, s_ghost_segment, s_dim_text;
static GFont s_emoji_font;
static int16_t s_row_min_x[SCREEN_HEIGHT], s_row_max_x[SCREEN_HEIGHT];
static int s_visible_height;

static inline void put_pixel(int x, int y, uint8_t color) {
  if (x < 0 || y < 0 || x >= SCREEN_WIDTH || y >= SCREEN_HEIGHT) return;
  if (x < s_row_min_x[y] || x > s_row_max_x[y]) return;
  s_rows[y][x] = color;
}

static void fill_rect(int left, int top, int right, int bottom, uint8_t color) {
  for (int y = top; y <= bottom; y++)
    for (int x = left; x <= right; x++) put_pixel(x, y, color);
}

static void stroke_rect(int left, int top, int right, int bottom, uint8_t color) {
  for (int x = left; x <= right; x++) {
    put_pixel(x, top, color);
    put_pixel(x, bottom, color);
  }
  for (int y = top; y <= bottom; y++) {
    put_pixel(left, y, color);
    put_pixel(right, y, color);
  }
}

static int min_int(int first, int second) { return first < second ? first : second; }
static int max_int(int first, int second) { return first > second ? first : second; }
static float floor_float(float value) {
  int truncated = (int)value;
  return (value < (float)truncated) ? (float)(truncated - 1) : (float)truncated;
}
static float abs_float(float value) { return value < 0 ? -value : value; }

typedef struct {
  uint16_t codepoints[MAX_CODEPOINTS];
  int count;
} Text;

static const Glyph *find_glyph(uint16_t codepoint) {
  int low = 0, high = GLYPH_COUNT - 1;
  while (low <= high) {
    int middle = (low + high) / 2;
    if (GLYPHS[middle].codepoint == codepoint) return &GLYPHS[middle];
    if (GLYPHS[middle].codepoint < codepoint)
      low = middle + 1;
    else
      high = middle - 1;
  }
  return &GLYPHS[0];
}

static uint32_t decode_utf8(const uint8_t **cursor) {
  const uint8_t *bytes = *cursor;
  uint32_t codepoint;
  if (*bytes < 0x80) {
    codepoint = *bytes++;
  } else if ((*bytes & 0xE0) == 0xC0 && bytes[1]) {
    codepoint = ((bytes[0] & 0x1F) << 6) | (bytes[1] & 0x3F);
    bytes += 2;
  } else if ((*bytes & 0xF0) == 0xE0 && bytes[1] && bytes[2]) {
    codepoint = ((bytes[0] & 0x0F) << 12) | ((bytes[1] & 0x3F) << 6) | (bytes[2] & 0x3F);
    bytes += 3;
  } else if ((*bytes & 0xF8) == 0xF0 && bytes[1] && bytes[2] && bytes[3]) {
    codepoint = ((bytes[0] & 0x07) << 18) | ((bytes[1] & 0x3F) << 12) | ((bytes[2] & 0x3F) << 6) | (bytes[3] & 0x3F);
    bytes += 4;
  } else {
    bytes++;
    while ((*bytes & 0xC0) == 0x80) bytes++;
    codepoint = '?';
  }
  *cursor = bytes;
  return codepoint;
}

static bool is_emoji_modifier(uint32_t codepoint) {
  return codepoint == 0x200D || codepoint == 0xFE0E || codepoint == 0xFE0F || codepoint == 0x20E3 ||
         (codepoint >= 0xE0000 && codepoint <= 0xE007F);
}

static bool is_emoji(uint32_t codepoint, uint32_t next_codepoint) {
  if (codepoint >= 0x1F000) return true;
  if (!((codepoint >= 0x2300 && codepoint <= 0x23FF) || (codepoint >= 0x2600 && codepoint <= 0x27BF) ||
        (codepoint >= 0x2B00 && codepoint <= 0x2BFF)))
    return false;
  return next_codepoint == 0xFE0F || find_glyph(codepoint)->codepoint != codepoint;
}

static void decode_text_with_emoji(Text *text, const char *utf8, char *emoji, size_t emoji_size) {
  text->count = 0;
  if (emoji) emoji[0] = 0;
  const uint8_t *cursor = (const uint8_t *)utf8;
  while (*cursor && text->count < MAX_CODEPOINTS) {
    const uint8_t *char_start = cursor, *lookahead;
    uint32_t codepoint = decode_utf8(&cursor);
    lookahead = cursor;
    uint32_t next_codepoint = *lookahead ? decode_utf8(&lookahead) : 0;
    if (is_emoji_modifier(codepoint)) continue;
    if (is_emoji(codepoint, next_codepoint)) {
      size_t length = cursor - char_start;
      if (emoji && !emoji[0] && length < emoji_size) {
        memcpy(emoji, char_start, length);
        emoji[length] = 0;
      }
      continue;
    }
    text->codepoints[text->count++] = codepoint > 0xFFFF ? '?' : codepoint;
  }
}

static void decode_text(Text *text, const char *utf8) { decode_text_with_emoji(text, utf8, NULL, 0); }

static void glyph_ink_columns(uint16_t codepoint, int *first_column, int *last_column) {
  const Glyph *glyph = find_glyph(codepoint);
  int first = GLYPH_COLUMNS, last = -1;
  for (int column = 0; column < GLYPH_COLUMNS; column++)
    for (int row = 0; row < GLYPH_ROWS; row++)
      if (glyph->rows[row] & (1 << (GLYPH_COLUMNS - 1 - column))) {
        if (column < first) first = column;
        if (column > last) last = column;
      }
  if (last < 0) {
    first = 0;
    last = GLYPH_COLUMNS - 1;
  }
  *first_column = first;
  *last_column = last;
}

static int ink_width(const Text *text) {
  if (!text->count) return 0;
  int first_glyph_first, first_glyph_last, last_glyph_first, last_glyph_last;
  glyph_ink_columns(text->codepoints[0], &first_glyph_first, &first_glyph_last);
  glyph_ink_columns(text->codepoints[text->count - 1], &last_glyph_first, &last_glyph_last);
  return (text->count - 1) * GLYPH_ADVANCE + last_glyph_last - first_glyph_first + 1;
}

static int ink_width_utf8(const char *utf8) {
  Text text;
  decode_text(&text, utf8);
  return ink_width(&text);
}

static void draw_glyphs(int left, int top, const Text *text, uint8_t color) {
  for (int index = 0; index < text->count; index++) {
    const Glyph *glyph = find_glyph(text->codepoints[index]);
    for (int row = 0; row < GLYPH_ROWS; row++)
      for (int column = 0; column < GLYPH_COLUMNS; column++)
        if (glyph->rows[row] & (1 << (GLYPH_COLUMNS - 1 - column)))
          put_pixel(left + index * GLYPH_ADVANCE + column, top - GLYPH_TOP_OFFSET + row, color);
  }
}

static void draw_text(int left, int top, const Text *text, uint8_t color) {
  if (!text->count) return;
  int first_column, last_column;
  glyph_ink_columns(text->codepoints[0], &first_column, &last_column);
  draw_glyphs(left - first_column, top, text, color);
}

static void draw_text_right(int right, int top, const Text *text, uint8_t color) {
  if (!text->count) return;
  int first_column, last_column;
  glyph_ink_columns(text->codepoints[text->count - 1], &first_column, &last_column);
  draw_glyphs(right - (text->count - 1) * GLYPH_ADVANCE - last_column, top, text, color);
}

static void draw_text_utf8(int left, int top, const char *utf8, uint8_t color) {
  Text text;
  decode_text(&text, utf8);
  draw_text(left, top, &text, color);
}
static void draw_text_right_utf8(int right, int top, const char *utf8, uint8_t color) {
  Text text;
  decode_text(&text, utf8);
  draw_text_right(right, top, &text, color);
}

static void draw_icon(int left, int top, const Icon *icon, uint8_t color) {
  for (int row = 0; row < icon->height; row++)
    for (int column = 0; column < icon->width; column++)
      if (icon->pixels[row * icon->width + column] == '#') put_pixel(left + column, top + row, color);
}

static const char *CHARGING_BOLT[] = {"...##", "..##.", ".##..", "#####", "#####", "..##.", ".##..", "##..."};

static void battery_icon_pixels(char *pixels, int percent, bool charging) {
  const Icon *icon = &ICON_BATTERY;
  int filled_rows = (BATTERY_LEVELS * percent + 50) / 100;
  for (int row = 0; row < icon->height; row++)
    for (int column = 0; column < icon->width; column++) {
      char pixel = icon->pixels[row * icon->width + column];
      if (pixel == 'f')
        pixel = (charging ? CHARGING_BOLT[row - CHARGING_BOLT_TOP][column - CHARGING_BOLT_LEFT] == '#'
                          : (BATTERY_FILL_BOTTOM_ROW - row) < filled_rows)
                    ? '#'
                    : '.';
      pixels[row * icon->width + column] = pixel;
    }
}

static const char *DIGIT_SEGMENTS[10] = {"abcdef", "bc",     "abged", "abgcd",   "fgbc",
                                         "afgcd",  "afgedc", "abc",   "abcdefg", "abcdfg"};

static void segment_pixel(int x, int y, bool ghost) {
  if (ghost) {
    if (!((x + y) & 1)) put_pixel(x, y, s_ghost_segment);
  } else
    put_pixel(x, y, s_foreground);
}

static void horizontal_segment(int left, int right, int center_y, bool ghost) {
  for (int offset = -DIGIT_THICKNESS / 2; offset <= DIGIT_THICKNESS / 2; offset++) {
    int inset = offset < 0 ? -offset : offset;
    for (int x = left + inset + 2; x < right - inset - 1; x++) segment_pixel(x, center_y + offset, ghost);
  }
}

static void vertical_segment(int center_x, int top, int bottom, bool ghost) {
  for (int offset = -DIGIT_THICKNESS / 2; offset <= DIGIT_THICKNESS / 2; offset++) {
    int inset = offset < 0 ? -offset : offset;
    for (int y = top + inset + 2; y < bottom - inset - 1; y++) segment_pixel(center_x + offset, y, ghost);
  }
}

static void draw_segment(char segment, int left, int right, int top, int middle, int bottom, bool ghost) {
  switch (segment) {
    case 'a':
      horizontal_segment(left, right, top, ghost);
      break;
    case 'g':
      horizontal_segment(left, right, middle, ghost);
      break;
    case 'd':
      horizontal_segment(left, right, bottom, ghost);
      break;
    case 'f':
      vertical_segment(left, top, middle, ghost);
      break;
    case 'b':
      vertical_segment(right, top, middle, ghost);
      break;
    case 'e':
      vertical_segment(left, middle, bottom, ghost);
      break;
    case 'c':
      vertical_segment(right, middle, bottom, ghost);
      break;
  }
}

static void draw_digit(int digit_left, int value, int top, int middle, int bottom) {
  int left = digit_left + DIGIT_THICKNESS / 2, right = digit_left + DIGIT_WIDTH - 1 - DIGIT_THICKNESS / 2;
  for (const char *segment = "abcdefg"; *segment; segment++)
    draw_segment(*segment, left, right, top, middle, bottom, !strchr(DIGIT_SEGMENTS[value], *segment));
}

static int s_side_width, s_side_height;
static int s_perimeter, s_side_start[4];

static float wrap_perimeter(float position) { return position - floor_float(position / s_perimeter) * s_perimeter; }
static int clamp_index(int value, int count) { return min_int(max_int(value, 0), count - 1); }

static int perimeter_cell_at(int x, int y) {
  int edge_distance_x = min_int(x, SCREEN_WIDTH - 1 - x), edge_distance_y = min_int(y, s_visible_height - 1 - y);
  if (edge_distance_y <= edge_distance_x && 2 * y < s_visible_height - 1)
    return (s_side_start[3] + clamp_index(x - RING_WIDTH, s_side_width)) % s_perimeter;
  if (edge_distance_x < edge_distance_y && 2 * x > SCREEN_WIDTH - 1)
    return s_side_start[0] + clamp_index(y - RING_WIDTH, s_side_height);
  if (edge_distance_y <= edge_distance_x)
    return s_side_start[1] + clamp_index(SCREEN_WIDTH - 1 - RING_WIDTH - x, s_side_width);
  return s_side_start[2] + clamp_index(s_visible_height - 1 - RING_WIDTH - y, s_side_height);
}

static void side_pixel(int side, int offset, int depth, int *x, int *y) {
  switch (side) {
    case 0:
      *x = SCREEN_WIDTH - 1 - depth;
      *y = RING_WIDTH + offset;
      break;
    case 1:
      *x = SCREEN_WIDTH - 1 - RING_WIDTH - offset;
      *y = s_visible_height - 1 - depth;
      break;
    case 2:
      *x = depth;
      *y = s_visible_height - 1 - RING_WIDTH - offset;
      break;
    default:
      *x = RING_WIDTH + offset;
      *y = depth;
      break;
  }
}

static float hour_to_perimeter(float hour) { return hour / (float)HOURS_PER_DAY * s_perimeter; }

static float snap_symmetric(float position) {
  position = wrap_perimeter(position);
  float axis = position < s_perimeter / 2 ? s_perimeter / 4.0f : 3 * s_perimeter / 4.0f, distance = position - axis;
  float whole = floor_float(abs_float(distance) + 0.5f - 1e-4f);
  return axis + (distance > 0 ? whole : distance < 0 ? -whole : 0);
}

static int mark_half_cell(float hour, int width) {
  int half_cell = (int)(2 * snap_symmetric(hour_to_perimeter(hour)));
  for (int side = 0; side < 4; side++) {
    int distance = (half_cell - 2 * s_side_start[side] + 3 * s_perimeter) % (2 * s_perimeter) - s_perimeter;
    if (abs(distance) < width) half_cell = 2 * s_side_start[side] + width;
  }
  return half_cell;
}

static void draw_notch(int center_half_cell, int first_depth, int last_depth, uint8_t color, int width) {
  for (int half_cell = (center_half_cell - width + 1) | 1; half_cell < center_half_cell + width; half_cell += 2) {
    int cell = (half_cell + 2 * s_perimeter) % (2 * s_perimeter) / 2;
    for (int side = 0; side < 4; side++) {
      int offset = cell - s_side_start[side];
      if (offset < 0) offset += s_perimeter;
      if (offset >= ((side & 1) ? s_side_width : s_side_height)) continue;
      for (int depth = first_depth; depth <= last_depth; depth++) {
        int x, y;
        side_pixel(side, offset, depth, &x, &y);
        put_pixel(x, y, color);
      }
      break;
    }
  }
}

typedef struct {
  float start_hour, end_hour;
  const FaceEvent *source;
} RingEvent;

static void format_clock(char *out, size_t size, time_t timestamp) {
  struct tm *local = localtime(&timestamp);
  snprintf(out, size, "%02d:%02d", local->tm_hour, local->tm_min);
}

static void format_duration(char *out, size_t size, int minutes) {
  if (minutes < 0) minutes = 0;
  if (minutes >= MINUTES_PER_HOUR)
    snprintf(out, size, "%dH %02dM", minutes / MINUTES_PER_HOUR, minutes % MINUTES_PER_HOUR);
  else
    snprintf(out, size, "%dM", minutes);
}

static bool is_daytime(float hour, float sunrise, float sunset) {
  return sunrise <= sunset ? hour >= sunrise && hour < sunset : hour >= sunrise || hour < sunset;
}

static int round_to_int(float value) { return (int)floor_float(value + 0.5f); }
static int ceil_to_int(float value) { return -(int)floor_float(-value); }

static int days_in_year(int year) { return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0 ? 366 : 365; }

static int iso_week(const struct tm *date) {
  int year = date->tm_year + 1900, thursday = date->tm_yday - (date->tm_wday + 6) % 7 + 3;
  if (thursday < 0)
    thursday += days_in_year(year - 1);
  else if (thursday >= days_in_year(year))
    thursday -= days_in_year(year);
  return thursday / 7 + 1;
}

static void draw_tile(int left, int top, int right, int height, int vertical_padding, const Icon *icon, int icon_slot,
                      bool center_icon, const char *label) {
  int content_left = left + TILE_BORDER + TILE_PADDING, content_top = top + TILE_BORDER + vertical_padding;
  int content_height = height - 2 * TILE_BORDER - 2 * vertical_padding;
  stroke_rect(left, top, right, top + height - 1, s_foreground);
  if (!icon_slot) icon_slot = icon->width;
  draw_icon(content_left + (center_icon ? (icon_slot - icon->width) >> 1 : 0),
            content_top + ((content_height - icon->height) >> 1), icon, s_foreground);
  if (label)
    draw_text_utf8(content_left + icon_slot + ICON_TEXT_GAP, content_top + ((content_height - TEXT_HEIGHT) >> 1), label,
                   s_foreground);
}

static const Icon *WEATHER_ICONS[WEATHER_CONDITION_COUNT] = {&ICON_CLEAR,      &ICON_PARTLY_CLOUDY, &ICON_CLOUDY,
                                                             &ICON_LIGHT_RAIN, &ICON_HEAVY_RAIN,    &ICON_LIGHT_SNOW,
                                                             &ICON_HEAVY_SNOW, &ICON_SLEET,         &ICON_UNKNOWN};

static void push_line(Text *lines, int *line_count, const Text *line) {
  if (*line_count < EVENT_NAME_LINES) lines[*line_count] = *line;
  (*line_count)++;
}

static int wrap_words(const Text *text, int max_chars, Text lines[EVENT_NAME_LINES]) {
  int line_count = 0, index = 0;
  Text current = {.count = 0};
  while (index < text->count) {
    while (index < text->count && text->codepoints[index] == ' ') index++;
    int word_start = index;
    while (index < text->count && text->codepoints[index] != ' ') index++;
    while (index - word_start > max_chars) {
      if (current.count) {
        push_line(lines, &line_count, &current);
        current.count = 0;
      }
      Text piece = {.count = max_chars};
      memcpy(piece.codepoints, text->codepoints + word_start, max_chars * sizeof(uint16_t));
      push_line(lines, &line_count, &piece);
      word_start += max_chars;
    }
    int word_length = index - word_start;
    if (!word_length) continue;
    if (current.count && current.count + 1 + word_length > max_chars) {
      push_line(lines, &line_count, &current);
      current.count = 0;
    }
    if (current.count) current.codepoints[current.count++] = ' ';
    memcpy(current.codepoints + current.count, text->codepoints + word_start, word_length * sizeof(uint16_t));
    current.count += word_length;
  }
  if (current.count) push_line(lines, &line_count, &current);
  if (line_count > EVENT_NAME_LINES) {
    line_count = EVENT_NAME_LINES;
    Text *last_line = &lines[EVENT_NAME_LINES - 1];
    if (last_line->count >= max_chars) last_line->count = max_chars - 1;
    last_line->codepoints[last_line->count++] = 0x2026;
  }
  return line_count;
}

static int text_row_y(int content_top, int content_height, int row_count, int row) {
  int gap = LINE_GAP;
  while ((content_height - TEXT_HEIGHT * row_count - (row_count - 1) * gap) % 2) gap++;
  return content_top + (content_height - TEXT_HEIGHT * row_count - (row_count - 1) * gap) / 2 +
         row * (TEXT_HEIGHT + gap);
}

enum { DIGIT_HEIGHT = 2 * DIGIT_WIDTH - DIGIT_THICKNESS };
enum {
  ROW_TILE_CONTENT = 2 * TILE_BORDER + (ICON_MAX_HEIGHT > TEXT_HEIGHT ? ICON_MAX_HEIGHT : TEXT_HEIGHT),
  CLOCK_TILE_CONTENT = 2 * TILE_BORDER + DIGIT_HEIGHT + TEXT_HEIGHT,
  EVENT_CONTENT_HEIGHT = EVENT_TEXT_ROWS * TEXT_HEIGHT + (EVENT_TEXT_ROWS - 1) * LINE_GAP,
  EVENT_TILE_HEIGHT = 2 * TILE_BORDER + 2 * TILE_PADDING + EVENT_CONTENT_HEIGHT
};
enum { MAX_PADDING = 30, UNEVEN_PADDING_PENALTY = 49, ROW_PADDING_COUNT = 2, CLOCK_PADDING_COUNT = 3 };
enum { PADDING_SLOT_COUNT = 2 * ROW_PADDING_COUNT + CLOCK_PADDING_COUNT };

static const char *CALENDAR_EMOJIS[] = {"📅", "📆", "🗓"};

enum { FONT_SHORT_OFFSETS = 1 };

typedef struct __attribute__((packed)) {
  uint8_t version, max_height;
  uint16_t glyph_count, wildcard_codepoint;
  uint8_t hash_table_size, codepoint_bytes, header_size, features;
} FontHeader;

typedef struct __attribute__((packed)) {
  uint8_t hash, count;
  uint16_t offset;
} FontHashBucket;

static bool emoji_font_has_glyph(uint32_t codepoint) {
  ResHandle font = resource_get_handle(RESOURCE_ID_EMOJI_18);
  FontHeader header;
  resource_load_byte_range(font, 0, (uint8_t *)&header, sizeof header);
  FontHashBucket bucket;
  uint32_t buckets_start = header.header_size;
  resource_load_byte_range(font, buckets_start + codepoint % header.hash_table_size * sizeof bucket, (uint8_t *)&bucket,
                           sizeof bucket);
  uint32_t entries_start = buckets_start + header.hash_table_size * sizeof bucket + bucket.offset;
  int entry_size = header.codepoint_bytes + (header.features & FONT_SHORT_OFFSETS ? 2 : 4);
  for (int index = 0; index < bucket.count; index++) {
    uint32_t entry_codepoint = 0;
    resource_load_byte_range(font, entries_start + index * entry_size, (uint8_t *)&entry_codepoint,
                             header.codepoint_bytes);
    if (entry_codepoint == codepoint) return true;
  }
  return false;
}

typedef struct {
  time_t midnight;
  float now_hour, sunrise_hour, sunset_hour;
} DayTimes;

typedef struct {
  RingEvent ring[MAX_EVENTS];
  int ring_count;
  const RingEvent *current;
  const FaceEvent *next;
  const FaceEvent *all_day;
} DayEvents;

typedef struct {
  int left, right, top, bottom;
  bool obstructed;
  int top_padding, clock_padding, bottom_padding;
  int top_tile_height, clock_tile_height, bottom_tile_height;
  int cursor_y;
} Layout;

typedef struct {
  char text[8];
  GRect box;
  int target_left, target_top;
  uint8_t color;
} Emoji;

static void set_theme(uint8_t theme) {
  bool light_theme = theme == THEME_LIGHT;
  s_background = light_theme ? COLOR_WHITE : COLOR_BLACK;
  s_foreground = light_theme ? COLOR_BLACK : COLOR_WHITE;
  s_ghost_segment = light_theme ? COLOR_LIGHT_GRAY : COLOR_DARK_GRAY;
  s_dim_text = light_theme ? COLOR_DARK_GRAY : COLOR_LIGHT_GRAY;
}

static void clear_frame(GBitmap *framebuffer) {
  for (int y = 0; y < SCREEN_HEIGHT; y++) {
    GBitmapDataRowInfo row = gbitmap_get_data_row_info(framebuffer, y);
    s_rows[y] = row.data;
    s_row_min_x[y] = row.min_x;
    s_row_max_x[y] = row.max_x;
    for (int x = row.min_x; x <= row.max_x; x++) row.data[x] = s_background;
  }
}

static void set_ring_geometry(int visible_height) {
  s_visible_height = min_int(visible_height, SCREEN_HEIGHT);
  s_side_width = SCREEN_WIDTH - 2 * RING_WIDTH;
  s_side_height = s_visible_height - 2 * RING_WIDTH;
  s_perimeter = 2 * s_side_width + 2 * s_side_height;
  s_side_start[0] = s_side_width / 2;
  s_side_start[1] = s_side_start[0] + s_side_height;
  s_side_start[2] = 3 * s_side_width / 2 + s_side_height;
  s_side_start[3] = 3 * s_side_width / 2 + 2 * s_side_height;
}

static void compute_day_times(const FaceState *state, DayTimes *times) {
  const PhoneInfo *info = &state->phone->info;
  times->midnight = state->now - (state->local_time.tm_hour * SECONDS_PER_HOUR +
                                  state->local_time.tm_min * SECONDS_PER_MINUTE + state->local_time.tm_sec);
  times->now_hour = state->local_time.tm_hour + state->local_time.tm_min / (float)MINUTES_PER_HOUR;
  bool have_sun = info->sunrise > 0 && info->sunset > 0;
  times->sunrise_hour = have_sun ? (info->sunrise - times->midnight) / (float)SECONDS_PER_HOUR : 0;
  times->sunset_hour = have_sun ? (info->sunset - times->midnight) / (float)SECONDS_PER_HOUR : 0;
  times->sunrise_hour -= HOURS_PER_DAY * floor_float(times->sunrise_hour / HOURS_PER_DAY);
  times->sunset_hour -= HOURS_PER_DAY * floor_float(times->sunset_hour / HOURS_PER_DAY);
}

static void find_events(const FaceState *state, time_t midnight, DayEvents *events) {
  const PhoneData *phone = state->phone;
  events->ring_count = 0;
  events->all_day = NULL;
  for (int index = 0; index < phone->event_count; index++) {
    const FaceEvent *event = &phone->events[index];
    if (event->all_day) {
      if (!events->all_day && event->start <= state->now && state->now < event->end) events->all_day = event;
      continue;
    }
    float start_hour = (event->start - midnight) / (float)SECONDS_PER_HOUR,
          end_hour = (event->end - midnight) / (float)SECONDS_PER_HOUR;
    if (start_hour >= HOURS_PER_DAY || end_hour <= 0) continue;
    RingEvent *ring_event = &events->ring[events->ring_count++];
    ring_event->start_hour = start_hour < 0 ? 0 : start_hour;
    ring_event->end_hour = end_hour > HOURS_PER_DAY ? HOURS_PER_DAY : end_hour;
    ring_event->source = event;
  }
  events->current = NULL;
  for (int index = 0; index < events->ring_count && !events->current; index++)
    if (events->ring[index].source->start <= state->now && state->now < events->ring[index].source->end)
      events->current = &events->ring[index];
  events->next = NULL;
  for (int index = 0; index < phone->event_count && !events->next; index++) {
    const FaceEvent *event = &phone->events[index];
    if (!event->all_day && event->start > state->now && event->start < midnight + 2 * SECONDS_PER_DAY)
      events->next = event;
  }
}

static void draw_ring(const FaceState *state, const DayTimes *times, const DayEvents *events) {
  float sunrise_position = hour_to_perimeter(times->sunrise_hour),
        sunset_position = hour_to_perimeter(times->sunset_hour);
  bool day_wraps = sunrise_position > sunset_position;
  int sunrise_cell = ceil_to_int(sunrise_position), sunset_cell = ceil_to_int(sunset_position);
  int now_cell = ceil_to_int(hour_to_perimeter(times->now_hour));
  const uint8_t ring_colors[2][2] = {{COLOR_DARK_GRAY, COLOR_NIGHT}, {COLOR_LIGHT_GRAY, COLOR_DAY}};
  bool show_current = state->connected && events->current;
  int current_first_cell = show_current ? ceil_to_int(hour_to_perimeter(events->current->start_hour) - 0.5f) : 0;
  int current_end_cell = show_current ? ceil_to_int(hour_to_perimeter(events->current->end_hour) - 0.5f) : 0;
  for (int y = 0; y < s_visible_height; y++)
    for (int x = 0; x < SCREEN_WIDTH; x++) {
      if (y >= RING_WIDTH && y < s_visible_height - RING_WIDTH && x >= RING_WIDTH && x < SCREEN_WIDTH - RING_WIDTH) {
        x = SCREEN_WIDTH - RING_WIDTH - 1;
        continue;
      }
      int cell = perimeter_cell_at(x, y);
      if (show_current && cell >= current_first_cell && cell < current_end_cell) {
        put_pixel(x, y, COLOR_EVENT);
        continue;
      }
      bool day = day_wraps ? cell >= sunrise_cell || cell < sunset_cell : cell >= sunrise_cell && cell < sunset_cell;
      put_pixel(x, y, ring_colors[day][cell >= now_cell]);
    }

  for (int hour = 0; hour < HOURS_PER_DAY; hour++) {
    int tick_half_cell = mark_half_cell(hour, HOUR_TICK_WIDTH);
    draw_notch(tick_half_cell, 0, 0, s_background, HOUR_TICK_WIDTH);
    draw_notch(tick_half_cell, RING_WIDTH - 1, RING_WIDTH - 1, s_background, HOUR_TICK_WIDTH);
  }
  if (state->connected)
    for (int index = 0; index < events->ring_count; index++)
      if (events->ring[index].source->start > state->now)
        draw_notch(mark_half_cell(events->ring[index].start_hour, MARK_WIDTH), 0, RING_WIDTH - 1 + MARK_OVERHANG,
                   COLOR_EVENT, MARK_WIDTH);
  draw_notch(mark_half_cell(times->now_hour, MARK_WIDTH), 0, RING_WIDTH - 1 + MARK_OVERHANG, s_foreground, MARK_WIDTH);
}

static void choose_paddings(Layout *layout) {
  layout->top_padding = layout->clock_padding = layout->bottom_padding = TILE_PADDING;
  if (!layout->obstructed) return;
  int free_height = (layout->bottom - layout->top + 1) - 2 * TILE_GAP - 2 * ROW_TILE_CONTENT - CLOCK_TILE_CONTENT;
  int32_t best_score = -1;
  for (int top = 0; top <= MAX_PADDING; top++)
    for (int bottom = 0; bottom <= MAX_PADDING; bottom++) {
      int clock_total = free_height - ROW_PADDING_COUNT * top - ROW_PADDING_COUNT * bottom;
      if (clock_total < 0 || clock_total % CLOCK_PADDING_COUNT) continue;
      int clock = clock_total / CLOCK_PADDING_COUNT,
          paddings[PADDING_SLOT_COUNT] = {top, top, clock, clock, clock, bottom, bottom}, sum = 0;
      for (int index = 0; index < PADDING_SLOT_COUNT; index++) sum += paddings[index];
      int32_t score = top != bottom ? UNEVEN_PADDING_PENALTY : 0;
      for (int index = 0; index < PADDING_SLOT_COUNT; index++) {
        int deviation = PADDING_SLOT_COUNT * paddings[index] - sum;
        score += 2 * deviation * deviation;
      }
      if (best_score < 0 || score < best_score) {
        best_score = score;
        layout->top_padding = top;
        layout->clock_padding = clock;
        layout->bottom_padding = bottom;
      }
    }
}

static void init_layout(Layout *layout) {
  layout->left = RING_WIDTH + RING_GAP;
  layout->right = SCREEN_WIDTH - 1 - layout->left;
  layout->top = layout->left;
  layout->bottom = s_visible_height - 1 - layout->left;
  layout->obstructed = s_visible_height < SCREEN_HEIGHT;
  choose_paddings(layout);
  layout->top_tile_height = ROW_TILE_CONTENT + ROW_PADDING_COUNT * layout->top_padding;
  layout->bottom_tile_height = ROW_TILE_CONTENT + ROW_PADDING_COUNT * layout->bottom_padding;
  layout->clock_tile_height = CLOCK_TILE_CONTENT + CLOCK_PADDING_COUNT * layout->clock_padding;
  if (!layout->obstructed)
    layout->clock_tile_height += (layout->bottom - layout->top + 1) -
                                 (2 * layout->top_tile_height + CLOCK_TILE_CONTENT +
                                  CLOCK_PADDING_COUNT * layout->clock_padding + EVENT_TILE_HEIGHT + 3 * TILE_GAP);
  layout->cursor_y = layout->top;
}

static void draw_top_row(Layout *layout, const FaceState *state, const DayTimes *times) {
  const PhoneInfo *info = &state->phone->info;
  int top = layout->cursor_y, height = layout->top_tile_height, padding = layout->top_padding;
  int weather_icon_width = ICON_NIGHT.width;
  for (int index = 0; index < WEATHER_CONDITION_COUNT; index++)
    weather_icon_width = max_int(weather_icon_width, WEATHER_ICONS[index]->width);
  int airport_tile_left = layout->left + 2 * TILE_BORDER + 2 * TILE_PADDING + weather_icon_width + ICON_TEXT_GAP +
                          ink_width_utf8("-99°C") + TILE_GAP;

  bool weather_known = state->connected && info->have_weather;
  bool night = !is_daytime(times->now_hour, times->sunrise_hour, times->sunset_hour);
  const Icon *weather_icon = &ICON_CLOUDY;
  if (weather_known) {
    int condition =
        (info->condition >= 0 && info->condition < WEATHER_CONDITION_COUNT) ? info->condition : WEATHER_UNKNOWN;
    weather_icon = (condition == 0 && night) ? &ICON_NIGHT : WEATHER_ICONS[condition];
  }
  draw_tile(layout->left, top, airport_tile_left - TILE_GAP - 1, height, padding, weather_icon, weather_icon_width,
            weather_icon == &ICON_UNKNOWN, weather_known ? info->temperature : "--");

  int airport_text_width =
      layout->right - airport_tile_left + 1 - 2 * TILE_BORDER - 2 * TILE_PADDING - ICON_PIN.width - ICON_TEXT_GAP;
  const char *airport = info->airport[0] ? info->airport : "--";
  draw_tile(airport_tile_left, top, layout->right, height, padding, &ICON_PIN, 0, false, airport);
  Text airport_text, timezone_text;
  decode_text(&airport_text, airport);
  decode_text(&timezone_text, info->timezone);
  int airport_width = ink_width(&airport_text);
  if (airport_width + GLYPH_ADVANCE + ink_width(&timezone_text) > airport_text_width &&
      strncmp(info->timezone, "UTC", 3) == 0)
    decode_text(&timezone_text, info->timezone + 3);
  if (airport_width + GLYPH_ADVANCE + ink_width(&timezone_text) <= airport_text_width)
    draw_text(
        airport_tile_left + TILE_BORDER + TILE_PADDING + ICON_PIN.width + ICON_TEXT_GAP + airport_width + GLYPH_ADVANCE,
        top + TILE_BORDER + padding + ((height - 2 * TILE_BORDER - 2 * padding - TEXT_HEIGHT) >> 1), &timezone_text,
        s_foreground);
  layout->cursor_y += height + TILE_GAP;
}

static void draw_clock(Layout *layout, const FaceState *state) {
  static const char *WEEKDAYS[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
  static const char *MONTHS[12] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
  const struct tm *local_time = &state->local_time;
  int top = layout->cursor_y, height = layout->clock_tile_height, padding = layout->clock_padding;
  int extra_height = height - CLOCK_TILE_CONTENT - CLOCK_PADDING_COUNT * padding;
  stroke_rect(layout->left, top, layout->right, top + height - 1, s_foreground);

  int digits_width = 4 * DIGIT_WIDTH + 2 * DIGIT_GAP + COLON_SLOT_WIDTH;
  int digits_left =
      layout->left + TILE_BORDER + (layout->right - layout->left + 1 - 2 * TILE_BORDER - digits_width) / 2;
  int digit_lefts[4] = {digits_left, digits_left + DIGIT_WIDTH + DIGIT_GAP,
                        digits_left + 2 * DIGIT_WIDTH + DIGIT_GAP + COLON_SLOT_WIDTH,
                        digits_left + 3 * DIGIT_WIDTH + 2 * DIGIT_GAP + COLON_SLOT_WIDTH};
  int digits_top = top + TILE_BORDER + padding;
  int digit_values[4] = {local_time->tm_hour / 10, local_time->tm_hour % 10, local_time->tm_min / 10,
                         local_time->tm_min % 10};
  int segment_top = digits_top + DIGIT_THICKNESS / 2,
      segment_bottom = digits_top + DIGIT_HEIGHT - 1 - DIGIT_THICKNESS / 2;
  int segment_middle = (segment_top + segment_bottom) / 2;
  for (int index = 0; index < 4; index++)
    draw_digit(digit_lefts[index], digit_values[index], segment_top, segment_middle, segment_bottom);
  int colon_left = digits_left + 2 * DIGIT_WIDTH + DIGIT_GAP + (COLON_SLOT_WIDTH - COLON_SIZE) / 2;
  int colon_tops[2] = {(segment_top + segment_middle) / 2 - (COLON_SIZE - 1) / 2,
                       (segment_middle + segment_bottom) / 2 - (COLON_SIZE - 1) / 2};
  for (int index = 0; index < 2; index++)
    fill_rect(colon_left, colon_tops[index], colon_left + COLON_SIZE - 1, colon_tops[index] + COLON_SIZE - 1,
              s_foreground);

  int date_row_y = digits_top + DIGIT_HEIGHT + padding + extra_height;
  draw_text_utf8(layout->left + TILE_BORDER + TILE_PADDING, date_row_y, WEEKDAYS[local_time->tm_wday], s_foreground);
  char date[16];
  snprintf(date, sizeof date, "%02d %s %d", local_time->tm_mday, MONTHS[local_time->tm_mon],
           local_time->tm_year + 1900);
  draw_text_right_utf8(layout->right - TILE_BORDER - TILE_PADDING, date_row_y, date, s_foreground);
  if (state->show_week) {
    char week[12];
    snprintf(week, sizeof week, "W%02d", iso_week(local_time));
    int week_area_left = layout->left + TILE_BORDER + TILE_PADDING + ink_width_utf8(WEEKDAYS[local_time->tm_wday]);
    int week_area_right = layout->right - TILE_PADDING - ink_width_utf8(date);
    draw_text_utf8(week_area_left + (week_area_right - week_area_left - ink_width_utf8(week)) / 2, date_row_y, week,
                   s_foreground);
  }
  layout->cursor_y += height + TILE_GAP;
}

static void draw_event_tile(Layout *layout, const FaceState *state, const DayTimes *times, const DayEvents *events,
                            Emoji *emoji) {
  int top = layout->cursor_y;
  bool event_live = events->current && state->connected;
  uint8_t accent = event_live ? COLOR_EVENT : s_foreground;
  stroke_rect(layout->left, top, layout->right, top + EVENT_TILE_HEIGHT - 1, accent);
  int content_left = layout->left + TILE_BORDER + TILE_PADDING, content_top = top + TILE_BORDER + TILE_PADDING;
  int text_left = content_left + ICON_CALENDAR.width + ICON_TEXT_GAP;
  const FaceEvent *shown_event =
      events->current ? events->current->source
      : events->next && (events->next->start < times->midnight + SECONDS_PER_DAY || !events->all_day) ? events->next
                                                                                                      : events->all_day;
  Text name, lines[EVENT_NAME_LINES];
  int line_count = -1;
  if (state->connected && shown_event) {
    decode_text_with_emoji(&name, shown_event->name, emoji->text, sizeof emoji->text);
    for (size_t index = 0; index < ARRAY_LENGTH(CALENDAR_EMOJIS); index++)
      if (!strcmp(emoji->text, CALENDAR_EMOJIS[index])) emoji->text[0] = 0;
    const uint8_t *emoji_cursor = (const uint8_t *)emoji->text;
    if (emoji->text[0] && !emoji_font_has_glyph(decode_utf8(&emoji_cursor))) emoji->text[0] = 0;
    line_count = wrap_words(&name, (layout->right - TILE_PADDING - text_left + 1) / GLYPH_ADVANCE, lines);
  }
  int one_row_y = text_row_y(content_top, EVENT_CONTENT_HEIGHT, 1, 0), row_y[EVENT_TEXT_ROWS];
  for (int row = 0; row < EVENT_TEXT_ROWS; row++)
    row_y[row] = text_row_y(content_top, EVENT_CONTENT_HEIGHT, EVENT_TEXT_ROWS, row);
  int single_name_y = (row_y[0] + row_y[EVENT_NAME_LINES - 1]) / 2;
  int icon_top = (line_count < 0                   ? one_row_y
                  : line_count == EVENT_NAME_LINES ? row_y[0]
                                                   : single_name_y) -
                 (ICON_CALENDAR.height - TEXT_HEIGHT + 1) / 2;
  if (emoji->text[0]) {
    emoji->box = GRect(layout->left + TILE_BORDER, content_top,
                       min_int(text_left - 1 - TILE_BORDER - layout->left, EMOJI_BOX_WIDTH),
                       min_int(EVENT_CONTENT_HEIGHT, EMOJI_BOX_HEIGHT));
    emoji->target_left = content_left;
    emoji->target_top = icon_top + (ICON_CALENDAR.height - TEXT_HEIGHT + 1) / 2;
    emoji->color = accent;
  } else
    draw_icon(content_left, icon_top, &ICON_CALENDAR, accent);
  if (!state->connected || !shown_event) {
    draw_text_utf8(text_left, one_row_y, state->connected ? "NO EVENTS" : "NO DATA", s_dim_text);
  } else {
    char remaining[16] = "", span[24];
    if (shown_event->all_day)
      snprintf(span, sizeof span, "ALL DAY");
    else {
      format_duration(remaining, sizeof remaining,
                      round_to_int(((event_live ? shown_event->end : shown_event->start) - state->now) /
                                   (float)SECONDS_PER_MINUTE));
      char start_text[8], end_text[8];
      format_clock(start_text, sizeof start_text, shown_event->start);
      format_clock(end_text, sizeof end_text, shown_event->end);
      snprintf(span, sizeof span, "%s-%s", start_text, end_text);
    }
    if (!line_count) draw_text_utf8(text_left, single_name_y, "NO TITLE", s_dim_text);
    for (int line = 0; line < line_count; line++)
      draw_text(text_left, line_count == 1 ? single_name_y : row_y[line], &lines[line], s_foreground);
    draw_text_utf8(text_left, row_y[EVENT_TEXT_ROWS - 1], span, s_foreground);
    draw_text_right_utf8(layout->right - TILE_BORDER - TILE_PADDING, row_y[EVENT_TEXT_ROWS - 1], remaining,
                         s_foreground);
  }
  layout->cursor_y += EVENT_TILE_HEIGHT + TILE_GAP;
}

static void draw_status_row(const Layout *layout, const FaceState *state) {
  int top = layout->cursor_y, height = layout->bottom_tile_height, padding = layout->bottom_padding;
  const Icon *status_icons[] = {&ICON_PHONE_DISCONNECTED, &ICON_QUIET_TIME, &ICON_PHONE};
  int status_icon_slot = 0;
  for (size_t index = 0; index < ARRAY_LENGTH(status_icons); index++)
    status_icon_slot = max_int(status_icon_slot, status_icons[index]->width);
  bool show_phone_battery = state->battery_source == BATTERY_SOURCE_PHONE;
  int percent_width = ICON_TEXT_GAP + ink_width_utf8("100%");
  int status_tile_width =
      2 * TILE_BORDER + 2 * TILE_PADDING + status_icon_slot + (show_phone_battery ? percent_width : 0);
  int battery_tile_width =
      2 * TILE_BORDER + 2 * TILE_PADDING + ICON_BATTERY.width + (show_phone_battery ? 0 : percent_width);
  int status_tile_left = layout->right - status_tile_width + 1,
      battery_tile_left = status_tile_left - TILE_GAP - battery_tile_width;

  char steps[12];
  if (state->steps >= 0)
    snprintf(steps, sizeof steps, "%d", state->steps);
  else
    snprintf(steps, sizeof steps, "--");
  draw_tile(layout->left, top, battery_tile_left - TILE_GAP - 1, height, padding, &ICON_STEPS, 0, false, steps);

  char battery[8];
  snprintf(battery, sizeof battery, "%d%%", state->battery_percent);
  char battery_pixels[ICON_BATTERY.width * ICON_BATTERY.height];
  battery_icon_pixels(battery_pixels, state->battery_percent, state->charging);
  Icon battery_icon = {ICON_BATTERY.width, ICON_BATTERY.height, battery_pixels};
  draw_tile(battery_tile_left, top, status_tile_left - TILE_GAP - 1, height, padding, &battery_icon, 0, false,
            show_phone_battery ? NULL : battery);

  char phone_battery[12];
  if (state->connected && state->phone_battery_percent >= 0)
    snprintf(phone_battery, sizeof phone_battery, "%d%%", state->phone_battery_percent);
  else
    snprintf(phone_battery, sizeof phone_battery, "--");
  const Icon *status_icon = status_icons[!state->connected ? 0 : state->quiet_time ? 1 : 2];
  draw_tile(status_tile_left, top, layout->right, height, padding, status_icon, status_icon_slot, true,
            show_phone_battery ? phone_battery : NULL);
}

static void draw_emoji(GContext *context, const Emoji *emoji) {
  if (!s_emoji_font) s_emoji_font = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_EMOJI_18));
  graphics_context_set_text_color(context, (GColor){.argb = emoji->color});
  graphics_draw_text(context, emoji->text, s_emoji_font, emoji->box, GTextOverflowModeWordWrap, GTextAlignmentCenter,
                     NULL);
  GBitmap *framebuffer = graphics_capture_frame_buffer(context);
  if (!framebuffer) return;
  const GRect box = emoji->box;
  static bool ink[EMOJI_BOX_HEIGHT][EMOJI_BOX_WIDTH];
  int ink_left = EMOJI_BOX_WIDTH, ink_top = EMOJI_BOX_HEIGHT, ink_right = -1, ink_bottom = -1;
  for (int y = 0; y < box.size.h; y++) {
    uint8_t *row = gbitmap_get_data_row_info(framebuffer, box.origin.y + y).data;
    for (int x = 0; x < box.size.w; x++) {
      uint8_t *pixel = &row[box.origin.x + x];
      ink[y][x] = *pixel != s_background;
      *pixel = s_background;
      if (ink[y][x]) {
        ink_left = min_int(ink_left, x);
        ink_top = min_int(ink_top, y);
        ink_right = max_int(ink_right, x);
        ink_bottom = max_int(ink_bottom, y);
      }
    }
  }
  int spare_width = ICON_CALENDAR.width - (ink_right - ink_left + 1),
      spare_height = TEXT_HEIGHT - (ink_bottom - ink_top + 1);
  int shift_x = emoji->target_left + (spare_width - (spare_width < 0)) / 2 - (box.origin.x + ink_left);
  int shift_y = emoji->target_top + (spare_height - (spare_height < 0)) / 2 - (box.origin.y + ink_top);
  for (int y = ink_top; y <= ink_bottom; y++)
    for (int x = ink_left; x <= ink_right; x++)
      if (ink[y][x])
        gbitmap_get_data_row_info(framebuffer, box.origin.y + y + shift_y).data[box.origin.x + x + shift_x] =
            emoji->color;
  graphics_release_frame_buffer(context, framebuffer);
}

void face_render(GContext *context, const FaceState *state) {
  GBitmap *framebuffer = graphics_capture_frame_buffer(context);
  if (!framebuffer) return;
  set_theme(state->theme);
  clear_frame(framebuffer);
  set_ring_geometry(state->visible_height);

  DayTimes times;
  compute_day_times(state, &times);
  DayEvents events;
  find_events(state, times.midnight, &events);
  draw_ring(state, &times, &events);

  Layout layout;
  init_layout(&layout);
  draw_top_row(&layout, state, &times);
  draw_clock(&layout, state);
  Emoji emoji = {.text = ""};
  if (!layout.obstructed) draw_event_tile(&layout, state, &times, &events, &emoji);
  draw_status_row(&layout, state);
  graphics_release_frame_buffer(context, framebuffer);

  if (emoji.text[0]) draw_emoji(context, &emoji);
}
