/* Pairings: which Switch 2 application belongs to which PS5 title.
 *
 * Profiles cover the games we ship mappings for; pairs.json remembers the
 * pairings a user made by hand on the pairing screen, so an unsupported title
 * only has to be matched once.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PAIRS_MAX 48

typedef struct {
    char ps5[17];
    char ns2[17];
} PairEntry;

typedef struct {
    int count;
    PairEntry items[PAIRS_MAX];
} PairList;

void pairs_load(PairList *list);
int pairs_save(const PairList *list);

/* Adds or replaces the pair for either side. */
bool pairs_set(PairList *list, const char *ps5_title, const char *ns2_title);

/* Returns the partner of `ps5_title` (or NULL). */
const char *pairs_ps5_to_ns2(const PairList *list, const char *ps5_title);
const char *pairs_ns2_to_ps5(const PairList *list, const char *ns2_title);

void pairs_remove(PairList *list, const char *ps5_title);
