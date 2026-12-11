#include "gfx.h"

#include <stdio.h>
#include <string.h>

#include <switch.h>

#include "assets.h"
#include "font_cjk.h"

static Framebuffer g_framebuffer;
static bool g_ready;
static uint32_t *g_canvas;
static unsigned g_pitch;
static const uint16_t *g_font; /* libnx console font: 256 glyphs of 16x16 */

bool gfx_init(void)
{
    /* consoleInit() is the only way to reach libnx's default_font_bin; the
     * pointer stays valid because the table is static data, so the console
     * itself is shut down again before the app's own framebuffer is created. */
    consoleInit(NULL);
    g_font = (const uint16_t *)consoleGetDefault()->font.gfx;
    consoleExit(NULL);
    if (!g_font)
        return false;

    Result rc = nwindowSetDimensions(nwindowGetDefault(), GFX_WIDTH, GFX_HEIGHT);
    if (R_FAILED(rc))
        return false;
    rc = framebufferCreate(&g_framebuffer, nwindowGetDefault(), GFX_WIDTH, GFX_HEIGHT,
                           PIXEL_FORMAT_RGBA_8888, 2);
    if (R_FAILED(rc))
        return false;
    rc = framebufferMakeLinear(&g_framebuffer);
    if (R_FAILED(rc)) {
        framebufferClose(&g_framebuffer);
        return false;
    }
    /* Decode the built-in artwork once, before the first frame needs it. */
    assets_init();
    g_ready = true;
    return true;
}

void gfx_shutdown(void)
{
    if (g_ready) {
        framebufferClose(&g_framebuffer);
        g_ready = false;
    }
}

bool gfx_begin(void)
{
    if (!g_ready)
        return false;
    g_canvas = framebufferBegin(&g_framebuffer, &g_pitch);
    if (!g_canvas)
        return false;
    {
        /* The buffer may be in any state; start from a clean page. */
        for (int y = 0; y < GFX_HEIGHT; ++y) {
            uint32_t *row = g_canvas + (size_t)y * g_pitch / sizeof(uint32_t);
            for (int x = 0; x < GFX_WIDTH; ++x)
                row[x] = COLOR_BG;
        }
    }
    return true;
}

void gfx_end(void)
{
    if (!g_ready)
        return;
    framebufferEnd(&g_framebuffer);
    g_canvas = NULL;
}

void gfx_fill(int x, int y, int width, int height, uint32_t color)
{
    if (!g_canvas || width <= 0 || height <= 0)
        return;
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + width > GFX_WIDTH ? GFX_WIDTH : x + width;
    int y1 = y + height > GFX_HEIGHT ? GFX_HEIGHT : y + height;
    for (int row = y0; row < y1; ++row) {
        uint32_t *line = g_canvas + (size_t)row * g_pitch / sizeof(uint32_t);
        for (int column = x0; column < x1; ++column)
            line[column] = color;
    }
}

void gfx_shade(int x, int y, int width, int height, uint32_t color, int alpha)
{
    if (!g_canvas || width <= 0 || height <= 0)
        return;
    if (alpha <= 0)
        return;
    if (alpha > 255)
        alpha = 255;
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + width > GFX_WIDTH ? GFX_WIDTH : x + width;
    int y1 = y + height > GFX_HEIGHT ? GFX_HEIGHT : y + height;
    unsigned source_r = color & 0xFF, source_g = (color >> 8) & 0xFF, source_b = (color >> 16) & 0xFF;
    for (int row = y0; row < y1; ++row) {
        uint32_t *line = g_canvas + (size_t)row * g_pitch / sizeof(uint32_t);
        for (int column = x0; column < x1; ++column) {
            uint32_t existing = line[column];
            unsigned r = existing & 0xFF, g = (existing >> 8) & 0xFF, b = (existing >> 16) & 0xFF;
            r = (r * (unsigned)(255 - alpha) + source_r * (unsigned)alpha) / 255;
            g = (g * (unsigned)(255 - alpha) + source_g * (unsigned)alpha) / 255;
            b = (b * (unsigned)(255 - alpha) + source_b * (unsigned)alpha) / 255;
            line[column] = 0xFF000000u | (b << 16) | (g << 8) | r;
        }
    }
}

void gfx_round(int x, int y, int width, int height, int radius, uint32_t color)
{
    if (radius <= 0) {
        gfx_fill(x, y, width, height, color);
        return;
    }
    for (int row = 0; row < height; ++row) {
        int dy = row < radius ? radius - row - 1
                              : (row >= height - radius ? row - (height - radius) : 0);
        int inset = 0;
        while ((radius - inset) * (radius - inset) + dy * dy > radius * radius)
            ++inset;
        gfx_fill(x + inset, y + row, width - 2 * inset, 1, color);
    }
}

void gfx_outline(int x, int y, int width, int height, uint32_t color)
{
    gfx_fill(x, y, width, 1, color);
    gfx_fill(x, y + height - 1, width, 1, color);
    gfx_fill(x, y, 1, height, color);
    gfx_fill(x + width - 1, y, 1, height, color);
}

void gfx_border_round(int x, int y, int width, int height, int radius, int thickness,
                      uint32_t color)
{
    if (thickness <= 0 || width <= 0 || height <= 0)
        return;
    if (thickness * 2 > height)
        thickness = height / 2;
    if (radius <= 0)
        radius = thickness;
    for (int row = 0; row < height; ++row) {
        int dy = row < radius ? radius - row - 1
                              : (row >= height - radius ? row - (height - radius) : 0);
        int inset = 0;
        while ((radius - inset) * (radius - inset) + dy * dy > radius * radius)
            ++inset;
        int left = x + inset;
        int span = width - 2 * inset;
        if (span <= 0)
            continue;
        if (row < thickness || row >= height - thickness) {
            gfx_fill(left, y + row, span, 1, color);
        } else {
            int edge = thickness < span ? thickness : span;
            gfx_fill(left, y + row, edge, 1, color);
            gfx_fill(left + span - edge, y + row, edge, 1, color);
        }
    }
}

static int decode(const char *text, uint32_t *codepoint)
{
    const unsigned char *bytes = (const unsigned char *)text;
    if (bytes[0] < 0x80) {
        *codepoint = bytes[0];
        return 1;
    }
    if ((bytes[0] & 0xE0) == 0xC0 && (bytes[1] & 0xC0) == 0x80) {
        *codepoint = (uint32_t)(bytes[0] & 0x1F) << 6 | (bytes[1] & 0x3F);
        return 2;
    }
    if ((bytes[0] & 0xF0) == 0xE0 && (bytes[1] & 0xC0) == 0x80 && (bytes[2] & 0xC0) == 0x80) {
        *codepoint = (uint32_t)(bytes[0] & 0x0F) << 12 | (uint32_t)(bytes[1] & 0x3F) << 6 |
                     (bytes[2] & 0x3F);
        return 3;
    }
    *codepoint = '?';
    return 1;
}

static void glyph(int x, int y, int scale, uint32_t codepoint, uint32_t color)
{
    const uint16_t *rows;
    if (codepoint >= 32 && codepoint <= 126)
        rows = g_font + codepoint * 16;
    else if ((rows = cjk_rows(codepoint)) == NULL)
        rows = g_font + '?' * 16;

    for (int row = 0; row < 16; ++row) {
        for (int column = 0; column < 16; ++column) {
            if (rows[row] & (0x8000u >> column))
                gfx_fill(x + column * scale, y + row * scale, scale, scale, color);
        }
    }
}

int gfx_text_width(const char *text)
{
    if (!text)
        return 0;
    int cells = 0;
    while (*text) {
        uint32_t codepoint;
        text += decode(text, &codepoint);
        ++cells;
    }
    return cells * 16;
}

void gfx_text_max(int x, int y, int scale, int max_cells, uint32_t color, const char *text)
{
    if (!text)
        return;
    for (int cell = 0; *text && cell < max_cells; ++cell) {
        uint32_t codepoint;
        text += decode(text, &codepoint);
        glyph(x + cell * 16 * scale, y, scale, codepoint, color);
    }
}

void gfx_text(int x, int y, int scale, uint32_t color, const char *text)
{
    gfx_text_max(x, y, scale, GFX_WIDTH, color, text);
}

void gfx_text_center(int center_x, int y, int scale, uint32_t color, const char *text)
{
    gfx_text(center_x - gfx_text_width(text) * scale / 2, y, scale, color, text);
}

void gfx_text_right(int right_x, int y, int scale, uint32_t color, const char *text)
{
    gfx_text(right_x - gfx_text_width(text) * scale, y, scale, color, text);
}

void gfx_text_tail(int x, int y, int scale, int max_cells, uint32_t color, const char *text)
{
    if (!text)
        return;
    int cells = gfx_text_width(text) / 16;
    if (cells <= max_cells) {
        gfx_text_max(x, y, scale, max_cells, color, text);
        return;
    }
    /* Walk back max_cells-3 code points from the end. */
    int budget = max_cells - 3;
    const char *start = text + strlen(text);
    int kept = 0;
    while (start > text && kept < budget) {
        --start;
        while (start > text && ((unsigned char)*start & 0xC0) == 0x80)
            --start;
        ++kept;
    }
    gfx_text_max(x, y, scale, 3, color, "...");
    gfx_text(x + 3 * 16 * scale, y, scale, color, start);
}

int gfx_text_wrap(int x, int y, int scale, int max_cells, int line_height, int max_lines,
                  uint32_t color, const char *text)
{
    if (!text)
        return 0;
    int line = 0;
    int column = 0;
    const char *cursor = text;
    while (*cursor && line < max_lines) {
        const char *word_end = cursor;
        while (*word_end && *word_end != ' ')
            ++word_end;
        int word_cells = gfx_text_width(cursor) / 16 - 0;
        /* Count only up to word_end for the wrapped length. */
        word_cells = 0;
        for (const char *p = cursor; p < word_end; ++p) {
            if ((*p & 0xC0) != 0x80)
                ++word_cells;
        }
        if (column > 0 && column + word_cells + 1 > max_cells) {
            ++line;
            column = 0;
            if (line >= max_lines)
                break;
        }
        gfx_text_max(x + column * 16 * scale, y + line * line_height, scale,
                     max_cells - column, color, cursor);
        column += word_cells;
        if (*word_end == ' ') {
            cursor = word_end + 1;
            if (column < max_cells)
                ++column;
        } else {
            cursor = word_end;
        }
    }
    return line + 1;
}

/* ---------------------------------------------------------------- images */

static void put_pixel(int x, int y, uint32_t color, int alpha)
{
    if (!g_canvas || x < 0 || y < 0 || x >= GFX_WIDTH || y >= GFX_HEIGHT)
        return;
    uint32_t *target = g_canvas + (size_t)y * g_pitch / sizeof(uint32_t) + x;
    if (alpha >= 255) {
        *target = color;
        return;
    }
    if (alpha <= 0)
        return;
    uint32_t existing = *target;
    unsigned r = existing & 0xFF, g = (existing >> 8) & 0xFF, b = (existing >> 16) & 0xFF;
    unsigned sr = color & 0xFF, sg = (color >> 8) & 0xFF, sb = (color >> 16) & 0xFF;
    r = (r * (unsigned)(255 - alpha) + sr * (unsigned)alpha) / 255;
    g = (g * (unsigned)(255 - alpha) + sg * (unsigned)alpha) / 255;
    b = (b * (unsigned)(255 - alpha) + sb * (unsigned)alpha) / 255;
    *target = 0xFF000000u | (b << 16) | (g << 8) | r;
}

void gfx_blit_round(int x, int y, int width, int height, const uint32_t *pixels, int radius)
{
    if (!pixels || width <= 0 || height <= 0)
        return;
    int limit = radius > 0 ? radius : 0;
    for (int row = 0; row < height; ++row) {
        for (int column = 0; column < width; ++column) {
            if (limit > 0) {
                int dx = column < limit ? limit - column : (column >= width - limit ? column - (width - limit) + 1 : 0);
                int dy = row < limit ? limit - row : (row >= height - limit ? row - (height - limit) + 1 : 0);
                if (dx * dx + dy * dy > limit * limit)
                    continue;
            }
            uint32_t pixel = pixels[(size_t)row * width + column];
            int alpha = (int)(pixel >> 24);
            if (alpha == 0)
                continue;
            put_pixel(x + column, y + row, pixel | 0xFF000000u, alpha);
        }
    }
}

void gfx_blit(int x, int y, int width, int height, const uint32_t *pixels)
{
    gfx_blit_round(x, y, width, height, pixels, 0);
}

void gfx_image(const Image *image, int x, int y, int width, int height, int radius)
{
    if (!image || !image->pixels || image->width <= 0 || image->height <= 0 ||
        width <= 0 || height <= 0)
        return;

    int limit = radius > 0 ? radius : 0;
    for (int row = 0; row < height; ++row) {
        int source_y = (int)((long long)row * image->height / height);
        if (source_y >= image->height)
            source_y = image->height - 1;
        const uint32_t *source = image->pixels + (size_t)source_y * image->width;
        for (int column = 0; column < width; ++column) {
            if (limit > 0) {
                int dx = column < limit ? limit - column
                                        : (column >= width - limit ? column - (width - limit) + 1 : 0);
                int dy = row < limit ? limit - row
                                     : (row >= height - limit ? row - (height - limit) + 1 : 0);
                if (dx * dx + dy * dy > limit * limit)
                    continue;
            }
            int source_x = (int)((long long)column * image->width / width);
            if (source_x >= image->width)
                source_x = image->width - 1;
            uint32_t pixel = source[source_x];
            int alpha = (int)(pixel >> 24);
            if (alpha == 0)
                continue;
            put_pixel(x + column, y + row, pixel | 0xFF000000u, alpha);
        }
    }
}

/* --------------------------------------------------------------- badges */

void gfx_ps5_badge(int x, int y, int size)
{
    const Image *art = assets_ps5();
    if (art) {
        gfx_image(art, x, y, size, size, size / 6);
        return;
    }
    /* Fallback: rounded dark tile with a PlayStation-ish silhouette. */
    gfx_round(x, y, size, size, size / 6, GFX_RGB(30, 42, 66));
    int inset = size / 8;
    int body_width = size - inset * 2;
    gfx_round(x + inset, y + size / 4, body_width, size / 3, size / 12, GFX_RGB(214, 222, 240));
    gfx_fill(x + inset + 4, y + size / 4 + 4, body_width - 8, size / 20, GFX_RGB(58, 74, 112));
    gfx_fill(x + inset + 6, y + size / 4 + 8, size / 3, size / 40, COLOR_ACCENT);
    /* controller */
    int pad_y = y + size * 7 / 12;
    gfx_round(x + inset + 2, pad_y, body_width - 4, size / 4, size / 10, GFX_RGB(236, 240, 250));
    gfx_fill(x + inset + 6, pad_y + size / 16, body_width / 3, size / 24, GFX_RGB(120, 132, 158));
}

void gfx_ns2_badge(int x, int y, int size)
{
    const Image *art = assets_ns2();
    if (art) {
        gfx_image(art, x, y, size, size, size / 6);
        return;
    }
    gfx_round(x, y, size, size, size / 6, GFX_RGB(52, 30, 34));
    int inset = size / 8;
    int width = size - inset * 2;
    /* Two joy-cons and a screen between them. */
    gfx_round(x + inset, y + inset, width / 4, size - inset * 2, size / 14, GFX_RGB(64, 186, 200));
    gfx_round(x + size - inset - width / 4, y + inset, width / 4, size - inset * 2, size / 14,
              GFX_RGB(226, 96, 110));
    gfx_round(x + inset + width / 4 + 3, y + size / 4, width / 2 - 6, size / 2, size / 16,
              GFX_RGB(226, 230, 240));
}

void gfx_avatar(int x, int y, int size, const char *name, int seed)
{
    static const uint32_t palette[] = {
        GFX_RGB(84, 128, 220), GFX_RGB(60, 176, 148), GFX_RGB(206, 128, 72),
        GFX_RGB(160, 108, 210), GFX_RGB(212, 96, 120), GFX_RGB(96, 156, 96),
    };
    uint32_t color = palette[(seed < 0 ? -seed : seed) % 6];
    /* Round mask by drawing the circle row by row. */
    int radius = size / 2;
    for (int row = 0; row < size; ++row) {
        int dy = row - radius;
        int half = 0;
        while (half * half + dy * dy <= radius * radius)
            ++half;
        gfx_fill(x + radius - half, y + row, half * 2, 1, color);
    }
    if (name && name[0]) {
        /* Initial letter: take the first code point as a short label. */
        char initial[5];
        uint32_t codepoint;
        int used = 1;
        if ((unsigned char)name[0] < 0x80) {
            initial[0] = name[0];
        } else {
            const unsigned char *bytes = (const unsigned char *)name;
            if ((bytes[0] & 0xE0) == 0xC0)
                used = 2;
            else if ((bytes[0] & 0xF0) == 0xE0)
                used = 3;
            for (int i = 0; i < used; ++i)
                initial[i] = name[i];
        }
        initial[used] = '\0';
        (void)codepoint;
        gfx_text_center(x + radius, y + radius - 8, 1, GFX_RGB(255, 255, 255), initial);
    }
}

void gfx_avatar_image(int x, int y, int size, const uint32_t *pixels)
{
    if (!pixels) {
        gfx_avatar(x, y, size, "?", 0);
        return;
    }
    gfx_blit_round(x, y, size, size, pixels, size / 2);
}

void gfx_check(int x, int y, int size, uint32_t color)
{
    int thickness = size / 6 > 1 ? size / 6 : 2;
    for (int i = 0; i < size / 2; ++i)
        gfx_fill(x + i, y + size / 2 + i - size / 8, thickness * 2, thickness, color);
    for (int i = 0; i < size; ++i)
        gfx_fill(x + size / 2 + i / 2, y + size / 2 + size / 8 - i, thickness * 2, thickness, color);
}

void gfx_cross(int x, int y, int size, uint32_t color)
{
    int thickness = size / 6 > 1 ? size / 6 : 2;
    for (int i = 0; i < size; ++i) {
        gfx_fill(x + i, y + i, thickness, thickness, color);
        gfx_fill(x + size - i, y + i, thickness, thickness, color);
    }
}

void gfx_arrow(int x, int y, int size, uint32_t color)
{
    int thickness = size / 8 > 1 ? size / 8 : 2;
    gfx_fill(x, y + size / 2 - thickness / 2, size / 2, thickness, color);
    for (int i = 0; i < size / 3; ++i) {
        gfx_fill(x + size / 2 + i, y + size / 2 - i, thickness, thickness, color);
        gfx_fill(x + size / 2 + i, y + size / 2 + i, thickness, thickness, color);
    }
}

void gfx_bar(int x, int y, int width, int height, int percent)
{
    gfx_round(x, y, width, height, height / 2, COLOR_ROW);
    if (percent < 0)
        return;
    if (percent > 100)
        percent = 100;
    int filled = width * percent / 100;
    if (filled > 2)
        gfx_round(x, y, filled, height, height / 2, COLOR_BAR);
}

void gfx_spinner(int center_x, int center_y, int radius, int phase)
{
    for (int i = 0; i < 8; ++i) {
        int step = (phase + i) % 8;
        int alpha = 40 + step * 26;
        if (alpha > 255)
            alpha = 255;
        /* Eight dots around the circle. */
        static const int offsets[8][2] = {
            {0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1},
        };
        int dx = offsets[i][0] * radius / 2;
        int dy = offsets[i][1] * radius / 2;
        gfx_shade(center_x + dx - 3, center_y + dy - 3, 6, 6, COLOR_ACCENT, alpha);
    }
}
