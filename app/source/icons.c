#include "icons.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "image.h"
#include "nxsave.h"
#include "util.h"

#define CACHE_DIR APP_ROOT_DIR "/cache/icons"
#define CACHE_MAGIC "ICON"
#define CACHE_HEADER 8

static int g_from_cache;
static int g_from_source;

void icons_free(GameIcon *icon)
{
    if (!icon)
        return;
    free(icon->pixels);
    icon->pixels = NULL;
    icon->width = 0;
    icon->height = 0;
}

void icons_reset_stats(void)
{
    g_from_cache = 0;
    g_from_source = 0;
}

void icons_stats(int *from_cache, int *from_source)
{
    if (from_cache)
        *from_cache = g_from_cache;
    if (from_source)
        *from_source = g_from_source;
}

void icons_retry_missing(void)
{
    DIR *directory = opendir(CACHE_DIR);
    if (directory) {
        struct dirent *entry;
        while ((entry = readdir(directory)) != NULL) {
            size_t length = strlen(entry->d_name);
            if (length < 6 || strcmp(entry->d_name + length - 5, ".none") != 0)
                continue;
            char path[UTIL_PATH_MAX];
            snprintf(path, sizeof(path), CACHE_DIR "/%s", entry->d_name);
            remove(path);
        }
        closedir(directory);
    }
}

static void cache_path(const char *key, const char *extension, char *out, size_t out_size)
{
    snprintf(out, out_size, CACHE_DIR "/%s.%s", key, extension);
}

static size_t pixel_bytes(void)
{
    return (size_t)ICON_WIDTH * ICON_HEIGHT * sizeof(uint32_t);
}

/* ------------------------------------------------------------- cache I/O */

static bool cache_load(const char *key, GameIcon *out)
{
    char path[UTIL_PATH_MAX];
    cache_path(key, "raw", path, sizeof(path));

    size_t size = 0;
    uint8_t *data = util_read_file(path, &size);
    if (!data)
        return false;

    bool valid = size == CACHE_HEADER + pixel_bytes() && memcmp(data, CACHE_MAGIC, 4) == 0 &&
                 data[4] == (uint8_t)(ICON_WIDTH & 0xFF) &&
                 data[5] == (uint8_t)(ICON_WIDTH >> 8) &&
                 data[6] == (uint8_t)(ICON_HEIGHT & 0xFF) &&
                 data[7] == (uint8_t)(ICON_HEIGHT >> 8);
    if (!valid) {
        free(data);
        /* A cache written by an older layout: drop it instead of keeping dead
         * weight per title on the card. */
        remove(path);
        return false;
    }

    uint32_t *pixels = malloc(pixel_bytes());
    if (!pixels) {
        free(data);
        return false;
    }
    memcpy(pixels, data + CACHE_HEADER, pixel_bytes());
    free(data);
    out->width = ICON_WIDTH;
    out->height = ICON_HEIGHT;
    out->pixels = pixels;
    ++g_from_cache;
    return true;
}

static void cache_store(const char *key, const GameIcon *icon)
{
    if (!icon || !icon->pixels)
        return;
    char path[UTIL_PATH_MAX];
    cache_path(key, "raw", path, sizeof(path));
    util_mkdir_p(CACHE_DIR);

    size_t size = CACHE_HEADER + pixel_bytes();
    uint8_t *data = malloc(size);
    if (!data)
        return;
    memcpy(data, CACHE_MAGIC, 4);
    data[4] = (uint8_t)(ICON_WIDTH & 0xFF);
    data[5] = (uint8_t)(ICON_WIDTH >> 8);
    data[6] = (uint8_t)(ICON_HEIGHT & 0xFF);
    data[7] = (uint8_t)(ICON_HEIGHT >> 8);
    memcpy(data + CACHE_HEADER, icon->pixels, pixel_bytes());
    util_write_file(path, data, size);
    free(data);
}

static bool file_exists(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file)
        return false;
    fclose(file);
    return true;
}

int icons_ps5_state(const char *title_id)
{
    char key[48];
    char path[UTIL_PATH_MAX];
    snprintf(key, sizeof(key), "ps5_%s", title_id);
    cache_path(key, "raw", path, sizeof(path));
    if (file_exists(path))
        return 2;
    cache_path(key, "none", path, sizeof(path));
    return file_exists(path) ? 0 : 1;
}

int icons_ns2_state(uint64_t application_id)
{
    char key[48];
    char path[UTIL_PATH_MAX];
    snprintf(key, sizeof(key), "ns2_%016llX", (unsigned long long)application_id);
    cache_path(key, "raw", path, sizeof(path));
    if (file_exists(path))
        return 2;
    cache_path(key, "none", path, sizeof(path));
    return file_exists(path) ? 0 : 1;
}

static bool negative_known(const char *key)
{
    char path[UTIL_PATH_MAX];
    cache_path(key, "none", path, sizeof(path));
    size_t size = 0;
    uint8_t *data = util_read_file(path, &size);
    free(data);
    return size > 0;
}

static void negative_store(const char *key)
{
    char path[UTIL_PATH_MAX];
    cache_path(key, "none", path, sizeof(path));
    util_mkdir_p(CACHE_DIR);
    util_write_file(path, "NONE", 4);
}

/* ------------------------------------------------------------ acquisition */

static bool store_image(const char *key, GameIcon *out, const Image *image)
{
    Image scaled;
    /* The whole cover is kept and letterboxed: cropping it cut the sides off
     * every PS5 icon, which looked like the picture was cut short. */
    if (!image_scale_contain(image, ICON_WIDTH, ICON_HEIGHT, ICON_BACKDROP, &scaled))
        return false;
    out->width = ICON_WIDTH;
    out->height = ICON_HEIGHT;
    out->pixels = scaled.pixels; /* ownership moves to the caller */
    ++g_from_source;
    cache_store(key, out);
    return true;
}

bool icons_load_ps5(const Ps5Server *server, const char *title_id, int save_index, GameIcon *out)
{
    out->width = 0;
    out->height = 0;
    out->pixels = NULL;

    char key[48];
    snprintf(key, sizeof(key), "ps5_%s", title_id);

    if (cache_load(key, out))
        return true;
    if (negative_known(key))
        return false;

    char error[128] = {0};
    if (ps5_mount(server, save_index, error, sizeof(error)) != 0) {
        /* A busy or failing mount says nothing about the icon: do not remember. */
        return false;
    }

    uint8_t *data = NULL;
    size_t size = 0;
    int result = ps5_icon(server, &data, &size, error, sizeof(error));
    bool ok = false;
    if (result == 0 && size > 0) {
        Image image;
        if (image_decode(data, size, &image)) {
            ok = store_image(key, out, &image);
            image_free(&image);
        }
        free(data);
    } else if (result == 1) {
        /* The payload answered "no icon for this save": remember that. */
        negative_store(key);
    }

    ps5_unmount(server, NULL, 0);
    return ok;
}

bool icons_load_ns2(uint64_t application_id, char *name_out, size_t name_size, GameIcon *out)
{
    out->width = 0;
    out->height = 0;
    out->pixels = NULL;
    if (name_out && name_size)
        name_out[0] = '\0';

    char key[48];
    snprintf(key, sizeof(key), "ns2_%016llX", (unsigned long long)application_id);

    /* The NACP also carries the title name, so it is read even when the icon is
     * already cached; only the JPEG decode is skipped. */
    static NsApplicationControlData control;
    u64 control_size = 0;
    char error[128] = {0};
    bool have_control = nx_title_info(application_id, &control, &control_size,
                                      error, sizeof(error)) == 0;
    if (have_control && name_out && name_size)
        nx_title_name(&control.nacp, name_out, name_size);

    if (cache_load(key, out))
        return true;
    if (negative_known(key))
        return false;
    if (!have_control)
        return false;

    size_t icon_size = 0;
    if (control_size > sizeof(NacpStruct))
        icon_size = (size_t)(control_size - sizeof(NacpStruct));
    if (icon_size == 0 || icon_size > sizeof(control.icon))
        icon_size = sizeof(control.icon);

    Image image;
    if (!image_decode(control.icon, icon_size, &image))
        return false;
    bool ok = store_image(key, out, &image);
    image_free(&image);
    return ok;
}
