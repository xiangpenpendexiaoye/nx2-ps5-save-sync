#include "image.h"

#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <jpeglib.h>
#include <zlib.h>

#define MAX_PIXELS (2048 * 2048)

void image_free(Image *image)
{
    if (!image)
        return;
    free(image->pixels);
    image->pixels = NULL;
    image->width = 0;
    image->height = 0;
}

bool image_scale(const Image *source, int width, int height, Image *out)
{
    out->width = 0;
    out->height = 0;
    out->pixels = NULL;
    if (!source || !source->pixels || source->width <= 0 || source->height <= 0 ||
        width <= 0 || height <= 0)
        return false;
    if (width * height > MAX_PIXELS)
        return false;

    uint32_t *pixels = malloc(sizeof(uint32_t) * (size_t)width * (size_t)height);
    if (!pixels)
        return false;

    for (int y = 0; y < height; ++y) {
        int source_y = (int)((long long)y * source->height / height);
        if (source_y >= source->height)
            source_y = source->height - 1;
        const uint32_t *row = source->pixels + (size_t)source_y * source->width;
        uint32_t *target = pixels + (size_t)y * width;
        for (int x = 0; x < width; ++x) {
            int source_x = (int)((long long)x * source->width / width);
            if (source_x >= source->width)
                source_x = source->width - 1;
            target[x] = row[source_x];
        }
    }

    out->width = width;
    out->height = height;
    out->pixels = pixels;
    return true;
}

bool image_scale_cover(const Image *source, int width, int height, Image *out)
{
    out->width = 0;
    out->height = 0;
    out->pixels = NULL;
    if (!source || !source->pixels || source->width <= 0 || source->height <= 0 ||
        width <= 0 || height <= 0)
        return false;
    if (width * height > MAX_PIXELS)
        return false;

    uint32_t *pixels = malloc(sizeof(uint32_t) * (size_t)width * (size_t)height);
    if (!pixels)
        return false;

    /* Fill the tile and crop the centre: PS5 icons are 16:9, and squashing them
     * into a square tile makes them unrecognisable. */
    long long source_aspect = (long long)source->width * height;
    long long target_aspect = (long long)width * source->height;
    int crop_w = source->width;
    int crop_h = source->height;
    int crop_x = 0;
    int crop_y = 0;
    if (source_aspect > target_aspect) {
        crop_w = (int)((long long)source->height * width / height);
        if (crop_w <= 0)
            crop_w = 1;
        crop_x = (source->width - crop_w) / 2;
    } else if (source_aspect < target_aspect) {
        crop_h = (int)((long long)source->width * height / width);
        if (crop_h <= 0)
            crop_h = 1;
        crop_y = (source->height - crop_h) / 2;
    }

    for (int y = 0; y < height; ++y) {
        int source_y = crop_y + (int)((long long)y * crop_h / height);
        if (source_y >= source->height)
            source_y = source->height - 1;
        const uint32_t *row = source->pixels + (size_t)source_y * source->width;
        uint32_t *target = pixels + (size_t)y * width;
        for (int x = 0; x < width; ++x) {
            int source_x = crop_x + (int)((long long)x * crop_w / width);
            if (source_x >= source->width)
                source_x = source->width - 1;
            target[x] = row[source_x];
        }
    }

    out->width = width;
    out->height = height;
    out->pixels = pixels;
    return true;
}

bool image_scale_contain(const Image *source, int width, int height, uint32_t background,
                         Image *out)
{
    out->width = 0;
    out->height = 0;
    out->pixels = NULL;
    if (!source || !source->pixels || source->width <= 0 || source->height <= 0 ||
        width <= 0 || height <= 0)
        return false;
    if (width * height > MAX_PIXELS)
        return false;

    uint32_t *pixels = malloc(sizeof(uint32_t) * (size_t)width * (size_t)height);
    if (!pixels)
        return false;
    for (size_t i = 0; i < (size_t)width * (size_t)height; ++i)
        pixels[i] = background;

    /* Fit the whole picture inside the box, keeping its aspect ratio. */
    int target_w = width;
    int target_h = height;
    long long source_aspect = (long long)source->width * height;
    long long box_aspect = (long long)width * source->height;
    if (source_aspect >= box_aspect)
        target_h = (int)((long long)source->height * width / source->width);
    else
        target_w = (int)((long long)source->width * height / source->height);
    if (target_w <= 0)
        target_w = 1;
    if (target_h <= 0)
        target_h = 1;

    int offset_x = (width - target_w) / 2;
    int offset_y = (height - target_h) / 2;

    for (int y = 0; y < target_h; ++y) {
        int source_y = (int)((long long)y * source->height / target_h);
        if (source_y >= source->height)
            source_y = source->height - 1;
        const uint32_t *row = source->pixels + (size_t)source_y * source->width;
        uint32_t *target = pixels + (size_t)(offset_y + y) * width + offset_x;
        for (int x = 0; x < target_w; ++x) {
            int source_x = (int)((long long)x * source->width / target_w);
            if (source_x >= source->width)
                source_x = source->width - 1;
            uint32_t pixel = row[source_x];
            /* Flatten onto the background so the tile never shows through. */
            unsigned alpha = pixel >> 24;
            if (alpha == 255) {
                target[x] = pixel;
            } else {
                unsigned r = pixel & 0xFF, g = (pixel >> 8) & 0xFF, b = (pixel >> 16) & 0xFF;
                unsigned br = background & 0xFF, bg = (background >> 8) & 0xFF,
                         bb = (background >> 16) & 0xFF;
                r = (r * alpha + br * (255 - alpha)) / 255;
                g = (g * alpha + bg * (255 - alpha)) / 255;
                b = (b * alpha + bb * (255 - alpha)) / 255;
                target[x] = 0xFF000000u | (b << 16) | (g << 8) | r;
            }
        }
    }

    out->width = width;
    out->height = height;
    out->pixels = pixels;
    return true;
}

/* ------------------------------------------------------------- JPEG ---- */

typedef struct {
    struct jpeg_error_mgr base;
    jmp_buf escape;
} JpegError;

static void jpeg_fail(j_common_ptr info)
{
    JpegError *error = (JpegError *)info->err;
    longjmp(error->escape, 1);
}

static void jpeg_silent(j_common_ptr info)
{
    (void)info;
}

static bool decode_jpeg(const uint8_t *data, size_t size, Image *out)
{
    struct jpeg_decompress_struct info;
    JpegError error;
    memset(&info, 0, sizeof(info));
    memset(&error, 0, sizeof(error));

    info.err = jpeg_std_error(&error.base);
    error.base.error_exit = jpeg_fail;
    error.base.output_message = jpeg_silent;

    uint32_t *pixels = NULL;
    if (setjmp(error.escape)) {
        jpeg_destroy_decompress(&info);
        free(pixels);
        return false;
    }

    jpeg_create_decompress(&info);
    jpeg_mem_src(&info, (unsigned char *)data, (unsigned long)size);
    if (jpeg_read_header(&info, TRUE) != JPEG_HEADER_OK) {
        jpeg_destroy_decompress(&info);
        return false;
    }
    info.out_color_space = JCS_RGB;
    jpeg_start_decompress(&info);

    if (info.output_width <= 0 || info.output_height <= 0 ||
        (long long)info.output_width * info.output_height > MAX_PIXELS) {
        jpeg_destroy_decompress(&info);
        return false;
    }

    size_t count = (size_t)info.output_width * info.output_height;
    int width = (int)info.output_width;
    int height = (int)info.output_height;
    pixels = malloc(sizeof(uint32_t) * count);
    if (!pixels) {
        jpeg_destroy_decompress(&info);
        return false;
    }

    size_t stride = (size_t)info.output_width * info.output_components;
    uint8_t *row = malloc(stride);
    if (!row) {
        jpeg_destroy_decompress(&info);
        free(pixels);
        return false;
    }

    while (info.output_scanline < info.output_height) {
        JSAMPROW rows[1] = {row};
        size_t y = info.output_scanline;
        if (jpeg_read_scanlines(&info, rows, 1) != 1) {
            free(row);
            jpeg_destroy_decompress(&info);
            free(pixels);
            return false;
        }
        uint32_t *target = pixels + y * info.output_width;
        for (int x = 0; x < (int)info.output_width; ++x) {
            const uint8_t *pixel = row + (size_t)x * info.output_components;
            target[x] = 0xFF000000u | (uint32_t)pixel[2] << 16 | (uint32_t)pixel[1] << 8 |
                        (uint32_t)pixel[0];
        }
    }

    free(row);
    jpeg_finish_decompress(&info);
    jpeg_destroy_decompress(&info);

    out->width = width;
    out->height = height;
    out->pixels = pixels;
    return true;
}

/* -------------------------------------------------------------- PNG ---- */

static uint32_t read_be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static int paeth(int a, int b, int c)
{
    int p = a + b - c;
    int pa = p > a ? p - a : a - p;
    int pb = p > b ? p - b : b - p;
    int pc = p > c ? p - c : c - p;
    if (pa <= pb && pa <= pc)
        return a;
    if (pb <= pc)
        return b;
    return c;
}

static bool decode_png(const uint8_t *data, size_t size, Image *out)
{
    if (size < 8 || memcmp(data, "\x89PNG\r\n\x1a\n", 8) != 0)
        return false;

    int width = 0, height = 0, depth = 0, color = 0, interlace = 0;
    uint8_t palette[256][3];
    uint8_t palette_alpha[256];
    int palette_count = 0;
    memset(palette_alpha, 0xFF, sizeof(palette_alpha));

    uint8_t *compressed = NULL;
    size_t compressed_size = 0;
    size_t offset = 8;

    while (offset + 8 <= size) {
        uint32_t length = read_be32(data + offset);
        const uint8_t *type = data + offset + 4;
        const uint8_t *body = data + offset + 8;
        if (offset + 12 + length > size)
            break;

        if (memcmp(type, "IHDR", 4) == 0 && length >= 13) {
            width = (int)read_be32(body);
            height = (int)read_be32(body + 4);
            depth = body[8];
            color = body[9];
            interlace = body[12];
        } else if (memcmp(type, "PLTE", 4) == 0) {
            palette_count = (int)(length / 3);
            if (palette_count > 256)
                palette_count = 256;
            memcpy(palette, body, (size_t)palette_count * 3);
        } else if (memcmp(type, "tRNS", 4) == 0) {
            size_t count = length < 256 ? length : 256;
            memcpy(palette_alpha, body, count);
        } else if (memcmp(type, "IDAT", 4) == 0) {
            uint8_t *grown = realloc(compressed, compressed_size + length);
            if (!grown) {
                free(compressed);
                return false;
            }
            compressed = grown;
            memcpy(compressed + compressed_size, body, length);
            compressed_size += length;
        } else if (memcmp(type, "IEND", 4) == 0) {
            break;
        }
        offset += 12 + length;
    }

    if (!compressed || width <= 0 || height <= 0 || depth != 8 || interlace != 0 ||
        (long long)width * height > MAX_PIXELS) {
        free(compressed);
        return false;
    }

    int channels;
    switch (color) {
    case 0: channels = 1; break; /* grey */
    case 2: channels = 3; break; /* RGB */
    case 3: channels = 1; break; /* palette */
    case 4: channels = 2; break; /* grey + alpha */
    case 6: channels = 4; break; /* RGBA */
    default:
        free(compressed);
        return false;
    }

    size_t stride = (size_t)width * channels;
    size_t raw_size = (stride + 1) * (size_t)height;
    uint8_t *raw = malloc(raw_size);
    if (!raw) {
        free(compressed);
        return false;
    }

    uLongf inflated = (uLongf)raw_size;
    if (uncompress(raw, &inflated, compressed, (uLong)compressed_size) != Z_OK ||
        inflated < raw_size) {
        free(raw);
        free(compressed);
        return false;
    }
    free(compressed);

    uint8_t *pixels = malloc((size_t)width * height * channels);
    if (!pixels) {
        free(raw);
        return false;
    }

    /* Undo the per-scanline filters. */
    for (int y = 0; y < height; ++y) {
        const uint8_t *line = raw + (size_t)y * (stride + 1);
        uint8_t filter = line[0];
        const uint8_t *source = line + 1;
        uint8_t *target = pixels + (size_t)y * stride;
        const uint8_t *prior = y > 0 ? pixels + (size_t)(y - 1) * stride : NULL;
        for (size_t x = 0; x < stride; ++x) {
            int a = x >= (size_t)channels ? target[x - channels] : 0;
            int b = prior ? prior[x] : 0;
            int c = (prior && x >= (size_t)channels) ? prior[x - channels] : 0;
            int value = source[x];
            switch (filter) {
            case 0: break;
            case 1: value += a; break;
            case 2: value += b; break;
            case 3: value += (a + b) / 2; break;
            case 4: value += paeth(a, b, c); break;
            default:
                free(pixels);
                free(raw);
                return false;
            }
            target[x] = (uint8_t)value;
        }
    }
    free(raw);

    uint32_t *rgba = malloc(sizeof(uint32_t) * (size_t)width * height);
    if (!rgba) {
        free(pixels);
        return false;
    }
    for (size_t i = 0, count = (size_t)width * height; i < count; ++i) {
        const uint8_t *pixel = pixels + i * channels;
        uint32_t r, g, b, a = 255;
        if (color == 0) {
            r = g = b = pixel[0];
        } else if (color == 4) {
            r = g = b = pixel[0];
            a = pixel[1];
        } else if (color == 3) {
            int index = pixel[0];
            if (index < palette_count) {
                r = palette[index][0];
                g = palette[index][1];
                b = palette[index][2];
                a = palette_alpha[index];
            } else {
                r = g = b = 0;
            }
        } else if (color == 2) {
            r = pixel[0];
            g = pixel[1];
            b = pixel[2];
        } else {
            r = pixel[0];
            g = pixel[1];
            b = pixel[2];
            a = pixel[3];
        }
        rgba[i] = (a << 24) | (b << 16) | (g << 8) | r;
    }
    free(pixels);

    out->width = width;
    out->height = height;
    out->pixels = rgba;
    return true;
}

bool image_decode(const uint8_t *data, size_t size, Image *out)
{
    out->width = 0;
    out->height = 0;
    out->pixels = NULL;
    if (!data || size < 8)
        return false;

    if (size >= 8 && memcmp(data, "\x89PNG\r\n\x1a\n", 8) == 0)
        return decode_png(data, size, out);
    if (data[0] == 0xFF && data[1] == 0xD8)
        return decode_jpeg(data, size, out);
    return false;
}

bool image_decode_scaled(const uint8_t *data, size_t size, int width, int height, Image *out)
{
    Image decoded;
    if (!image_decode(data, size, &decoded))
        return false;
    bool ok = image_scale(&decoded, width, height, out);
    image_free(&decoded);
    return ok;
}
