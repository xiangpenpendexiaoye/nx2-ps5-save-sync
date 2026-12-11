/* Framebuffer drawing: a 1280x720 RGBA canvas with a 16x16 bitmap font.
 *
 * The ASCII half of the font comes from libnx's built-in console font; the CJK
 * half is a generated 16x16 table (see tools/make_cjk_font.py) so Chinese text
 * needs no font engine at run time.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "image.h"

#define GFX_WIDTH 1280
#define GFX_HEIGHT 720

#define GFX_RGB(r, g, b) ((uint32_t)(r) | (uint32_t)(g) << 8 | (uint32_t)(b) << 16 | 0xFF000000u)

#define COLOR_BG     GFX_RGB(18, 20, 26)
#define COLOR_PANEL  GFX_RGB(30, 33, 43)
#define COLOR_ROW    GFX_RGB(38, 42, 55)
#define COLOR_ROW_ON GFX_RGB(24, 88, 84)
#define COLOR_LINE   GFX_RGB(52, 57, 72)
#define COLOR_TEXT   GFX_RGB(236, 238, 244)
#define COLOR_MUTED  GFX_RGB(148, 155, 172)
#define COLOR_ACCENT GFX_RGB(46, 210, 190)
#define COLOR_OK     GFX_RGB(120, 220, 160)
#define COLOR_WARN   GFX_RGB(240, 186, 84)
#define COLOR_ERR    GFX_RGB(240, 112, 112)
#define COLOR_BAR    GFX_RGB(46, 210, 190)

bool gfx_init(void);
void gfx_shutdown(void);

/* One frame: begin clears and acquires the canvas (false when the surface is
 * not available), end presents it. */
bool gfx_begin(void);
void gfx_end(void);

void gfx_fill(int x, int y, int width, int height, uint32_t color);
void gfx_round(int x, int y, int width, int height, int radius, uint32_t color);
void gfx_outline(int x, int y, int width, int height, uint32_t color);
/* Rounded border of `thickness` pixels, drawn inside the given rectangle. */
void gfx_border_round(int x, int y, int width, int height, int radius, int thickness,
                      uint32_t color);
void gfx_shade(int x, int y, int width, int height, uint32_t color, int alpha);

int gfx_text_width(const char *text);
void gfx_text(int x, int y, int scale, uint32_t color, const char *text);
void gfx_text_max(int x, int y, int scale, int max_cells, uint32_t color, const char *text);
void gfx_text_center(int center_x, int y, int scale, uint32_t color, const char *text);
void gfx_text_right(int right_x, int y, int scale, uint32_t color, const char *text);

/* Wraps on code-point boundaries; returns the number of lines drawn. */
int gfx_text_wrap(int x, int y, int scale, int max_cells, int line_height, int max_lines,
                  uint32_t color, const char *text);

/* Truncates with a leading "..." so file names keep their tail visible. */
void gfx_text_tail(int x, int y, int scale, int max_cells, uint32_t color, const char *text);

/* ---------------------------------------------------------------- images */

/* Composites RGBA8888 pixels (see image.h) with alpha blending. */
void gfx_blit(int x, int y, int width, int height, const uint32_t *pixels);
/* Same, but rounds the corners so icons look like tiles. */
void gfx_blit_round(int x, int y, int width, int height, const uint32_t *pixels, int radius);
/* Blits an Image scaled to width x height (nearest neighbour), optionally with
 * rounded corners. Used for the built-in artwork so one decode serves every size. */
void gfx_image(const Image *image, int x, int y, int width, int height, int radius);

/* --------------------------------------------------------------- badges */

/* Console tiles drawn with primitives (no font needed at small sizes). */
void gfx_ps5_badge(int x, int y, int size);
void gfx_ns2_badge(int x, int y, int size);

/* Deterministic coloured avatar with the account's initial. */
void gfx_avatar(int x, int y, int size, const char *name, int seed);
/* Avatar slot holding a decoded profile picture. */
void gfx_avatar_image(int x, int y, int size, const uint32_t *pixels);

/* Sync-state marks. */
void gfx_check(int x, int y, int size, uint32_t color);
void gfx_cross(int x, int y, int size, uint32_t color);
void gfx_arrow(int x, int y, int size, uint32_t color);

/* Rounded progress bar; percent < 0 means "indeterminate" (animated dots). */
void gfx_bar(int x, int y, int width, int height, int percent);
void gfx_spinner(int center_x, int center_y, int radius, int phase);
