#include "pairs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "json.h"
#include "util.h"

void pairs_load(PairList *list)
{
    list->count = 0;
    size_t size = 0;
    char *text = (char *)util_read_file(APP_PAIRS_PATH, &size);
    if (!text || size == 0) {
        free(text);
        return;
    }

    const char *end = text + size;
    const char *root = json_document_object(text, size);
    const char *pairs = root ? json_object_array(root, end, "pairs") : NULL;
    if (pairs) {
        const char *cursor = pairs;
        const char *element_end = NULL;
        const char *element;
        while (list->count < PAIRS_MAX &&
               (element = json_array_next(&cursor, end, &element_end)) != NULL) {
            if (*element != '{')
                continue;
            PairEntry *entry = &list->items[list->count];
            memset(entry, 0, sizeof(*entry));
            json_object_string(element, element_end, "ps5", entry->ps5, sizeof(entry->ps5));
            json_object_string(element, element_end, "ns2", entry->ns2, sizeof(entry->ns2));
            if (entry->ps5[0] && entry->ns2[0])
                ++list->count;
        }
    }
    free(text);
}

int pairs_save(const PairList *list)
{
    char text[PAIRS_MAX * 64 + 64];
    int used = snprintf(text, sizeof(text), "{\"pairs\":[");
    for (int i = 0; i < list->count; ++i) {
        used += snprintf(text + used, sizeof(text) - (size_t)used,
                         "%s{\"ps5\":\"%s\",\"ns2\":\"%s\"}", i > 0 ? "," : "",
                         list->items[i].ps5, list->items[i].ns2);
    }
    snprintf(text + used, sizeof(text) - (size_t)used, "]}\n");

    util_mkdir_p(APP_CONFIG_DIR);
    return util_write_file(APP_PAIRS_PATH, text, strlen(text));
}

bool pairs_set(PairList *list, const char *ps5_title, const char *ns2_title)
{
    if (!ps5_title[0] || !ns2_title[0])
        return false;

    /* A title can only be paired once on either side. */
    for (int i = 0; i < list->count; ++i) {
        if (strcmp(list->items[i].ps5, ps5_title) == 0 ||
            strcmp(list->items[i].ns2, ns2_title) == 0) {
            snprintf(list->items[i].ps5, sizeof(list->items[i].ps5), "%s", ps5_title);
            snprintf(list->items[i].ns2, sizeof(list->items[i].ns2), "%s", ns2_title);
            return true;
        }
    }
    if (list->count >= PAIRS_MAX)
        return false;
    PairEntry *entry = &list->items[list->count++];
    snprintf(entry->ps5, sizeof(entry->ps5), "%s", ps5_title);
    snprintf(entry->ns2, sizeof(entry->ns2), "%s", ns2_title);
    return true;
}

const char *pairs_ps5_to_ns2(const PairList *list, const char *ps5_title)
{
    for (int i = 0; i < list->count; ++i) {
        if (strcmp(list->items[i].ps5, ps5_title) == 0)
            return list->items[i].ns2;
    }
    return NULL;
}

const char *pairs_ns2_to_ps5(const PairList *list, const char *ns2_title)
{
    for (int i = 0; i < list->count; ++i) {
        if (strcmp(list->items[i].ns2, ns2_title) == 0)
            return list->items[i].ps5;
    }
    return NULL;
}

void pairs_remove(PairList *list, const char *ps5_title)
{
    for (int i = 0; i < list->count; ++i) {
        if (strcmp(list->items[i].ps5, ps5_title) != 0)
            continue;
        memmove(&list->items[i], &list->items[i + 1],
                sizeof(PairEntry) * (size_t)(list->count - i - 1));
        --list->count;
        return;
    }
}
