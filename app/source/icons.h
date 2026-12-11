/* Game icons: fetched once, scaled to the tile size, cached on the SD card.
 *
 * PS5 icons come from Garlic's /api/icon (PNG inside the save container, so the
 * save has to be mounted briefly), Switch 2 icons come from the NACP control
 * data (JPEG). A raw RGBA copy lands in sdmc:/ps5savesync/cache/icons, and a
 * save that genuinely has no icon gets a marker there too, so the next launch
 * does not pay for the mount again.
 *
 * Each caller owns the decoded tile it asks for (GameIcon). There is no shared
 * slot table any more: with 250+ PS5 entries a shared table had to evict, and an
 * evicted slot showed one game's artwork on another row.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app.h"
#include "ps5.h"

/* Stored and drawn at exactly this size: one buffer, one stride, so the
 * blitter can never read the wrong row length. The tile is 16:9 because game
 * covers are: fitting the whole picture keeps them complete, while cropping to a
 * square cut off the sides of every PS5 icon. */
#define ICON_WIDTH 256
#define ICON_HEIGHT 144
/* Background behind a cover that is not 16:9 (the tile colour). */
#define ICON_BACKDROP 0xFF2A2A3Eu

typedef struct {
    int width;
    int height;
    uint32_t *pixels; /* RGBA8888, ICON_SIZE x ICON_SIZE, owned by the caller */
} GameIcon;

/* Fill `out` (caller frees with icons_free). Returns false when the title has no
 * usable icon; `out` is then empty. */
bool icons_load_ps5(const Ps5Server *server, const char *title_id, int save_index, GameIcon *out);
bool icons_load_ns2(uint64_t application_id, char *name_out, size_t name_size, GameIcon *out);

void icons_free(GameIcon *icon);

/* 2 = a cover is cached on the card, 0 = known to have none, 1 = not checked
 * yet. Used to list the games that have artwork first, without mounting
 * anything. */
int icons_ps5_state(const char *title_id);
int icons_ns2_state(uint64_t application_id);

/* How many icons came from the SD cache and how many were decoded this session. */
void icons_stats(int *from_cache, int *from_source);

/* Deletes the "this save has no icon" markers, so a forced reload retries them. */
void icons_retry_missing(void);

/* Drops the session counters (called when a list is rebuilt). */
void icons_reset_stats(void);
