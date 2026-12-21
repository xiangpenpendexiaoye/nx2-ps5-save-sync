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
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "gvas.h"
#include "json.h"
#include "pattern.h"
#include "profile.h"
#include "util.h"

static int failures;
static int checks;

static void mkdir_portable(const char *path)
{
    mkdir(path, 0777);
}

static void write_text(const char *path, const char *text)
{
    FILE *file = fopen(path, "wb");
    if (!file)
        return;
    fputs(text, file);
    fclose(file);
}

/* Only ever used on the scratch folders this test creates under the build dir. */
static void remove_tree_for_test(const char *root)
{
    static char names[32][96];
    int count = util_list_files(root, names, 32);
    char path[160];
    for (int i = 0; i < count; ++i) {
        snprintf(path, sizeof(path), "%.32s/%.95s", root, names[i]);
        remove(path);
    }
    static const char *dirs[] = {"SystemData", "QuickSave0"};
    for (unsigned i = 0; i < sizeof(dirs) / sizeof(dirs[0]); ++i) {
        snprintf(path, sizeof(path), "%.32s/%s", root, dirs[i]);
        rmdir(path);
    }
    rmdir(root);
}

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

    check_text(util_basename("SystemData/data.save"), "data.save", "basename of a nested path");
    check_text(util_basename("StellarBladeSave00"), "StellarBladeSave00", "basename of a bare name");
    check_text(util_basename(""), "", "basename of an empty path");
}

/* A save that keeps its files in folders (HITMAN) has to be listed, backed up and
 * restored with that layout intact. */
static void test_nested_listing(void)
{
    printf("nested listing\n");
    const char *root = "build-test-save";
    remove_tree_for_test(root);
    mkdir_portable(root);
    mkdir_portable("build-test-save/SystemData");
    mkdir_portable("build-test-save/QuickSave0");
    write_text("build-test-save/SystemData/index.save", "abc");
    write_text("build-test-save/SystemData/data.save", "defg");
    write_text("build-test-save/QuickSave0/data.save", "hijkl");

    static char names[32][96];
    int count = util_list_files(root, names, 32);
    check(count == 3, "three nested files found");
    bool saw_index = false;
    bool saw_quick = false;
    for (int i = 0; i < count; ++i) {
        if (strcmp(names[i], "SystemData/index.save") == 0)
            saw_index = true;
        if (strcmp(names[i], "QuickSave0/data.save") == 0)
            saw_quick = true;
    }
    check(saw_index, "relative path keeps the folder");
    check(saw_quick, "second folder listed");
    remove_tree_for_test(root);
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

static void test_pattern(void)
{
    printf("pattern\n");
    PatternBind bind;
    char out[96];

    check(!pattern_has_placeholder("ue4savegame.dpx.sav"), "plain name has no placeholder");
    check(pattern_has_placeholder("data{slot}.bin"), "brace placeholder found");
    check(pattern_has_placeholder("data${slot}.bin"), "dollar placeholder found");

    memset(&bind, 0, sizeof(bind));
    check(pattern_match("data{slot}.bin", "data000.bin", &bind), "slot captured");
    check(bind.count == 1, "one binding");
    check_text(bind.values[0], "000", "slot value");
    check(pattern_expand("data{slot}.bin", &bind, out, sizeof(out)) == 0 &&
              strcmp(out, "data000.bin") == 0,
          "expand round-trip");

    /* The same name binds the same text on both sides: that is what pairs the
     * two consoles' files. */
    check(pattern_match("data${slot}.bin", "data000.bin", &bind), "shared binding reused");
    check(!pattern_match("data{slot}.bin", "data00-1.bin", &bind), "different value rejected");

    /* A failed match must leave the bindings untouched so the caller can go on
     * with the next candidate. */
    PatternBind fresh;
    memset(&fresh, 0, sizeof(fresh));
    check(!pattern_match("data{slot}.bin", "nope", &fresh), "no match");
    check(fresh.count == 0, "failed match leaves no bindings");

    memset(&fresh, 0, sizeof(fresh));
    check(pattern_match_contains("PRAGMATA{slot}", "sdimg_sce_bu_PRAGMATA2", &fresh),
          "contains match");
    check(fresh.count == 1 && strcmp(fresh.values[0], "2") == 0, "contains binding");

    memset(&fresh, 0, sizeof(fresh));
    check(pattern_match("StellarBladeSave00", "StellarBladeSave00", &fresh),
          "literal pattern matches its text");
    check(!pattern_match("StellarBladeSave00", "StellarBladeSave01", &fresh),
          "literal pattern rejects another name");

    /* Two placeholders, and the tail literal decides where the first one ends. */
    memset(&fresh, 0, sizeof(fresh));
    check(pattern_match("{a}-{b}.sav", "1-2.sav", &fresh), "two placeholders");
    check(fresh.count == 2, "two bindings");
    check(strcmp(fresh.names[0], "a") == 0 && strcmp(fresh.values[0], "1") == 0, "first name");
    check(strcmp(fresh.names[1], "b") == 0 && strcmp(fresh.values[1], "2") == 0, "second name");
    check(pattern_expand("{a}-{b}.sav", &fresh, out, sizeof(out)) == 0 &&
              strcmp(out, "1-2.sav") == 0,
          "two-placeholder expand");

    /* An unbound name cannot be expanded, and a malformed pattern never matches. */
    memset(&fresh, 0, sizeof(fresh));
    check(pattern_expand("{missing}.bin", &fresh, out, sizeof(out)) != 0, "unbound expand fails");
    check(!pattern_match("data{slot.bin", "data0.bin", &fresh), "unclosed brace rejected");
    check(!pattern_match("data{}.bin", "data0.bin", &fresh), "empty name rejected");

    /* A placeholder never matches an empty string. */
    memset(&fresh, 0, sizeof(fresh));
    check(!pattern_match("data{slot}", "data", &fresh), "placeholder needs at least one byte");
}

static void test_profile(void)
{
    printf("profile\n");
    ProfileSet set;
    profiles_load(&set, NULL);
    check(set.count == 3, "built-in profile count");
    check(!set.from_file, "built-in marked as such");

    const GameProfile *game = profiles_find_by_ps5(&set, "PPSA13198");
    check(game != NULL, "find by ps5 title");
    if (game) {
        check_text(game->ns2_title, "0400341027e14000", "ns2 title");
        check(game->file_count == 2, "two file mappings");
        check_text(game->files[0].ps5_file, "ue4savegame.dpx.sav", "ps5 file");
        check_text(game->files[0].ns2_file, "StellarBladeSave00", "ns2 file");
        check_text(game->files[0].marker, "/Script/SB.SBSaveGame", "main marker");
        check(game->files[0].converter == PROFILE_CONVERTER_GVAS, "main converter is gvas");
        check(!game->files[0].optional, "main file required");
        check(game->files[1].optional, "settings file optional");
        check_text(game->files[1].marker, "/Script/SB.SBGameOptionSaveData", "settings marker");
        check(game->files[1].converter == PROFILE_CONVERTER_GVAS, "settings converter is gvas");
    }
    check(profiles_find_by_ns2(&set, "0400341027e14000") != NULL, "find by ns2 title");
    check(profiles_find_by_ps5(&set, "PPSA99999") == NULL, "unknown title");

    /* HITMAN: one placeholder rule has to cover every save folder and file. */
    const GameProfile *hitman = profiles_find_by_ps5(&set, "PPSA16388");
    check(hitman != NULL, "hitman profile present");
    if (hitman) {
        check_text(hitman->ns2_title, "04006CC0223D2000", "hitman ns2 title");
        check(hitman->file_count == 1, "hitman has one rule");
        check(hitman->files[0].converter == PROFILE_CONVERTER_RAW, "hitman is a raw copy");
        check_text(hitman->files[0].ps5_save, "sdimg_{save}", "hitman ps5 save pattern");
        check_text(hitman->files[0].ns2_file, "{save}/{file}", "hitman ns2 pattern");
        check(!hitman->files[0].optional, "hitman rule is not optional");

        /* Walk the rule the way the sync engine does: PS5 folder first, then its
         * file, then the Switch 2 path, with all three sharing the bindings. */
        PatternBind bind;
        memset(&bind, 0, sizeof(bind));
        check(pattern_match_contains("sdimg_{save}", "sdimg_SystemData", &bind), "folder binds");
        check(bind.count == 1 && strcmp(bind.values[0], "SystemData") == 0, "save = SystemData");
        check(pattern_match("{file}", "data.save", &bind), "file binds");
        check(pattern_match("{save}/{file}", "SystemData/data.save", &bind), "ns2 path matches");
        PatternBind other = bind;
        check(!pattern_match("{save}/{file}", "LocalProfile/data.save", &other),
              "another folder is rejected by the same bindings");
        char expanded[96];
        check(pattern_expand("sdimg_{save}", &bind, expanded, sizeof(expanded)) == 0 &&
                  strcmp(expanded, "sdimg_SystemData") == 0,
              "expanded ps5 save name is searchable again");
    }

    /* The Adventures of Elliot: PS5 keeps "ue4savegame.dpx.sav" in sdimg_<slot>,
     * the Switch 2 names the file after the slot. */
    const GameProfile *elliot = profiles_find_by_ps5(&set, "PPSA32310");
    check(elliot != NULL, "elliot profile present");
    if (elliot) {
        check_text(elliot->ns2_title, "0400B6302227E000", "elliot ns2 title");
        check(elliot->file_count == 1, "elliot has one rule");
        check(elliot->files[0].converter == PROFILE_CONVERTER_RAW, "elliot is a raw copy");
        check_text(elliot->files[0].ps5_save, "sdimg_{slot}", "elliot ps5 save pattern");
        check_text(elliot->files[0].ps5_file, "ue4savegame.dpx.sav", "elliot ps5 file name");
        check_text(elliot->files[0].ns2_file, "{slot}", "elliot ns2 pattern");
        check(!elliot->files[0].optional, "elliot rule is not optional");

        PatternBind bind;
        memset(&bind, 0, sizeof(bind));
        check(pattern_match_contains("sdimg_{slot}", "sdimg_Game0", &bind), "slot binds");
        check(bind.count == 1 && strcmp(bind.values[0], "Game0") == 0, "slot = Game0");
        check(pattern_match("ue4savegame.dpx.sav", "ue4savegame.dpx.sav", &bind),
              "ps5 file name matches literally");
        check(pattern_match("{slot}", "Game0", &bind), "ns2 file matches its slot");
        PatternBind other = bind;
        check(!pattern_match("{slot}", "Game1", &other), "a different slot is rejected");
    }

    /* The converter word in a profile is data, so it has to survive both ways. */
    check(profile_converter_from_name("gvas") == PROFILE_CONVERTER_GVAS, "parse gvas");
    check(profile_converter_from_name("JSON") == PROFILE_CONVERTER_JSON, "parse JSON");
    check(profile_converter_from_name("raw") == PROFILE_CONVERTER_RAW, "parse raw");
    check(profile_converter_from_name("") == PROFILE_CONVERTER_AUTO, "absent means auto");
    check(profile_converter_from_name("hologram") == PROFILE_CONVERTER_AUTO,
          "unknown converter falls back to auto");
    check_text(profile_converter_name(PROFILE_CONVERTER_JSON), "json", "name of json");
    check_text(profile_converter_name(PROFILE_CONVERTER_AUTO), "auto", "name of auto");

    /* A hand-written profile that uses every new key at once. */
    static const char custom[] =
        "{\"schema\":2,\"games\":[{\"id\":\"slots\",\"ps5_title\":\"PPSA00001\","
        "\"ns2_title\":\"0400000000000001\",\"files\":["
        "{\"ps5_save\":\"S{slot}\",\"ps5_file\":\"data{slot}.bin\","
        "\"ns2_file\":\"data{slot}.bin\",\"converter\":\"raw\"},"
        "{\"ps5_save\":\"Setting\",\"ps5_file\":\"s.json\",\"ns2_file\":\"s.json\","
        "\"converter\":\"json\",\"optional\":true}]}]}";
    const char *custom_path = "build-test-custom.json";
    check(util_write_file(custom_path, custom, sizeof(custom) - 1) == 0, "write custom profile");
    ProfileSet custom_set;
    profiles_load(&custom_set, custom_path);
    check(custom_set.from_file, "custom profile loaded");
    /* The user's own entries come first, the built-in ones are appended so a new
     * release can ship a game without editing this file. */
    check(custom_set.count == 4 && custom_set.games[0].file_count == 2,
          "custom file count plus built-ins");
    check(profiles_find_by_ps5(&custom_set, "PPSA00001") != NULL, "custom entry kept");
    check(profiles_find_by_ps5(&custom_set, "PPSA13198") != NULL, "built-ins appended");
    if (custom_set.count == 4) {
        check(custom_set.games[0].files[0].converter == PROFILE_CONVERTER_RAW, "raw parsed");
        check(pattern_has_placeholder(custom_set.games[0].files[0].ps5_file), "placeholder kept");
        check(custom_set.games[0].files[1].converter == PROFILE_CONVERTER_JSON, "json parsed");
        check(custom_set.games[0].files[1].optional, "optional parsed");
    }
    remove(custom_path);

    const char *path = "build-test-profiles.json";
    remove(path);
    check(profiles_write_default(path) == 0, "write default profiles");
    ProfileSet loaded;
    profiles_load(&loaded, path);
    check(loaded.from_file, "profiles read back from file");
    check(loaded.count == 3, "round-trip count");
    if (loaded.count == 3)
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
    test_nested_listing();
    test_json();
    test_pattern();
    test_profile();
    test_gvas(argc > 1 ? argv[1] : "",
              argc > 2 ? argv[2] : "",
              argc > 3 ? argv[3] : "",
              argc > 4 ? argv[4] : "");

    printf("\n%d checks, %d failure(s)\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
