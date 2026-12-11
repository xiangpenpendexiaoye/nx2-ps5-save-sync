/* Host-side unit tests for the portable half of the app (no libnx needed).
 *
 *   gcc -O1 -Wall -Wextra -std=gnu11 -I../app/source host_test.c \
 *       ../app/source/util.c ../app/source/json.c ../app/source/gvas.c \
 *       ../app/source/profile.c -o host_test
 *   ./host_test <ps5-main-save> <ns2-main-save> <ps5-settings-save> <ns2-settings-save>
 *
 * The GVAS identity checks need real exports; without them those tests are
 * reported as skipped. Everything else always runs.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gvas.h"
#include "json.h"
#include "profile.h"
#include "util.h"

static int failures;
static int checks;

static void check(bool condition, const char *what)
{
    ++checks;
    if (!condition) {
        ++failures;
        printf("  FAIL %s\n", what);
    }
}

static void check_text(const char *actual, const char *expected, const char *what)
{
    ++checks;
    if (strcmp(actual, expected) != 0) {
        ++failures;
        printf("  FAIL %s: got \"%s\", want \"%s\"\n", what, actual, expected);
    }
}

static void test_util(void)
{
    printf("util\n");
    char buffer[64];

    util_format_size(buffer, sizeof(buffer), 512);
    check_text(buffer, "512 B", "format 512");
    util_format_size(buffer, sizeof(buffer), 14 * 1024 * 1024);
    check_text(buffer, "14.0 MiB", "format 14 MiB");

    util_url_encode("PPSA13198/sdimg_Stellar Blade/ue4savegame.dpx.sav", buffer, sizeof(buffer));
    check_text(buffer, "PPSA13198%2Fsdimg_Stellar%20Blade%2Fue4savegame.dpx.sav", "url encode");

    bool ok = false;
    check(util_parse_title_id("0400341027e14000", &ok) == 0x0400341027e14000ULL && ok, "title id 16 hex");
    util_parse_title_id("0100", &ok);
    check(!ok, "short title id rejected");

    util_dirname("sdmc:/config/ps5savesync/profiles.json", buffer, sizeof(buffer));
    check_text(buffer, "sdmc:/config/ps5savesync", "dirname");
}

static void test_json(void)
{
    printf("json\n");
    /* Shaped exactly like Garlic SaveMgr's /api/saves. */
    static const char document[] =
        "{\"saves\":["
        "{\"title_id\":\"PPSA13198\",\"save_name\":\"sdimg_sce_bu_StellarBladeSave00\","
        "\"path\":\"/user/savedata/1\",\"dir\":\"sdimg_sce_bu_StellarBladeSave00\","
        "\"title_name\":\"Stellar \\\"Blade\\\"\",\"type\":\"ps5\",\"backup\":false,"
        "\"usb\":false,\"uid\":\"1000000\",\"meta\":{\"title_id\":\"WRONG\"}},"
        "{\"title_id\":\"PPSA10000\",\"save_name\":\"other\",\"type\":\"ps4\",\"backup\":true}"
        "],\"mounted\":true}";

    const char *end = document + sizeof(document) - 1;
    const char *root = json_document_object(document, sizeof(document) - 1);
    check(root != NULL, "document object");

    const char *saves = json_object_array(root, end, "saves");
    check(saves != NULL, "saves array");

    const char *cursor = saves;
    const char *element_end = NULL;
    const char *element = json_array_next(&cursor, end, &element_end);
    check(element != NULL, "first save element");

    char text[128];
    check(json_object_string(element, element_end, "title_id", text, sizeof(text)), "title_id present");
    check_text(text, "PPSA13198", "title_id value");
    check(json_object_string(element, element_end, "title_name", text, sizeof(text)), "escaped title");
    check_text(text, "Stellar \"Blade\"", "escaped value decoded");
    /* A key that only exists inside a nested object must not leak out. */
    check(!json_object_string(element, element_end, "meta", text, sizeof(text)), "nested object skipped");
    bool flag = true;
    check(json_object_bool(element, element_end, "backup", &flag) && flag == false, "bool false");
    check(!json_object_bool(element, element_end, "usb", &flag) || flag == false, "bool usb false");

    element = json_array_next(&cursor, end, &element_end);
    check(element != NULL, "second save element");
    check(json_object_string(element, element_end, "type", text, sizeof(text)), "second type");
    check_text(text, "ps4", "second type value");
    check(json_object_bool(element, element_end, "backup", &flag) && flag == true, "bool true");

    check(json_array_next(&cursor, end, &element_end) == NULL, "array ends");

    long long number = 0;
    check(json_object_int(root, end, "mounted", &number) && number == 1, "trailing bool as int");

    /* Truncated input must not loop or crash. */
    const char broken[] = "{\"saves\":[{\"title_id\":\"PPSA1";
    const char *broken_end = broken + sizeof(broken) - 1;
    const char *broken_root = json_document_object(broken, sizeof(broken) - 1);
    const char *broken_saves = broken_root ? json_object_array(broken_root, broken_end, "saves") : NULL;
    if (broken_saves) {
        const char *broken_cursor = broken_saves;
        const char *broken_element_end = NULL;
        const char *broken_element = json_array_next(&broken_cursor, broken_end, &broken_element_end);
        check(broken_element == NULL, "truncated array yields nothing");
    } else {
        check(true, "truncated array rejected");
    }
}

static void test_profile(void)
{
    printf("profile\n");
    ProfileSet set;
    profiles_load(&set, NULL);
    check(set.count == 1, "built-in profile count");
    check(!set.from_file, "built-in marked as such");

    const GameProfile *game = profiles_find_by_ps5(&set, "PPSA13198");
    check(game != NULL, "find by ps5 title");
    if (game) {
        check_text(game->ns2_title, "0400341027e14000", "ns2 title");
        check(game->file_count == 2, "two file mappings");
        check_text(game->files[0].ps5_file, "ue4savegame.dpx.sav", "ps5 file");
        check_text(game->files[0].ns2_file, "StellarBladeSave00", "ns2 file");
        check_text(game->files[0].marker, "/Script/SB.SBSaveGame", "main marker");
        check(!game->files[0].optional, "main file required");
        check(game->files[1].optional, "settings file optional");
        check_text(game->files[1].marker, "/Script/SB.SBGameOptionSaveData", "settings marker");
    }
    check(profiles_find_by_ns2(&set, "0400341027e14000") != NULL, "find by ns2 title");
    check(profiles_find_by_ps5(&set, "PPSA99999") == NULL, "unknown title");

    const char *path = "build-test-profiles.json";
    remove(path);
    check(profiles_write_default(path) == 0, "write default profiles");
    ProfileSet loaded;
    profiles_load(&loaded, path);
    check(loaded.from_file, "profiles read back from file");
    check(loaded.count == 1, "round-trip count");
    if (loaded.count == 1)
        check_text(loaded.games[0].name_zh, "剑星", "round-trip chinese name");
    remove(path);
}

static void test_gvas(const char *ps5_main_path, const char *ns2_main_path,
                      const char *ps5_settings_path, const char *ns2_settings_path)
{
    printf("gvas\n");
    size_t ps5_main_size = 0, ns2_main_size = 0;
    uint8_t *ps5_main = util_read_file(ps5_main_path, &ps5_main_size);
    uint8_t *ns2_main = util_read_file(ns2_main_path, &ns2_main_size);
    if (!ps5_main || !ns2_main) {
        printf("  SKIP identity tests (fixtures not found)\n");
        free(ps5_main);
        free(ns2_main);
        return;
    }

    check(gvas_is_save(ps5_main, ps5_main_size), "ps5 sample is GVAS");
    check(gvas_is_save(ns2_main, ns2_main_size), "ns2 sample is GVAS");

    size_t ps5_marker = 0, ns2_marker = 0;
    check(gvas_find_marker(ps5_main, ps5_main_size, "/Script/SB.SBSaveGame", &ps5_marker), "ps5 marker");
    check(ps5_marker == 0x485, "ps5 marker at 0x485");
    check(gvas_find_marker(ns2_main, ns2_main_size, "/Script/SB.SBSaveGame", &ns2_marker), "ns2 marker");
    check(ns2_marker == 0x485, "ns2 marker at 0x485");

    char error[GVAS_ERR_LEN] = {0};
    GvasReport report;
    uint8_t *output = NULL;
    size_t output_size = 0;

    /* The ns2 fixture was produced as "ns2 header + ps5 payload", so both
     * directions must be byte-identical identities. */
    check(gvas_convert(ps5_main, ps5_main_size, ns2_main, ns2_main_size,
                       "/Script/SB.SBSaveGame", &output, &output_size, &report,
                       error, sizeof(error)) == 0,
          "ps5 -> ns2 conversion");
    check(output != NULL && output_size == ns2_main_size, "ps5 -> ns2 size");
    if (output)
        check(memcmp(output, ns2_main, ns2_main_size) == 0, "ps5 -> ns2 identity");
    check(report.custom_versions == 55, "55 custom versions parsed");
    check(report.custom_versions_equal, "custom version sets equal");
    free(output);
    output = NULL;

    check(gvas_convert(ns2_main, ns2_main_size, ps5_main, ps5_main_size,
                       "/Script/SB.SBSaveGame", &output, &output_size, &report,
                       error, sizeof(error)) == 0,
          "ns2 -> ps5 conversion");
    check(output != NULL && output_size == ps5_main_size, "ns2 -> ps5 size");
    if (output)
        check(memcmp(output, ps5_main, ps5_main_size) == 0, "ns2 -> ps5 identity");
    free(output);
    output = NULL;

    /* The options save uses a different class name, so it also proves the
     * marker is data-driven rather than hard-coded. */
    size_t ps5_settings_size = 0, ns2_settings_size = 0;
    uint8_t *ps5_settings = util_read_file(ps5_settings_path, &ps5_settings_size);
    uint8_t *ns2_settings = util_read_file(ns2_settings_path, &ns2_settings_size);
    if (ps5_settings && ns2_settings) {
        uint8_t *header = NULL;
        size_t header_size = 0;
        check(gvas_header_copy(ns2_settings, ns2_settings_size,
                               "/Script/SB.SBGameOptionSaveData", &header, &header_size,
                               error, sizeof(error)) == 0,
              "settings header slice");
        check(header_size == 0x481, "settings header is 0x481 bytes");
        free(header);

        check(gvas_convert(ps5_settings, ps5_settings_size, ns2_settings, ns2_settings_size,
                           "/Script/SB.SBGameOptionSaveData", &output, &output_size, &report,
                           error, sizeof(error)) == 0,
              "settings conversion");
        if (output) {
            check(output_size == 0x485 + (ps5_settings_size - 0x485), "settings output size");
            check(memcmp(output, ns2_settings, 0x481) == 0, "settings header from target");
            check(memcmp(output + 0x485, ps5_settings + 0x485, ps5_settings_size - 0x485) == 0,
                  "settings payload from source");
        }
        free(output);
        output = NULL;

        check(gvas_convert(ps5_settings, ps5_settings_size, ns2_settings, ns2_settings_size,
                           "/Script/SB.SBSaveGame", &output, &output_size, &report,
                           error, sizeof(error)) != 0,
              "wrong marker rejected");
    } else {
        printf("  SKIP settings tests (fixtures not found)\n");
    }
    free(ps5_settings);
    free(ns2_settings);

    free(ps5_main);
    free(ns2_main);
}

int main(int argc, char **argv)
{
    test_util();
    test_json();
    test_profile();
    test_gvas(argc > 1 ? argv[1] : "",
              argc > 2 ? argv[2] : "",
              argc > 3 ? argv[3] : "",
              argc > 4 ? argv[4] : "");

    printf("\n%d checks, %d failure(s)\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
