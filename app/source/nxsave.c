#include "nxsave.h"

#include <stdio.h>
#include <string.h>

#include <zlib.h>

#include "image.h"

const char *nx_result_text(Result result, char *buffer, size_t buffer_size)
{
    snprintf(buffer, buffer_size, "0x%08X (module %u, description %u)",
             (unsigned)result, (unsigned)R_MODULE(result), (unsigned)R_DESCRIPTION(result));
    return buffer;
}

void nx_uid_text(AccountUid uid, char *out, size_t out_size)
{
    snprintf(out, out_size, "%016llX%016llX", (unsigned long long)uid.uid[1],
             (unsigned long long)uid.uid[0]);
}

static void set_error(char *error, size_t error_size, const char *text)
{
    if (error && error_size)
        snprintf(error, error_size, "%s", text);
}

static bool uid_equal(AccountUid a, AccountUid b)
{
    return a.uid[0] == b.uid[0] && a.uid[1] == b.uid[1];
}

/* ------------------------------------------------------------- accounts */

int nx_accounts_load(NxAccountList *list, char *error, size_t error_size)
{
    list->count = 0;
    list->selected = 0;

    AccountUid uids[NX_MAX_ACCOUNTS];
    s32 total = 0;
    Result rc = accountListAllUsers(uids, NX_MAX_ACCOUNTS, &total);
    if (R_FAILED(rc)) {
        char text[96];
        snprintf(error, error_size, "cannot list accounts: %s",
                 nx_result_text(rc, text, sizeof(text)));
        return -1;
    }
    if (total <= 0) {
        set_error(error, error_size, "no user account on this console");
        return -1;
    }
    if (total > NX_MAX_ACCOUNTS)
        total = NX_MAX_ACCOUNTS;

    for (s32 i = 0; i < total; ++i) {
        NxAccount *account = &list->items[list->count];
        memset(account, 0, sizeof(*account));
        account->uid = uids[i];
        snprintf(account->nickname, sizeof(account->nickname), "User %d", (int)i + 1);

        AccountProfile profile;
        if (R_SUCCEEDED(accountGetProfile(&profile, uids[i]))) {
            AccountProfileBase base;
            AccountUserData user;
            if (R_SUCCEEDED(accountProfileGet(&profile, &user, &base)) && base.nickname[0])
                snprintf(account->nickname, sizeof(account->nickname), "%s", base.nickname);

            u32 image_size = 0;
            if (R_SUCCEEDED(accountProfileGetImageSize(&profile, &image_size)) &&
                image_size > 0 && image_size <= 0x40000) {
                static uint8_t buffer[0x40000];
                u32 loaded = 0;
                if (R_SUCCEEDED(accountProfileLoadImage(&profile, buffer, image_size, &loaded)) &&
                    loaded > 0) {
                    Image avatar;
                    if (image_decode_scaled(buffer, loaded, 64, 64, &avatar)) {
                        memcpy(account->avatar, avatar.pixels, sizeof(account->avatar));
                        account->has_avatar = true;
                        image_free(&avatar);
                    }
                }
            }
            accountProfileClose(&profile);
        }
        ++list->count;
    }
    return list->count > 0 ? 0 : -1;
}

/* -------------------------------------------------------------- titles */

/* Reads every save-data entry of the user once so title lookups stay cheap. */
static int read_save_infos(AccountUid uid, uint64_t *app_ids, uint64_t *sizes, int max,
                           char *error, size_t error_size)
{
    FsSaveDataInfoReader reader;
    Result rc = fsOpenSaveDataInfoReader(&reader, FsSaveDataSpaceId_User);
    if (R_FAILED(rc)) {
        char text[96];
        snprintf(error, error_size, "cannot enumerate saves: %s",
                 nx_result_text(rc, text, sizeof(text)));
        return -1;
    }

    int count = 0;
    FsSaveDataInfo info;
    for (;;) {
        s64 total = 0;
        rc = fsSaveDataInfoReaderRead(&reader, &info, 1, &total);
        if (R_FAILED(rc) || total == 0)
            break;
        if (info.save_data_type != FsSaveDataType_Account)
            continue;
        if (!uid_equal(info.uid, uid))
            continue;
        if (info.save_data_rank == FsSaveDataRank_Secondary)
            continue;
        bool known = false;
        for (int i = 0; i < count; ++i) {
            if (app_ids[i] == info.application_id) {
                if (info.size > (u64)sizes[i])
                    sizes[i] = info.size;
                known = true;
                break;
            }
        }
        if (!known && count < max) {
            app_ids[count] = info.application_id;
            sizes[count] = info.size;
            ++count;
        }
    }
    fsSaveDataInfoReaderClose(&reader);
    return count;
}

/* Language index inside NacpStruct.lang[] follows the SetLanguage order. */
static int preferred_language_index(void)
{
    u64 code = 0;
    SetLanguage language = SetLanguage_ENUS;
    if (R_FAILED(setGetSystemLanguage(&code)) || R_FAILED(setMakeLanguage(code, &language)))
        return 0;
    int index = (int)language;
    return index >= 0 && index < 16 ? index : 0;
}

void nx_title_name(const NacpStruct *nacp, char *out, size_t out_size)
{
    out[0] = '\0';
    if (!nacp)
        return;

    /* Switch 2 firmware 21+ may compress the language table; format 1 is raw
     * DEFLATE over NacpLanguageEntry[32]. */
    static NacpLanguageEntry decoded[32];
    const NacpLanguageEntry *entries = NULL;
    size_t count = 0;

    if (nacp->titles_data_format == 0) {
        entries = nacp->lang_data.lang;
        count = 16;
    } else if (nacp->titles_data_format == 1) {
        const NacpLanguageEntryData *data = &nacp->lang_data;
        if (data->compressed_data.buffer_size == 0 ||
            data->compressed_data.buffer_size > sizeof(data->compressed_data.buffer))
            return;
        z_stream stream;
        memset(&stream, 0, sizeof(stream));
        if (inflateInit2(&stream, -15) != Z_OK)
            return;
        stream.next_in = (Bytef *)data->compressed_data.buffer;
        stream.avail_in = data->compressed_data.buffer_size;
        stream.next_out = (Bytef *)decoded;
        stream.avail_out = sizeof(decoded);
        int result = inflate(&stream, Z_FINISH);
        inflateEnd(&stream);
        if (result != Z_STREAM_END && result != Z_OK)
            return;
        entries = decoded;
        count = 32;
    } else {
        return;
    }

    int preferred = preferred_language_index();
    if (preferred < (int)count && entries[preferred].name[0]) {
        snprintf(out, out_size, "%s", entries[preferred].name);
        return;
    }
    for (size_t i = 0; i < count && !out[0]; ++i) {
        if (entries[i].name[0])
            snprintf(out, out_size, "%s", entries[i].name);
    }
    if (!out[0] && entries[0].author[0])
        snprintf(out, out_size, "%s", entries[0].author);
}

int nx_title_info(uint64_t application_id, NsApplicationControlData *data, u64 *size,
                  char *error, size_t error_size)
{
    Result rc = nsGetApplicationControlData(NsApplicationControlSource_Storage, application_id,
                                            data, sizeof(*data), size);
    if (R_FAILED(rc)) {
        char text[96];
        snprintf(error, error_size, "NACP read failed: %s",
                 nx_result_text(rc, text, sizeof(text)));
        return -1;
    }
    return 0;
}

bool nx_app_installed(uint64_t application_id)
{
    /* One pass over the application records, cached for the session. */
    static uint64_t installed[NX_MAX_TITLES * 4];
    static int installed_count = -1;

    if (installed_count < 0) {
        installed_count = 0;
        NsApplicationRecord records[32];
        s32 offset = 0;
        for (;;) {
            s32 read = 0;
            Result rc = nsListApplicationRecord(records, 32, offset, &read);
            if (R_FAILED(rc) || read <= 0)
                break;
            for (s32 i = 0; i < read && installed_count < (int)(sizeof(installed) / sizeof(installed[0])); ++i)
                installed[installed_count++] = records[i].application_id;
            offset += read;
            if (read < 32)
                break;
        }
    }

    for (int i = 0; i < installed_count; ++i) {
        if (installed[i] == application_id)
            return true;
    }
    return false;
}

int nx_titles_load(NxTitleList *list, AccountUid uid, char *error, size_t error_size)
{
    list->count = 0;

    static uint64_t app_ids[NX_MAX_TITLES];
    static uint64_t sizes[NX_MAX_TITLES];
    int save_count = read_save_infos(uid, app_ids, sizes, NX_MAX_TITLES, error, error_size);
    if (save_count < 0)
        return -1;
    if (save_count == 0) {
        set_error(error, error_size, "this account has no game saves yet");
        return 0;
    }

    /* Titles are taken from the save list, which is exactly what the right
     * column is about; no need to walk every installed application. */
    for (int i = 0; i < save_count && list->count < NX_MAX_TITLES; ++i) {
        NxTitle *title = &list->items[list->count++];
        memset(title, 0, sizeof(*title));
        title->application_id = app_ids[i];
        title->has_save = true;
        title->save_size = sizes[i];
        snprintf(title->name, sizeof(title->name), "%016llX",
                 (unsigned long long)app_ids[i]);
    }
    return list->count;
}

/* ----------------------------------------------------- save containers */

int nx_find_save(uint64_t application_id, AccountUid uid, NxSave *out,
                 char *error, size_t error_size)
{
    memset(out, 0, sizeof(*out));

    FsSaveDataInfoReader reader;
    Result rc = fsOpenSaveDataInfoReader(&reader, FsSaveDataSpaceId_User);
    if (R_FAILED(rc)) {
        char text[96];
        snprintf(error, error_size, "cannot enumerate saves: %s",
                 nx_result_text(rc, text, sizeof(text)));
        return -1;
    }

    bool found = false;
    FsSaveDataInfo info;
    for (;;) {
        s64 total = 0;
        rc = fsSaveDataInfoReaderRead(&reader, &info, 1, &total);
        if (R_FAILED(rc) || total == 0)
            break;
        if (info.application_id != application_id)
            continue;
        if (info.save_data_type != FsSaveDataType_Account)
            continue;
        if (!uid_equal(info.uid, uid))
            continue;
        if (!found || info.save_data_rank == FsSaveDataRank_Primary) {
            out->application_id = info.application_id;
            out->uid = info.uid;
            out->save_index = info.save_data_index;
            out->size = info.size;
            found = true;
        }
        if (info.save_data_rank == FsSaveDataRank_Primary)
            break;
    }
    fsSaveDataInfoReaderClose(&reader);

    if (!found) {
        snprintf(error, error_size, "no save data yet for %016llX",
                 (unsigned long long)application_id);
        return -1;
    }
    return 0;
}

static uint64_t round_up_16k(uint64_t value)
{
    const uint64_t unit = 0x4000;
    return (value + unit - 1) / unit * unit;
}

int nx_create_save(uint64_t application_id, AccountUid uid, uint64_t payload_size,
                   NxSave *out, char *error, size_t error_size)
{
    /* Prefer the sizes the game itself declared in its NACP. */
    static NsApplicationControlData control;
    u64 control_size = 0;
    uint64_t data_size = 0;
    uint64_t journal_size = 0;
    if (nx_title_info(application_id, &control, &control_size, error, error_size) == 0) {
        const NacpStruct *nacp = &control.nacp;
        data_size = nacp->user_account_save_data_size_max > nacp->user_account_save_data_size
                        ? nacp->user_account_save_data_size_max
                        : nacp->user_account_save_data_size;
        journal_size = nacp->user_account_save_data_journal_size_max >
                               nacp->user_account_save_data_journal_size
                           ? nacp->user_account_save_data_journal_size_max
                           : nacp->user_account_save_data_journal_size;
    }

    if (data_size < payload_size)
        data_size = round_up_16k(payload_size + payload_size / 8 + 0x10000);
    if (data_size == 0)
        data_size = round_up_16k(payload_size + 0x40000);
    if (journal_size == 0)
        journal_size = 0x200000; /* 2 MiB journal: the usual small-save value */

    FsSaveDataAttribute attribute;
    memset(&attribute, 0, sizeof(attribute));
    attribute.application_id = application_id;
    attribute.uid = uid;
    attribute.save_data_type = FsSaveDataType_Account;
    attribute.save_data_rank = FsSaveDataRank_Primary;
    attribute.save_data_index = 0;

    FsSaveDataCreationInfo creation;
    memset(&creation, 0, sizeof(creation));
    creation.save_data_size = (s64)data_size;
    creation.journal_size = (s64)journal_size;
    creation.available_size = 0x8000;
    creation.owner_id = application_id;
    creation.flags = 0;
    creation.save_data_space_id = FsSaveDataSpaceId_User;

    FsSaveDataMetaInfo meta;
    memset(&meta, 0, sizeof(meta));
    meta.size = 0;
    meta.type = FsSaveDataMetaType_Thumbnail;

    Result rc = fsCreateSaveDataFileSystem(&attribute, &creation, &meta);
    if (R_FAILED(rc)) {
        char text[96];
        snprintf(error, error_size, "cannot create save data: %s",
                 nx_result_text(rc, text, sizeof(text)));
        return -1;
    }

    out->application_id = application_id;
    out->uid = uid;
    out->save_index = 0;
    out->size = data_size;
    return 0;
}

int nx_mount(const NxSave *save, const char *device, char *error, size_t error_size)
{
    FsSaveDataAttribute attribute;
    memset(&attribute, 0, sizeof(attribute));
    attribute.application_id = save->application_id;
    attribute.uid = save->uid;
    attribute.save_data_type = FsSaveDataType_Account;
    attribute.save_data_rank = FsSaveDataRank_Primary;
    attribute.save_data_index = (s32)save->save_index;

    FsFileSystem filesystem;
    Result rc = fsOpenSaveDataFileSystem(&filesystem, FsSaveDataSpaceId_User, &attribute);
    if (R_FAILED(rc)) {
        char text[96];
        snprintf(error, error_size, "cannot open save container: %s",
                 nx_result_text(rc, text, sizeof(text)));
        return -1;
    }

    if (fsdevMountDevice(device, filesystem) < 0) {
        fsFsClose(&filesystem);
        snprintf(error, error_size, "cannot mount the container as %s:", device);
        return -1;
    }
    return 0;
}

int nx_unmount(const char *device, bool commit, char *error, size_t error_size)
{
    if (commit) {
        Result rc = fsdevCommitDevice(device);
        if (R_FAILED(rc)) {
            char text[96];
            snprintf(error, error_size, "commit failed: %s",
                     nx_result_text(rc, text, sizeof(text)));
            fsdevUnmountDevice(device);
            return -1;
        }
    }
    fsdevUnmountDevice(device);
    return 0;
}
