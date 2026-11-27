import unicodedata
from pathlib import Path

root = Path(__file__).resolve().parent.parent
ranges = [(0x20, 0x7E), (0xA0, 0x24F), (0x254, 0x254), (0x259, 0x259), (0x25B, 0x25B), (0x272, 0x272),
          (0x292, 0x292), (0x400, 0x45F), (0x490, 0x491), (0x2010, 0x203A), (0x20AC, 0x20AC), (0x2116, 0x2116),
          (0x2122, 0x2122), (0x2190, 0x21FF), (0x2205, 0x2205), (0x221A, 0x221A), (0x221E, 0x221E), (0x2212, 0x2212),
          (0x2248, 0x2248), (0x2260, 0x2260), (0x2264, 0x2265), (0x25A0, 0x27BF), (0xFFFD, 0xFFFD)]

bdf_glyphs, codepoint, rows, in_bitmap = {}, None, [], False
for line in (root / 'tools' / 'ter-u14n.bdf').read_text(encoding='latin-1').splitlines():
    fields = line.split()
    if not fields:
        continue
    if fields[0] == 'ENCODING':
        codepoint = int(fields[1])
    elif fields[0] == 'BITMAP':
        in_bitmap, rows = True, []
    elif fields[0] == 'ENDCHAR':
        bdf_glyphs[codepoint], in_bitmap = rows, False
    elif in_bitmap:
        rows.append(int(fields[0], 16))


def draw(char):
    decomposed = unicodedata.normalize('NFD', char)
    if len(decomposed) == 2 and unicodedata.combining(decomposed[1]) == 230 and ord(decomposed[0]) in bdf_glyphs:
        accent = [row for row in dict.fromkeys(bdf_glyphs[ord(char)][:2]) if row]
        return [0] * (2 - len(accent)) + accent + [0] + bdf_glyphs[ord(decomposed[0])][2:]
    return [0] + bdf_glyphs[ord(char)]


font = {}
for first, last in ranges:
    for codepoint in range(first, last + 1):
        char = chr(codepoint)
        upper = char.upper() if len(char.upper()) == 1 else char
        if ord(upper) in bdf_glyphs and unicodedata.category(upper)[0] != 'C':
            font[codepoint] = draw(upper)

glyph_rows = len(next(iter(font.values())))
assert all(len(rows) == glyph_rows for rows in font.values())
header = ['#pragma once', '#include <pebble.h>', '',
          f'#define GLYPH_ROWS {glyph_rows}',
          '#define GLYPH_COLUMNS 8', '',
          'typedef struct { uint16_t codepoint; uint8_t rows[GLYPH_ROWS]; } Glyph;', '',
          f'#define GLYPH_COUNT {len(font)}',
          'extern const Glyph GLYPHS[GLYPH_COUNT];']
source = ['#include "font.h"', '', 'const Glyph GLYPHS[GLYPH_COUNT] = {']
source += [f'  {{{codepoint}, {{{", ".join(map(str, rows))}}}}},' for codepoint, rows in sorted(font.items())]
source.append('};')
(root / 'src' / 'c' / 'font.h').write_text('\n'.join(header) + '\n', encoding='utf-8')
(root / 'src' / 'c' / 'font.c').write_text('\n'.join(source) + '\n', encoding='utf-8')
print(len(font), 'glyphs')
