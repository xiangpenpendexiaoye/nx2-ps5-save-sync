/* Decoder check for the icon pipeline (host build, needs zlib + libjpeg).
 *
 *   bash tests/run.sh decoders <png> [jpeg]
 *
 * Prints the decoded size and an ASCII preview, so a decoder regression is
 * visible without a console.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "image.h"
#include "util.h"

static const char *RAMP = " .:-=+*#%@";

static void preview(const Image *image)
{
    int step_x = image->width / 40 > 0 ? image->width / 40 : 1;
    int step_y = image->height / 16 > 0 ? image->height / 16 : 1;
    for (int y = 0; y < image->height; y += step_y) {
        for (int x = 0; x < image->width; x += step_x) {
            uint32_t pixel = image->pixels[(size_t)y * image->width + x];
            unsigned r = pixel & 0xFF, g = (pixel >> 8) & 0xFF, b = (pixel >> 16) & 0xFF;
            unsigned alpha = pixel >> 24;
            unsigned luma = (r * 30 + g * 59 + b * 11) / 100;
            if (alpha < 32)
                luma = 0;
            putchar(RAMP[luma * 10 / 256]);
        }
        putchar('\n');
    }
}

static int check(const char *path, int expect_min_width)
{
    size_t size = 0;
    uint8_t *data = util_read_file(path, &size);
    if (!data) {
        printf("%s: cannot read\n", path);
        return 1;
    }

    Image image;
    if (!image_decode(data, size, &image)) {
        printf("%s: decode FAILED (%zu bytes)\n", path, size);
        free(data);
        return 1;
    }
    printf("%s: %d x %d, %zu bytes in\n", path, image.width, image.height, size);
    if (image.width < expect_min_width || image.height < expect_min_width) {
        printf("  suspicious size\n");
        free(data);
        image_free(&image);
        return 1;
    }
    preview(&image);

    Image scaled;
    if (!image_scale(&image, 64, 64, &scaled)) {
        printf("  scale FAILED\n");
        image_free(&image);
        free(data);
        return 1;
    }
    printf("  scaled to %d x %d\n", scaled.width, scaled.height);
    image_free(&scaled);
    image_free(&image);
    free(data);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        printf("usage: %s <image>...\n", argv[0]);
        return 2;
    }
    int failures = 0;
    for (int i = 1; i < argc; ++i)
        failures += check(argv[i], 16);
    printf(failures ? "\nFAILED\n" : "\nOK\n");
    return failures ? 1 : 0;
}
