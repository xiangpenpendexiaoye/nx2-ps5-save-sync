/* Game profiles: how one cross-platform title lines up between PS5 and NS2.
 *
 * A profile answers four questions for the sync engine:
 *   1. which PS5 title id and which Switch 2 title id are the same game,
 *   2. which file inside the PS5 save corresponds to which file inside the
 *      Switch 2 save,
 *   3. how those files convert (`converter`),
 *   4. where the platform-specific part of a GVAS file ends (`marker`).
 *
 * Profiles live in sdmc:/config/ps5savesync/profiles.json; a built-in entry
 * (Stellar Blade, verified byte-for-byte with the converter skill) is used
 * when that file is missing or unreadable. Adding a game means adding an entry,
 * not changing C code.
 *
 * File names may contain placeholders (`{slot}` / `${slot}`, see pattern.h) so a
 * multi-slot game needs one rule instead of one rule per slot.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define PROFILE_MAX_GAMES 16
#define PROFILE_MAX_FILES 6

/* How one mapped file is turned into the other console's file.
 *
 *   AUTO  what earlier versions did implicitly: GVAS when a marker is set,
 *         otherwise a JSON field merge when both sides are JSON documents, and a
 *         plain byte copy as the last resort.
 *   GVAS  splice the payload onto the other platform's GVAS header (`marker`).
 *   JSON  merge the source's fields into the target document, keeping the
 *         target's account-local keys.
 *   RAW   copy the bytes unchanged.
 *
 * An explicit converter never falls back silently: a save that does not fit it
 * is reported instead of being overwritten with something the game cannot read. */
typedef enum {
    PROFILE_CONVERTER_AUTO = 0,
    PROFILE_CONVERTER_GVAS,
    PROFILE_CONVERTER_JSON,
    PROFILE_CONVERTER_RAW,
} ProfileConverter;

typedef struct {
    char ps5_save[64];  /* part of the PS5 save folder name, e.g. StellarBladeSave00 */
    char ps5_file[96];  /* file inside that save, e.g. ue4savegame.dpx.sav */
    char ns2_file[96];  /* file inside the Switch 2 save */
    char marker[64];    /* GVAS save-game class name used as the splice point */
    ProfileConverter converter;
    bool optional;      /* a missing optional file is skipped, not fatal */
} ProfileFile;

typedef struct {
    char id[40];
    char name_en[64];
    char name_zh[64];
    char ps5_title[17];
    char ns2_title[17];
    int file_count;
    ProfileFile files[PROFILE_MAX_FILES];
} GameProfile;

typedef struct {
    int count;
    bool from_file;
    GameProfile games[PROFILE_MAX_GAMES];
} ProfileSet;

/* Loads profiles.json; falls back to the built-in entry. */
void profiles_load(ProfileSet *set, const char *path);

/* Writes the built-in profile set to `path` so a user can edit it. */
int profiles_write_default(const char *path);

const GameProfile *profiles_find_by_ps5(const ProfileSet *set, const char *ps5_title);
const GameProfile *profiles_find_by_ns2(const ProfileSet *set, const char *ns2_title);

/* Localised display name (falls back to English, then the id). */
const char *profile_name(const GameProfile *profile, bool chinese);

/* `converter` value handling: an absent key means AUTO, an unknown word is kept
 * as AUTO so a profile written for a newer version still loads. */
ProfileConverter profile_converter_from_name(const char *name);
const char *profile_converter_name(ProfileConverter converter);
