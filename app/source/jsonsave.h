/* Field-level merge for saves that are plain JSON documents.
 *
 * Some games (It Takes Two is one) keep the whole save as one JSON file, and the
 * two consoles write different field sets into it: the PS5 file carries the
 * account UID and no progress, the Switch 2 file carries the chapter progress.
 * Copying the file over therefore destroys data. Merging is what those games
 * actually need: every field the source has wins, fields that only the target has
 * are kept, and account-local fields are never taken from the other console.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* True when the buffer starts with a JSON object or array (whitespace skipped). */
bool jsonsave_looks_like_json(const uint8_t *data, size_t size);

/* Merges `source` into `target` and returns a freshly allocated document
 * (caller frees). Keys listed in jsonsave_is_platform_key() always keep the
 * target's value. NULL on failure, with `error` filled in. */
uint8_t *jsonsave_merge(const uint8_t *target, size_t target_size,
                        const uint8_t *source, size_t source_size,
                        size_t *out_size, char *error, size_t error_size);
