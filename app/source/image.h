/* Image decoding: JPEG (libjpeg) and PNG (zlib) into RGBA8888.
 *
 * Needed because the two consoles hand icons in different formats: the PS5
 * save manager serves `icon0.png` from inside the save, while the Switch 2
 * NACP control data and account avatars are JPEG. Both are decoded here and
 * then scaled down to the size the UI draws.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    int width;
    int height;
    uint32_t *pixels; /* RGBA8888, matching PIXEL_FORMAT_RGBA_8888 */
} Image;

/* Picks the decoder from the magic bytes. `out` must be freed with
 * image_free(). Returns false for unknown or corrupt data. */
bool image_decode(const uint8_t *data, size_t size, Image *out);

/* Decodes and scales to exactly width x height in one call. */
bool image_decode_scaled(const uint8_t *data, size_t size, int width, int height, Image *out);

/* Nearest-neighbour box scale; keeps icons crisp without a filter. */
bool image_scale(const Image *source, int width, int height, Image *out);

/* Scales to fill the tile and crops the centre, so 16:9 art is not squashed. */
bool image_scale_cover(const Image *source, int width, int height, Image *out);

/* Scales the whole picture to fit inside width x height without cropping it and
 * centres it on a solid background. Game covers stay complete this way. */
bool image_scale_contain(const Image *source, int width, int height, uint32_t background,
                         Image *out);

void image_free(Image *image);
