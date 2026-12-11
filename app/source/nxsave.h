/* Switch 2 access: accounts, installed titles, and save-data containers.
 *
 * Saves live in encrypted containers reached through the stock fs service
 * (libnx under libounce on Switch 2). The app enumerates the save-data area for
 * a chosen account, opens one application's container, mounts it as a POSIX
 * device and works on the game's files with plain stdio. Committing the device
 * publishes the changes.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <switch.h>

#define NX_MAX_ACCOUNTS 8
#define NX_MAX_TITLES 64
#define NX_MAX_TITLE_SAVES 8

typedef struct {
    AccountUid uid;
    char nickname[64];
    bool has_avatar;
    uint32_t avatar[64 * 64]; /* 64x64 RGBA, decoded once per account */
} NxAccount;

typedef struct {
    int count;
    int selected;
    NxAccount items[NX_MAX_ACCOUNTS];
} NxAccountList;

typedef struct {
    uint64_t application_id;
    char name[160];
    bool name_loaded;
    bool has_save;
    int save_index;
    uint64_t save_size;
    int icon_slot;
} NxTitle;

typedef struct {
    int count;
    NxTitle items[NX_MAX_TITLES];
} NxTitleList;

typedef struct {
    uint64_t application_id;
    AccountUid uid;
    uint32_t save_index;
    uint64_t size;
} NxSave;

/* ---- accounts ----------------------------------------------------------- */

/* Lists the console's user accounts and decodes their avatars. */
int nx_accounts_load(NxAccountList *list, char *error, size_t error_size);

/* ---- titles ------------------------------------------------------------- */

/* Installed titles that have an account save for `uid`. */
int nx_titles_load(NxTitleList *list, AccountUid uid, char *error, size_t error_size);

/* Reads the NACP (name and JPEG icon) of one title; cached by the caller. */
int nx_title_info(uint64_t application_id, NsApplicationControlData *data, u64 *size,
                  char *error, size_t error_size);

/* True when the application is installed (the NACP is what tells us). */
bool nx_app_installed(uint64_t application_id);

/* Copy the best language entry's name into out (UTF-8, empty when unknown). */
void nx_title_name(const NacpStruct *nacp, char *out, size_t out_size);

/* ---- save containers ---------------------------------------------------- */

/* Finds the account save of `application_id` owned by `uid`. */
int nx_find_save(uint64_t application_id, AccountUid uid, NxSave *out,
                 char *error, size_t error_size);

/* Creates the container when the game has never saved yet; sizes follow the
 * NACP (or the requested payload when the NACP reports nothing). */
int nx_create_save(uint64_t application_id, AccountUid uid, uint64_t payload_size,
                   NxSave *out, char *error, size_t error_size);

int nx_mount(const NxSave *save, const char *device, char *error, size_t error_size);
int nx_unmount(const char *device, bool commit, char *error, size_t error_size);

/* Renders a libnx Result for the log: "0x0000-0000" plus module/description. */
const char *nx_result_text(Result result, char *buffer, size_t buffer_size);

/* Account uid as 32 hex digits, for settings files and backup folder names. */
void nx_uid_text(AccountUid uid, char *out, size_t out_size);
