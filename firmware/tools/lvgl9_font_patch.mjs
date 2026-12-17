#!/usr/bin/env node
// Patch an lv_font_conv 1.5.x output file (LVGL 8 style) for LVGL 9, in place:
// resolve the version #if blocks, drop the glyph cache, add the LVGL 9 fields
// (CLAUDE.md, "LVGL 9 font patching"). Also shortens the --symbols list in the
// header comment (it can be hundreds of characters).
import fs from 'node:fs';

const f = process.argv[2];
let s = fs.readFileSync(f, 'utf8');

s = s.replace(/ \* Opts: (.*)--symbols .*? --size/, ' * Opts: $1--symbols <see tools/make_phrase_audio.sh> --size');
s = s.replace(/#ifdef LV_LVGL_H_INCLUDE_SIMPLE\n#include "lvgl.h"\n#else\n#include "lvgl.h"\n#endif/, '#include "lvgl.h"');
// Version blocks: keep the LVGL >= 8 / 9 branch.
s = s.replace(/#if LVGL_VERSION_MAJOR == 8\n[^#]*?#endif\n/g, '');
s = s.replace(/#if LVGL_VERSION_MAJOR >= 8\n(.*\n)#else\n.*\n#endif\n/g, '$1');
s = s.replace(/#if !\(LVGL_VERSION_MAJOR == 6 && LVGL_VERSION_MINOR == 0\)\n(.*\n)#endif\n/g, '$1');
s = s.replace(/#if LV_VERSION_CHECK\([^)]*\) \|\| LVGL_VERSION_MAJOR >= \d\n((?:.*\n)*?)#endif\n/g, '$1');
s = s.replace(/(    \.subpx = LV_FONT_SUBPX_NONE,\n)/,
  '$1    .release_glyph = NULL,\n    .kerning = 0,\n    .static_bitmap = 0,\n');
if (/LVGL_VERSION_MAJOR|\.cache\b/.test(s)) {
  console.error(f + ': version guards left after patching');
  process.exit(1);
}
fs.writeFileSync(f, s);
