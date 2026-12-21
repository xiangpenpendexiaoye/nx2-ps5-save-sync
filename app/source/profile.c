#include "profile.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json.h"
#include "util.h"

/* Verified against the stellar-blade-save-converter-v2 skill: the PS5 export
 * of both saves is ue4savegame.dpx.sav, the Switch 2 side keeps the class name
 * as the file name, and the only platform difference is the GVAS header.
 *
 * HITMAN keeps one folder per save type on both consoles (PS5 "sdimg_SystemData"
 * holds index.save + data.save, Switch 2 keeps "SystemData/index.save"), so one
 * rule with placeholders pairs every folder and every file.
 *
 * The Adventures of Elliot stores its own "SaveDataVer" container in a file
 * still called ue4savegame.dpx.sav on the PS5, while the Switch 2 keeps the
 * slot name as the file name (Game0 / Game1 / System). One placeholder rule
 * pairs the three slots by their names. */
static const char DEFAULT_PROFILES[] =
    "{\n"
    "  \"schema\": 2,\n"
    "  \"games\": [\n"
    "    {\n"
    "      \"id\": \"stellar-blade\",\n"
    "      \"name_en\": \"Stellar Blade\",\n"
    "      \"name_zh\": \"剑星\",\n"
    "      \"ps5_title\": \"PPSA13198\",\n"
    "      \"ns2_title\": \"0400341027e14000\",\n"
    "      \"files\": [\n"
    "        {\"ps5_save\": \"StellarBladeSave00\", \"ps5_file\": \"ue4savegame.dpx.sav\",\n"
    "         \"ns2_file\": \"StellarBladeSave00\", \"converter\": \"gvas\",\n"
    "         \"marker\": \"/Script/SB.SBSaveGame\"},\n"
    "        {\"ps5_save\": \"StellarBladeSetting\", \"ps5_file\": \"ue4savegame.dpx.sav\",\n"
    "         \"ns2_file\": \"StellarBladeSetting\", \"converter\": \"gvas\",\n"
    "         \"marker\": \"/Script/SB.SBGameOptionSaveData\",\n"
    "         \"optional\": true}\n"
    "      ]\n"
    "    },\n"
    "    {\n"
    "      \"id\": \"hitman-woa\",\n"
    "      \"name_en\": \"HITMAN World of Assassination\",\n"
    "      \"name_zh\": \"杀手 暗杀世界\",\n"
    "      \"ps5_title\": \"PPSA16388\",\n"
    "      \"ns2_title\": \"04006CC0223D2000\",\n"
    "      \"files\": [\n"
    "        {\"ps5_save\": \"sdimg_{save}\", \"ps5_file\": \"{file}\",\n"
    "         \"ns2_file\": \"{save}/{file}\", \"converter\": \"raw\"}\n"
    "      ]\n"
    "    },\n"
    "    {\n"
    "      \"id\": \"elliot-millennium-tales\",\n"
    "      \"name_en\": \"The Adventures of Elliot: The Millennium Tales\",\n"
    "      \"name_zh\": \"冒险家艾略特的千年奇谭\",\n"
    "      \"ps5_title\": \"PPSA32310\",\n"
    "      \"ns2_title\": \"0400B6302227E000\",\n"
    "      \"files\": [\n"
    "        {\"ps5_save\": \"sdimg_{slot}\", \"ps5_file\": \"ue4savegame.dpx.sav\",\n"
    "         \"ns2_file\": \"{slot}\", \"converter\": \"raw\"}\n"
    "      ]\n"
    "    }\n"
    "  ]\n"
    "}\n";

static void copy_text(char *out, size_t out_size, const char *text)
{
    if (!out || out_size == 0)
        return;
    if (!text) {
        out[0] = '\0';
        return;
    }
    size_t length = strlen(text);
    if (length >= out_size)
        length = out_size - 1;
    memmove(out, text, length);
    out[length] = '\0';
}

static void copy_from_document(char *out, size_t out_size, const char *object,
                               const char *end, const char *key)
{
    if (!json_object_string(object, end, key, out, out_size))
        out[0] = '\0';
}

static int parse_set(ProfileSet *set, const char *text, size_t length)
{
    const char *end = text + length;
    const char *root = json_document_object(text, length);
    if (!root) {
        return -1;
    }
    const char *games = json_object_array(root, end, "games");
    if (!games) {
        return -1;
    }

    const char *cursor = games;
    const char *element_end = NULL;
    const char *element;
    while (set->count < PROFILE_MAX_GAMES &&
           (element = json_array_next(&cursor, end, &element_end)) != NULL) {
        if (*element != '{')
            continue;

        GameProfile *profile = &set->games[set->count];
        memset(profile, 0, sizeof(*profile));
        copy_from_document(profile->id, sizeof(profile->id), element, element_end, "id");
        copy_from_document(profile->name_en, sizeof(profile->name_en), element, element_end, "name_en");
        copy_from_document(profile->name_zh, sizeof(profile->name_zh), element, element_end, "name_zh");
        copy_from_document(profile->ps5_title, sizeof(profile->ps5_title), element, element_end, "ps5_title");
        copy_from_document(profile->ns2_title, sizeof(profile->ns2_title), element, element_end, "ns2_title");
        if (!profile->id[0])
            copy_text(profile->id, sizeof(profile->id), profile->ps5_title);

        const char *files = json_object_array(element, element_end, "files");
        if (files) {
            const char *file_cursor = files;
            const char *file_end = NULL;
            const char *file_element;
            while (profile->file_count < PROFILE_MAX_FILES &&
                   (file_element = json_array_next(&file_cursor, end, &file_end)) != NULL) {
                if (*file_element != '{')
                    continue;
                ProfileFile *file = &profile->files[profile->file_count];
                memset(file, 0, sizeof(*file));
                copy_from_document(file->ps5_save, sizeof(file->ps5_save), file_element, file_end, "ps5_save");
                copy_from_document(file->ps5_file, sizeof(file->ps5_file), file_element, file_end, "ps5_file");
                copy_from_document(file->ns2_file, sizeof(file->ns2_file), file_element, file_end, "ns2_file");
                copy_from_document(file->marker, sizeof(file->marker), file_element, file_end, "marker");
                char converter[16];
                copy_from_document(converter, sizeof(converter), file_element, file_end, "converter");
                file->converter = profile_converter_from_name(converter);
                json_object_bool(file_element, file_end, "optional", &file->optional);
                if (!file->ps5_file[0] || !file->ns2_file[0])
                    continue;
                ++profile->file_count;
            }
        }

        if (profile->file_count == 0 || !profile->ps5_title[0] || !profile->ns2_title[0])
            continue;
        ++set->count;
    }
    return set->count > 0 ? 0 : -1;
}

/* Built-in entries the user's profiles.json does not mention are still added: a
 * release that ships a newly verified game must not require the user to edit
 * the file (a game the user removed from their own file comes back, which is
 * the lesser evil compared to a new game silently staying unsupported). */
static void add_missing_builtins(ProfileSet *set)
{
    ProfileSet builtin;
    memset(&builtin, 0, sizeof(builtin));
    if (parse_set(&builtin, DEFAULT_PROFILES, sizeof(DEFAULT_PROFILES) - 1) != 0)
        return;
    for (int i = 0; i < builtin.count && set->count < PROFILE_MAX_GAMES; ++i) {
        bool present = false;
        for (int j = 0; j < set->count; ++j) {
            if (strcmp(set->games[j].ps5_title, builtin.games[i].ps5_title) == 0) {
                present = true;
                break;
            }
        }
        if (!present)
            set->games[set->count++] = builtin.games[i];
    }
}

void profiles_load(ProfileSet *set, const char *path)
{
    memset(set, 0, sizeof(*set));
    set->from_file = false;

    if (path && path[0]) {
        size_t size = 0;
        char *text = (char *)util_read_file(path, &size);
        if (text && size > 0) {
            int result = parse_set(set, text, size);
            free(text);
            if (result == 0) {
                set->from_file = true;
                add_missing_builtins(set);
                return;
            }
        } else {
            free(text);
        }
    }

    memset(set, 0, sizeof(*set));
    parse_set(set, DEFAULT_PROFILES, sizeof(DEFAULT_PROFILES) - 1);
}

int profiles_write_default(const char *path)
{
    return util_write_file(path, DEFAULT_PROFILES, sizeof(DEFAULT_PROFILES) - 1);
}

const GameProfile *profiles_find_by_ps5(const ProfileSet *set, const char *ps5_title)
{
    for (int i = 0; i < set->count; ++i) {
        if (strcmp(set->games[i].ps5_title, ps5_title) == 0)
            return &set->games[i];
    }
    return NULL;
}

const GameProfile *profiles_find_by_ns2(const ProfileSet *set, const char *ns2_title)
{
    for (int i = 0; i < set->count; ++i) {
        if (strcmp(set->games[i].ns2_title, ns2_title) == 0)
            return &set->games[i];
    }
    return NULL;
}

const char *profile_name(const GameProfile *profile, bool chinese)
{
    if (chinese && profile->name_zh[0])
        return profile->name_zh;
    if (profile->name_en[0])
        return profile->name_en;
    return profile->id;
}

ProfileConverter profile_converter_from_name(const char *name)
{
    if (!name || !name[0])
        return PROFILE_CONVERTER_AUTO;
    if (strcmp(name, "gvas") == 0 || strcmp(name, "GVAS") == 0)
        return PROFILE_CONVERTER_GVAS;
    if (strcmp(name, "json") == 0 || strcmp(name, "JSON") == 0)
        return PROFILE_CONVERTER_JSON;
    if (strcmp(name, "raw") == 0 || strcmp(name, "RAW") == 0)
        return PROFILE_CONVERTER_RAW;
    if (strcmp(name, "auto") == 0 || strcmp(name, "AUTO") == 0)
        return PROFILE_CONVERTER_AUTO;
    /* A word from a newer schema is not understood here; falling back to the
     * automatic path keeps the profile usable instead of dropping the game. */
    return PROFILE_CONVERTER_AUTO;
}

const char *profile_converter_name(ProfileConverter converter)
{
    switch (converter) {
    case PROFILE_CONVERTER_GVAS:
        return "gvas";
    case PROFILE_CONVERTER_JSON:
        return "json";
    case PROFILE_CONVERTER_RAW:
        return "raw";
    case PROFILE_CONVERTER_AUTO:
    default:
        return "auto";
    }
}
