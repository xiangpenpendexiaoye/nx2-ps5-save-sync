/* Generated CJK bitmap font (GB2312 + kana), 16x16 glyphs.
 * Produced by tools/make_cjk_font.py - do not edit by hand. */
#pragma once

#include <stdint.h>

/* Returns 16 rows of 16 pixels (bit 15 = leftmost) for a code point,
   or NULL when the glyph was not collected into the font. */
const uint16_t *cjk_rows(uint32_t codepoint);
