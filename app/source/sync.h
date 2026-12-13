/* Sync engine: moves one pairing's saves between a PS5 and this Switch 2.
 *
 * Pull (PS5 -> NS2): mount the PS5 save, download each mapped file, splice the
 *   PS5 payload onto the Switch 2 file's GVAS header, back up the whole Switch 2
 *   save folder, write the new file and commit.
 * Push (NS2 -> PS5): read the Switch 2 file, download the PS5 file to obtain a
 *   platform header, splice the other way, upload the result into the mounted
 *   PS5 save and unmount to persist it.
 *
 * A mapping comes either from a profile (known game) or is detected at run time
 * by matching GVAS class names between the two saves, so a hand-made pairing
 * works for any Unreal Engine 4 game.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include <switch.h>

#include "app.h"
#include "profile.h"
#include "ps5.h"

/* Six verified files, and enough room for the slot-expanded rules of one game
 * (a profile rule with `{slot}` produces one entry per real slot pair). */
#define SYNC_MAX_FILES 16

typedef struct {
    char ns2_title[17];
    char ps5_title[17];
    const GameProfile *profile; /* NULL when the pairing was made by hand */
    AccountUid uid;
} SyncTarget;

typedef struct {
    const Ps5Server *server;
    SyncTarget target;
    SyncDirection direction;
    bool include_settings;
} SyncRequest;

typedef struct {
    int files_written;
    int files_skipped;
    bool save_created;
    char backup_dir[192];
    char summary[384];
} SyncResult;

/* Describes what a sync would do (which saves exist, what will be created or
 * overwritten, where the backup goes). Used by the confirmation screen. */
int sync_preview(const SyncRequest *request, char *text, size_t text_size,
                 char *error, size_t error_size);

/* Returns 0 on success; `error` holds a human-readable reason otherwise.
 * Log lines and progress go to the UI through app_log()/app_progress(). */
int sync_run(const SyncRequest *request, SyncResult *result, char *error, size_t error_size);

/* Restores the newest backup of this Switch 2 save into the save itself. */
#define SYNC_MAX_BACKUPS 16

int sync_preview_restore(const SyncRequest *request, char *text, size_t text_size,
                         char *error, size_t error_size);
int sync_restore_backup(const SyncRequest *request, SyncResult *result, char *error,
                        size_t error_size);

/* Backups of this save, newest first, as "<stamp>  <files> file(s)  <size>"
 * labels plus the directory behind each label. */
int sync_backup_list(const SyncRequest *request, char labels[][96], char dirs[][128],
                     int max);
int sync_preview_restore_at(const SyncRequest *request, const char *dir, char *text,
                            size_t text_size, char *error, size_t error_size);
int sync_restore_backup_at(const SyncRequest *request, const char *dir, SyncResult *result,
                           char *error, size_t error_size);
