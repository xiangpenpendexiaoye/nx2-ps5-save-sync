/* Host test for the JSON save merge, using the real It Takes Two files.
 *
 *   bash tests/jsonsave.sh
 *
 * Pull (PS5 -> NS2): the Switch 2 document is the target, so its progress fields
 * must survive while the PS5 settings are applied and no UID is added.
 * Push (NS2 -> PS5): the PS5 document is the target, so its UID must survive while
 * the progress fields are inserted.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "jsonsave.h"
#include "util.h"

static int failures;

static void expect(const char *haystack, const char *needle, const char *label, int should_exist)
{
    int found = strstr(haystack, needle) != NULL;
    if (found != should_exist) {
        printf("  FAIL %s: \"%s\" %s\n", label, needle, should_exist ? "missing" : "should be gone");
        ++failures;
    } else {
        printf("  ok   %s: \"%s\" %s\n", label, needle, should_exist ? "kept" : "absent");
    }
}

static char *merge_files(const char *target_path, const char *source_path, size_t *out_size)
{
    size_t target_size = 0, source_size = 0;
    uint8_t *target = util_read_file(target_path, &target_size);
    uint8_t *source = util_read_file(source_path, &source_size);
    if (!target || !source) {
        printf("  FAIL cannot read %s / %s\n", target_path, source_path);
        ++failures;
        free(target);
        free(source);
        return NULL;
    }
    char error[128] = {0};
    uint8_t *merged = jsonsave_merge(target, target_size, source, source_size, out_size,
                                     error, sizeof(error));
    if (!merged) {
        printf("  FAIL merge: %s\n", error);
        ++failures;
    }
    free(target);
    free(source);
    return (char *)merged;
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        printf("usage: %s <ns2-save.json> <ps5-save.json>\n", argv[0]);
        return 2;
    }
    const char *ns2_path = argv[1];
    const char *ps5_path = argv[2];

    size_t ns2_size = 0, ps5_size = 0;
    uint8_t *ns2 = util_read_file(ns2_path, &ns2_size);
    uint8_t *ps5 = util_read_file(ps5_path, &ps5_size);
    printf("jsonsave_looks_like_json: ns2=%d ps5=%d\n",
           jsonsave_looks_like_json(ns2, ns2_size), jsonsave_looks_like_json(ps5, ps5_size));
    free(ns2);
    free(ps5);

    size_t size = 0;
    char *pulled = merge_files(ns2_path, ps5_path, &size);
    if (pulled) {
        printf("\npull (PS5 -> NS2), %zu bytes:\n%s\n", size, pulled);
        expect(pulled, "FurthestUnlockedChapter", "pull", 1);
        expect(pulled, "LastSaveProgressPoint", "pull", 1);
        expect(pulled, "AudioChannelSetup", "pull", 1);
        expect(pulled, "\"UID\"", "pull", 0);
        free(pulled);
    }

    char *pushed = merge_files(ps5_path, ns2_path, &size);
    if (pushed) {
        printf("\npush (NS2 -> PS5), %zu bytes:\n%s\n", size, pushed);
        expect(pushed, "\"UID\":\"0000000000000000000000000000DEAD\"", "push", 1);
        expect(pushed, "FurthestUnlockedChapter", "push", 1);
        free(pushed);
    }

    printf("\n%s\n", failures ? "FAILED" : "OK");
    return failures ? 1 : 0;
}
