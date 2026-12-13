/* Named placeholders for profile file rules.
 *
 * A profile used to name every file exactly, so a game with nine slots needed
 * nine entries. A rule may instead carry placeholders, written `{slot}` or
 * `${slot}`:
 *
 *   "ps5_file": "data{slot}.bin",
 *   "ns2_file": "data{slot}.bin"
 *
 * Both sides share the capture: a placeholder with the same name must bind the
 * same text on the PS5 and on the Switch 2, which is exactly what pairs
 * `data000.bin` with `data000.bin`. One rule then covers every slot the two
 * saves happen to have.
 *
 * These are wildcards, not regular expressions: `{name}` matches one or more
 * characters (never an empty string) and stops where the literal text around it
 * matches. Nothing on the device needs a regex engine for that.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define PATTERN_MAX_BINDS 8
#define PATTERN_NAME_MAX 24
#define PATTERN_VALUE_MAX 64

typedef struct {
    int count;
    char names[PATTERN_MAX_BINDS][PATTERN_NAME_MAX];
    char values[PATTERN_MAX_BINDS][PATTERN_VALUE_MAX];
} PatternBind;

/* True when `pattern` contains at least one usable placeholder. */
bool pattern_has_placeholder(const char *pattern);

/* Matches a whole string against `pattern`. Bindings are appended to `bind`,
 * and a name that is already bound has to repeat its value. On failure `bind` is
 * left exactly as it was, so a caller can try the next candidate. */
bool pattern_match(const char *pattern, const char *text, PatternBind *bind);

/* Same, but the pattern may start anywhere inside `text`: the PS5 save folder
 * names carry a `sdimg_sce_bu_` prefix, so a rule names only the useful part. */
bool pattern_match_contains(const char *pattern, const char *text, PatternBind *bind);

/* Writes `pattern` with every placeholder replaced by its bound value.
 * Returns 0, or -1 when a name is unbound or the buffer is too small. */
int pattern_expand(const char *pattern, const PatternBind *bind, char *out, size_t out_size);
