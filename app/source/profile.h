/* Game profiles: how one cross-platform title lines up between PS5 and NS2.
 *
 * A profile answers three questions for the sync engine:
 *   1. which PS5 title id and which Switch 2 title id are the same game,
 *   2. which file inside the PS5 save corresponds to which file inside the
 *      Switch 2 save,
 *   3. how those files convert (currently: UE4 GVAS header splice).
 *
 * Profiles live in sdmc:/config/ps5savesync/profiles.json; a built-in entry
 * (Stellar Blade, verified byte-for-byte with the converter skill) is used
 * when that file is missing or unreadable.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define PROFILE_MAX_GAMES 16
#define PROFILE_MAX_FILES 6

typedef struct {
    char ps5_save[64];  /* part of the PS5 save folder name, e.g. StellarBladeSave00 */
    char ps5_file[96];  /* file inside that save, e.g. ue4savegame.dpx.sav */
    char ns2_file[96];  /* file inside the Switch 2 save */
    char marker[64];    /* GVAS save-game class name used as the splice point */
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
