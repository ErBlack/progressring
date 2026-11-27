import json
from pathlib import Path

root = Path(__file__).resolve().parent.parent
icons = json.loads((root / 'tools' / 'icons.json').read_text(encoding='utf-8'))

header = ['#pragma once', '#include <pebble.h>', '',
          'typedef struct { uint8_t width; uint8_t height; const char *pixels; } Icon;', '',
          f'#define ICON_MAX_HEIGHT {max(len(rows) for rows in icons.values())}', '']
source = ['#include "assets.h"', '']
for name, rows in icons.items():
    width, height = len(rows[0]), len(rows)
    assert all(len(row) == width for row in rows), name
    header.append(f'extern const Icon ICON_{name};')
    source.append(f'const Icon ICON_{name} = {{{width}, {height},\n' + '\n'.join(f'"{row}"' for row in rows) + '};')

(root / 'src' / 'c' / 'assets.h').write_text('\n'.join(header) + '\n', encoding='utf-8')
(root / 'src' / 'c' / 'assets.c').write_text('\n'.join(source) + '\n', encoding='utf-8')
print(len(icons), 'icons')
