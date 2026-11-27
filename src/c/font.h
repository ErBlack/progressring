#pragma once
#include <pebble.h>

#define GLYPH_ROWS 15
#define GLYPH_COLUMNS 8

typedef struct {
  uint16_t codepoint;
  uint8_t rows[GLYPH_ROWS];
} Glyph;

#define GLYPH_COUNT 554
extern const Glyph GLYPHS[GLYPH_COUNT];
