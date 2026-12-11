#include "assets.h"

#include <string.h>

#include "assets_data.h"

static Image g_ps5;
static Image g_ns2;
static bool g_tried;

void assets_init(void)
{
    if (g_tried)
        return;
    g_tried = true;

    if (!image_decode(ASSET_PS5_JPG, ASSET_PS5_JPG_LEN, &g_ps5))
        image_free(&g_ps5);
    if (!image_decode(ASSET_NS2_JPG, ASSET_NS2_JPG_LEN, &g_ns2))
        image_free(&g_ns2);
}

const Image *assets_ps5(void)
{
    return g_ps5.pixels ? &g_ps5 : NULL;
}

const Image *assets_ns2(void)
{
    return g_ns2.pixels ? &g_ns2 : NULL;
}
