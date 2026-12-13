#include "sync.h"

#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "gvas.h"
#include "jsonsave.h"
#include "nxsave.h"
#include "pattern.h"
#include "util.h"

#define NX_DEVICE "nxsave"
#define MAX_SAVE_BYTES (64u * 1024u * 1024u)
#define BACKUP_KEEP 10

typedef struct {
    char ps5_save[64];
    char ps5_file[96];
    char ns2_file[96];
    char marker[48];
    ProfileConverter converter;
    bool optional;
} FileMap;

typedef struct {
    int count;
    FileMap items[SYNC_MAX_FILES];
} Mapping;

static void set_error(char *error, size_t error_size, const char *text)
{
    if (error && error_size)
        snprintf(error, error_size, "%s", text);
}

/* Defined further down with the rest of the file layer; the mapping code above
 * needs them first. */
static int nx_collect_files(char names[][96], int max);
static int nx_header_from_sibling(const char *skip_file, const char *marker, uint8_t **header,
                                 size_t *header_size, char *error, size_t error_size);

/* --------------------------------------------------------------- mapping */

static void mapping_add(Mapping *mapping, const FileMap *map)
{
    if (mapping->count >= SYNC_MAX_FILES)
        return;
    mapping->items[mapping->count++] = *map;
}

static bool rule_has_placeholder(const ProfileFile *file)
{
    return pattern_has_placeholder(file->ps5_save) ||
           pattern_has_placeholder(file->ps5_file) ||
           pattern_has_placeholder(file->ns2_file);
}

/* Expands one rule whose names carry placeholders: every real (PS5 file, Switch 2
 * file) pair that matches the two patterns becomes one mapping entry, so a game
 * with nine slots needs one rule instead of nine. */
static int expand_rule(const SyncRequest *request, const Ps5SaveList *saves,
                       const ProfileFile *file, Mapping *mapping)
{
    static char ns2_names[64][96];
    static Ps5FileList ps5_files;

    const int ns2_count = nx_collect_files(ns2_names, 64);
    /* A busy console reports hundreds of saves of one title; mounting each of
     * them to read its file list would take minutes, so the expansion is capped
     * and says so instead of stalling. */
    const int mount_limit = 8;
    int mounts = 0;
    int added = 0;

    for (int s = 0; s < saves->count && mapping->count < SYNC_MAX_FILES; ++s) {
        const Ps5Save *save = &saves->items[s];
        if (strcmp(save->title_id, request->target.ps5_title) != 0)
            continue;
        if (save->backup || save->usb)
            continue;

        PatternBind save_bind;
        memset(&save_bind, 0, sizeof(save_bind));
        if (pattern_has_placeholder(file->ps5_save)) {
            if (!pattern_match_contains(file->ps5_save, save->save_name, &save_bind))
                continue;
        } else if (!util_contains(save->save_name, file->ps5_save)) {
            continue;
        }

        if (mounts >= mount_limit) {
            app_log("rule %s: more than %d matching PS5 saves, the rest are ignored",
                    file->ps5_save, mount_limit);
            break;
        }
        if (ps5_mount(request->server, save->index, NULL, 0) != 0)
            continue;
        ++mounts;
        bool listed = ps5_list_files(request->server, &ps5_files, NULL, 0) == 0;
        ps5_unmount(request->server, NULL, 0);
        if (!listed)
            continue;

        for (int f = 0; f < ps5_files.count && mapping->count < SYNC_MAX_FILES; ++f) {
            if (ps5_files.items[f].directory)
                continue;
            PatternBind file_bind = save_bind;
            if (pattern_has_placeholder(file->ps5_file)) {
                if (!pattern_match(file->ps5_file, ps5_files.items[f].name, &file_bind))
                    continue;
            } else if (strcmp(ps5_files.items[f].name, file->ps5_file) != 0) {
                continue;
            }

            for (int n = 0; n < ns2_count; ++n) {
                PatternBind bind = file_bind;
                if (pattern_has_placeholder(file->ns2_file)) {
                    if (!pattern_match(file->ns2_file, ns2_names[n], &bind))
                        continue;
                } else if (strcmp(ns2_names[n], file->ns2_file) != 0) {
                    continue;
                }

                FileMap map;
                memset(&map, 0, sizeof(map));
                /* Keep the save folder as a searchable fragment (with its slots
                 * filled in) so the later lookups find this very save again. */
                if (pattern_expand(file->ps5_save, &bind, map.ps5_save,
                                   sizeof(map.ps5_save)) != 0)
                    snprintf(map.ps5_save, sizeof(map.ps5_save), "%s", save->save_name);
                snprintf(map.ps5_file, sizeof(map.ps5_file), "%s", ps5_files.items[f].name);
                snprintf(map.ns2_file, sizeof(map.ns2_file), "%s", ns2_names[n]);
                snprintf(map.marker, sizeof(map.marker), "%s", file->marker);
                map.converter = file->converter;
                map.optional = file->optional;
                mapping_add(mapping, &map);
                ++added;
                break; /* one Switch 2 file per PS5 file */
            }
        }
    }

    if (added > 0)
        app_log("rule %s -> %s: %d file(s)", file->ps5_file, file->ns2_file, added);
    else if (!file->optional)
        app_log("rule %s -> %s matched nothing in these saves", file->ps5_file, file->ns2_file);
    return added;
}

static int mapping_from_profile(const SyncRequest *request, const Ps5SaveList *saves,
                                const GameProfile *profile, Mapping *mapping)
{
    mapping->count = 0;
    for (int i = 0; i < profile->file_count && mapping->count < SYNC_MAX_FILES; ++i) {
        const ProfileFile *file = &profile->files[i];
        if (rule_has_placeholder(file)) {
            expand_rule(request, saves, file, mapping);
            continue;
        }
        FileMap map;
        memset(&map, 0, sizeof(map));
        snprintf(map.ps5_save, sizeof(map.ps5_save), "%s", file->ps5_save);
        snprintf(map.ps5_file, sizeof(map.ps5_file), "%s", file->ps5_file);
        snprintf(map.ns2_file, sizeof(map.ns2_file), "%s", file->ns2_file);
        snprintf(map.marker, sizeof(map.marker), "%s", file->marker);
        map.converter = file->converter;
        map.optional = file->optional;
        app_log("rule %s -> %s (%s)", file->ps5_file, file->ns2_file,
                profile_converter_name(file->converter));
        if (file->converter == PROFILE_CONVERTER_GVAS && !file->marker[0])
            app_log("  warning: a gvas rule needs a marker");
        mapping_add(mapping, &map);
    }
    return mapping->count > 0 ? 0 : -1;
}

/* ---------------------------------------------------------- conversions */

static uint8_t *copy_bytes(const uint8_t *data, size_t size, size_t *out_size, char *error,
                           size_t error_size)
{
    uint8_t *out = malloc(size ? size : 1);
    if (!out) {
        set_error(error, error_size, "out of memory");
        return NULL;
    }
    if (size)
        memcpy(out, data, size);
    *out_size = size;
    return out;
}

/* Which conversion this pair actually needs. An explicit `converter` wins; `auto`
 * is derived from the data the way earlier versions did it. */
static ProfileConverter resolve_converter(const FileMap *map, const uint8_t *source,
                                          size_t source_size, const uint8_t *target,
                                          size_t target_size)
{
    if (map->converter != PROFILE_CONVERTER_AUTO)
        return map->converter;
    if (map->marker[0])
        return PROFILE_CONVERTER_GVAS;
    if (target && target_size > 0 && jsonsave_looks_like_json(source, source_size) &&
        jsonsave_looks_like_json(target, target_size))
        return PROFILE_CONVERTER_JSON;
    return PROFILE_CONVERTER_RAW;
}

/* Splice the PS5 payload onto the platform header of the Switch 2 file, or onto a
 * sibling GVAS header when this file does not exist on the Switch 2 yet. */
static int gvas_pull(const FileMap *map, const uint8_t *ps5_data, size_t ps5_size,
                     const uint8_t *existing, size_t existing_size, uint8_t **output,
                     size_t *output_size, GvasReport *report, char *error, size_t error_size)
{
    char gvas_error[GVAS_ERR_LEN] = {0};

    if (!map->marker[0]) {
        set_error(error, error_size,
                  "this rule asks for a GVAS splice but sets no marker");
        return -1;
    }
    if (existing && existing_size > 0)
        return gvas_convert(ps5_data, ps5_size, existing, existing_size, map->marker, output,
                            output_size, report, error, error_size);

    uint8_t *header = NULL;
    size_t header_size = 0;
    bool have_header = nx_header_from_sibling(map->ns2_file, map->marker, &header, &header_size,
                                              gvas_error, sizeof(gvas_error)) == 0;
    if (!have_header) {
        /* No Switch 2 platform header anywhere: write the PS5 file as it is and
         * say so. Refusing here would block the very first sync of a game that
         * has never saved on this console. */
        app_log("  warning: %s", gvas_error);
        app_log("  writing the PS5 file unchanged, the game may still accept it");
        *output = copy_bytes(ps5_data, ps5_size, output_size, error, error_size);
        if (!*output)
            return -1;
        memset(report, 0, sizeof(*report));
        report->output_size = *output_size;
        return 0;
    }

    size_t ps5_marker = 0;
    if (!gvas_find_marker(ps5_data, ps5_size, map->marker, &ps5_marker) || ps5_marker < 4) {
        set_error(error, error_size, "marker missing from the PS5 save");
        free(header);
        return -1;
    }
    size_t payload_offset = ps5_marker - 4;
    *output_size = header_size + (ps5_size - payload_offset);
    *output = malloc(*output_size ? *output_size : 1);
    if (!*output) {
        free(header);
        set_error(error, error_size, "out of memory");
        return -1;
    }
    memcpy(*output, header, header_size);
    memcpy(*output + header_size, ps5_data + payload_offset, ps5_size - payload_offset);
    memset(report, 0, sizeof(*report));
    report->output_size = *output_size;
    free(header);
    return 0;
}


/* ------------------------------------------------------------- file sinks */

typedef struct {
    FILE *file;
    uint64_t written;
    uint64_t reported;
    char label[96];
} FileSink;

static bool file_sink(void *context, const void *data, size_t length)
{
    FileSink *sink = context;
    if (fwrite(data, 1, length, sink->file) != length)
        return false;
    sink->written += length;
    if (sink->written - sink->reported >= 512u * 1024u) {
        sink->reported = sink->written;
        app_progress_hint(sink->label, sink->written);
    }
    return true;
}

/* ---------------------------------------------------------- NS2 file layer */

static bool nx_file_exists(const char *name)
{
    char path[UTIL_PATH_MAX];
    snprintf(path, sizeof(path), "%s:/%s", NX_DEVICE, name);
    struct stat info;
    return stat(path, &info) == 0;
}

/* How deep a save may nest its files. Some games keep one folder per slot
 * (HITMAN stores SystemData/index.save, LocalProfile/data.save, ...), so the
 * listing has to walk into them: a root-only listing saw zero files there and
 * the pairing was refused as "no matching file". */
#define NX_SAVE_DEPTH 4

static void nx_walk(const char *prefix, char names[][96], int *count, int max, int depth)
{
    char directory_path[UTIL_PATH_MAX];
    if (prefix[0])
        snprintf(directory_path, sizeof(directory_path), "%s:/%s", NX_DEVICE, prefix);
    else
        snprintf(directory_path, sizeof(directory_path), "%s:/", NX_DEVICE);

    DIR *directory = opendir(directory_path);
    if (!directory)
        return;
    struct dirent *entry;
    while (*count < max && (entry = readdir(directory)) != NULL) {
        if (entry->d_name[0] == '.')
            continue;
        char relative[UTIL_PATH_MAX];
        if (prefix[0])
            snprintf(relative, sizeof(relative), "%s/%s", prefix, entry->d_name);
        else
            snprintf(relative, sizeof(relative), "%s", entry->d_name);
        char path[UTIL_PATH_MAX];
        snprintf(path, sizeof(path), "%s:/%s", NX_DEVICE, relative);
        struct stat info;
        if (stat(path, &info) != 0)
            continue;
        if (S_ISDIR(info.st_mode)) {
            if (depth > 1)
                nx_walk(relative, names, count, max, depth - 1);
            continue;
        }
        if (!S_ISREG(info.st_mode))
            continue;
        /* Too long for the table: skip it rather than store a truncated name. */
        size_t length = strlen(relative);
        if (length >= 96)
            continue;
        memcpy(names[*count], relative, length + 1);
        ++*count;
    }
    closedir(directory);
}

/* Every regular file of the mounted save, as a path relative to its root
 * ("SystemData/data.save" as well as plain "StellarBladeSave00"). */
static int nx_collect_files(char names[][96], int max)
{
    int count = 0;
    nx_walk("", names, &count, max, NX_SAVE_DEPTH);
    return count;
}

static uint8_t *nx_read_file(const char *name, size_t *size)
{
    char path[UTIL_PATH_MAX];
    snprintf(path, sizeof(path), "%s:/%s", NX_DEVICE, name);
    return util_read_file(path, size);
}

/* Reads just the first bytes of a save file: enough to tell what container the
 * game uses without pulling a multi-megabyte file into memory. */
static bool nx_read_head(const char *name, uint8_t *head, size_t want, size_t *got)
{
    *got = 0;
    char path[UTIL_PATH_MAX];
    snprintf(path, sizeof(path), "%s:/%s", NX_DEVICE, name);
    FILE *file = fopen(path, "rb");
    if (!file)
        return false;
    size_t read = fread(head, 1, want, file);
    fclose(file);
    *got = read;
    return read > 0;
}

/* Reads the first 4 KB of a save file and decides whether the payload is
 * encrypted: an RE Engine "DSSS" container carries a flags word, and encrypted
 * payloads have a flat byte distribution (entropy ~8) while plain ones are full
 * of zeros and structure. */
static bool nx_encrypted_container(const char *name, bool *dsss, unsigned *flags,
                                   int *distinct, double *entropy)
{
    uint8_t head[4096];
    size_t got = 0;
    *dsss = false;
    *flags = 0;
    *distinct = 0;
    *entropy = 0.0;
    if (!nx_read_head(name, head, sizeof(head), &got) || got < 32)
        return false;

    size_t from = 0;
    if (got >= 16 && memcmp(head, "DSSS", 4) == 0) {
        *dsss = true;
        *flags = (unsigned)head[8] | ((unsigned)head[9] << 8) | ((unsigned)head[10] << 16) |
                 ((unsigned)head[11] << 24);
        from = 16;
    }

    int counts[256] = {0};
    size_t total = got - from;
    for (size_t i = from; i < got; ++i)
        ++counts[head[i]];
    for (int i = 0; i < 256; ++i) {
        if (counts[i] > 0) {
            ++*distinct;
            double p = (double)counts[i] / (double)total;
            *entropy -= p * (p > 0 ? log2(p) : 0.0);
        }
    }
    return *distinct > 200 || *entropy > 7.2;
}
/* First bytes of a buffer as hex + ASCII, for the log. */
static void format_head(const uint8_t *data, size_t size, char *out, size_t out_size)
{
    size_t limit = size < 16 ? size : 16;
    size_t used = 0;
    out[0] = '\0';
    for (size_t i = 0; i < limit && used + 5 < out_size; ++i)
        used += (size_t)snprintf(out + used, out_size - used, "%02x ", data[i]);
    if (used + 2 < out_size) {
        out[used++] = '|';
        for (size_t i = 0; i < limit && used + 2 < out_size; ++i)
            out[used++] = (data[i] >= 32 && data[i] < 127) ? (char)data[i] : '.';
        out[used] = '\0';
    }
}

static bool nx_file_size(const char *name, uint64_t *size)
{
    char path[UTIL_PATH_MAX];
    snprintf(path, sizeof(path), "%s:/%s", NX_DEVICE, name);
    struct stat info;
    if (stat(path, &info) != 0 || !S_ISREG(info.st_mode))
        return false;
    *size = (uint64_t)info.st_size;
    return true;
}

/* Finds a GVAS header donor inside the mounted save: games keep the same engine
 * header in every save they write, so a sibling file supplies the platform
 * header when the target file does not exist yet. */
static int nx_header_from_sibling(const char *skip_file, const char *marker,
                                  uint8_t **header, size_t *header_size,
                                  char *error, size_t error_size)
{
    static char names[64][96];
    int count = nx_collect_files(names, 64);
    for (int i = 0; i < count; ++i) {
        if (skip_file && strcmp(names[i], skip_file) == 0)
            continue;
        size_t size = 0;
        uint8_t *data = nx_read_file(names[i], &size);
        if (!data)
            continue;
        bool usable = gvas_is_save(data, size);
        if (usable) {
            char ignored[GVAS_ERR_LEN] = {0};
            usable = gvas_header_copy(data, size, marker, header, header_size,
                                      ignored, sizeof(ignored)) == 0;
        }
        free(data);
        if (usable) {
            app_log("  header donor: %s", names[i]);
            return 0;
        }
    }
    set_error(error, error_size, "this game has no Switch 2 save of that class yet");
    return -1;
}

static int nx_write_file(const char *name, const uint8_t *data, size_t size,
                         char *error, size_t error_size)
{
    char path[UTIL_PATH_MAX];
    snprintf(path, sizeof(path), "%s:/%s", NX_DEVICE, name);

    /* A nested file ("SystemData/data.save") needs its folder to exist; the game
     * usually created it already, but a restored backup may not have. */
    if (strchr(name, '/')) {
        char parent[UTIL_PATH_MAX];
        util_dirname(path, parent, sizeof(parent));
        util_mkdir_p(parent);
    }

    if (util_write_file(path, data, size) == 0)
        return 0;

    FILE *file = fopen(path, "wb");
    if (!file) {
        char message[192];
        const char *open_format = t("cannot open %s for writing", "无法写入文件 %s");
          snprintf(message, sizeof(message), open_format, path);
        set_error(error, error_size, message);
        return -1;
    }
    bool written = size == 0 || fwrite(data, 1, size, file) == size;
    if (fclose(file) != 0)
        written = false;
    if (!written) {
        char message[192];
        const char *write_format = t("cannot write %s (%u bytes)", "写入 %s 失败（%u 字节）");
          snprintf(message, sizeof(message), write_format, path, (unsigned)size);
        set_error(error, error_size, message);
        return -1;
    }
    return 0;
}

/* ------------------------------------------------------------- PS5 helpers */

static int ps5_fetch(const SyncRequest *request, int save_index, const char *save_name,
                     const char *file, uint8_t **data, size_t *size,
                     char *error, size_t error_size)
{
    *data = NULL;
    *size = 0;

    char directory[UTIL_PATH_MAX];
    snprintf(directory, sizeof(directory), APP_WORK_DIR "/%s/%s",
             request->target.ps5_title, save_name);
    util_mkdir_p(directory);

    char path[UTIL_PATH_MAX];
    snprintf(path, sizeof(path), "%s/%s", directory, file);

    if (ps5_mount(request->server, save_index, error, error_size) != 0)
        return -1;

    FILE *handle = fopen(path, "wb");
    if (!handle) {
        set_error(error, error_size, "cannot write the work file");
        ps5_unmount(request->server, NULL, 0);
        return -1;
    }
    FileSink sink;
    memset(&sink, 0, sizeof(sink));
    sink.file = handle;
    snprintf(sink.label, sizeof(sink.label), "%s", file);
    int result = ps5_download_file(request->server, file, file_sink, &sink, size,
                                   error, error_size);
    fclose(handle);
    ps5_unmount(request->server, NULL, 0);
    if (result != 0) {
        remove(path);
        return -1;
    }
    if (*size == 0)
        *size = (size_t)sink.written;

    *data = util_read_file(path, size);
    if (!*data) {
        set_error(error, error_size, "cannot read the downloaded file back");
        return -1;
    }
    return 0;
}

/* ------------------------------------------------------------- backups */

static int remove_tree(const char *path)
{
    DIR *directory = opendir(path);
    if (directory) {
        struct dirent *entry;
        while ((entry = readdir(directory)) != NULL) {
            if (entry->d_name[0] == '.' &&
                (entry->d_name[1] == '\0' || (entry->d_name[1] == '.' && entry->d_name[2] == '\0')))
                continue;
            char child[UTIL_PATH_MAX];
            snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
            struct stat info;
            if (stat(child, &info) == 0 && S_ISDIR(info.st_mode))
                remove_tree(child);
            else
                remove(child);
        }
        closedir(directory);
    }
    return rmdir(path);
}

/* Keeps the newest BACKUP_KEEP snapshots of one save series. */
static void prune_backups(const char *parent)
{
    /* Collect entries, sort by name (the name is a timestamp) and delete the
     * oldest ones beyond the limit. */
    static char names[64][24];
    int count = 0;
    DIR *directory = opendir(parent);
    if (!directory)
        return;
    struct dirent *entry;
    while (count < 64 && (entry = readdir(directory)) != NULL) {
        if (entry->d_name[0] == '.')
            continue;
        snprintf(names[count], sizeof(names[0]), "%s", entry->d_name);
        ++count;
    }
    closedir(directory);

    for (int i = 0; i < count; ++i) {
        for (int j = i + 1; j < count; ++j) {
            if (strcmp(names[j], names[i]) < 0) {
                char swap[24];
                memcpy(swap, names[i], sizeof(swap));
                memcpy(names[i], names[j], sizeof(swap));
                memcpy(names[j], swap, sizeof(swap));
            }
        }
    }
    for (int i = 0; i + BACKUP_KEEP < count; ++i) {
        char path[UTIL_PATH_MAX];
        snprintf(path, sizeof(path), "%s/%s", parent, names[i]);
        remove_tree(path);
    }
}

/* Copies every file of the mounted Switch 2 save into a timestamped folder and
 * writes a manifest. Returns 0 when at least the manifest could be written. */
static int backup_ns2_save(const char *ns2_title, const char *uid_text, const char *reason,
                           char *out_dir, size_t out_size, char *error, size_t error_size)
{
    char parent[UTIL_PATH_MAX];
    snprintf(parent, sizeof(parent), APP_BACKUP_DIR "/%s/%s", ns2_title, uid_text);
    util_mkdir_p(parent);

    char stamp[32];
    util_timestamp(stamp, sizeof(stamp));
    char directory[UTIL_PATH_MAX];
    snprintf(directory, sizeof(directory), "%s/%s", parent, stamp);
    util_mkdir_p(directory);

    static char names[64][96];
    int count = nx_collect_files(names, 64);
    int copied = 0;
    for (int i = 0; i < count; ++i) {
        char to[UTIL_PATH_MAX];
        snprintf(to, sizeof(to), "%s/%s", directory, names[i]);
        /* Keep the save's own folder layout, so a nested save can be restored
         * exactly as it was. */
        char parent_dir[UTIL_PATH_MAX];
        util_dirname(to, parent_dir, sizeof(parent_dir));
        util_mkdir_p(parent_dir);
        char from[UTIL_PATH_MAX];
        snprintf(from, sizeof(from), "%s:/%s", NX_DEVICE, names[i]);
        if (util_copy_file(from, to) == 0)
            ++copied;
    }

    char manifest[512];
    int used = snprintf(manifest, sizeof(manifest),
                        "PS5 SaveSync backup\nwhen: %s\nswitch2 title: %s\naccount: %s\n"
                        "reason: %s\nfiles: %d\n\n",
                        stamp, ns2_title, uid_text, reason, copied);
    for (int i = 0; i < count && used < (int)sizeof(manifest) - 64; ++i) {
        char path[UTIL_PATH_MAX];
        snprintf(path, sizeof(path), "%s:/%s", NX_DEVICE, names[i]);
        struct stat info;
        uint64_t size = stat(path, &info) == 0 ? (uint64_t)info.st_size : 0;
        char readable[32];
        util_format_size(readable, sizeof(readable), size);
        used += snprintf(manifest + used, sizeof(manifest) - (size_t)used, "- %s (%s)\n",
                         names[i], readable);
    }
    char manifest_path[UTIL_PATH_MAX];
    snprintf(manifest_path, sizeof(manifest_path), "%s/manifest.txt", directory);
    util_write_file(manifest_path, manifest, strlen(manifest));

    snprintf(out_dir, out_size, "%s", directory);
    prune_backups(parent);

    if (copied == 0 && count > 0) {
        set_error(error, error_size, "cannot copy the current save for backup");
        return -1;
    }
    app_log("  backup: %s", directory);
    app_progress(15, NULL);
    return 0;
}

/* Timestamp of the sync that is running, so every file of one upload lands in the
 * same PS5 backup folder instead of one folder per file. */
static char g_run_stamp[32];

/* The PS5 save is replaced in place on the console - Garlic has no undo - so the
 * exact bytes that are about to be overwritten are kept on the SD card first. */
static void backup_ps5_file(const SyncRequest *request, const char *save_name, const char *file,
                            const uint8_t *data, size_t size)
{
    if (!data || size == 0)
        return;
    char parent[UTIL_PATH_MAX];
    snprintf(parent, sizeof(parent), APP_BACKUP_DIR "/ps5/%s", request->target.ps5_title);
    char directory[UTIL_PATH_MAX];
    snprintf(directory, sizeof(directory), "%s/%s%s%s", parent,
             g_run_stamp[0] ? g_run_stamp : "unknown", save_name[0] ? "/" : "",
             save_name);
    util_mkdir_p(directory);

    char path[UTIL_PATH_MAX];
    snprintf(path, sizeof(path), "%s/%s", directory, util_basename(file));
    if (util_write_file(path, data, size) == 0) {
        app_log("  PS5 backup: %s", path);
        prune_backups(parent);
    } else {
        app_log("  warning: cannot keep a copy of the PS5 file at %s", path);
    }
}

/* A source with a flat byte distribution and no recognisable container is almost
 * certainly encrypted by the game itself: a byte copy then hands the other
 * console something it cannot read. zlib payloads, GVAS and DSSS containers are
 * excluded explicitly so the usual cases stay quiet. */
static bool looks_encrypted(const uint8_t *data, size_t size, double *entropy)
{
    *entropy = 0.0;
    if (!data || size < 4096)
        return false;
    if (size >= 4 && (memcmp(data, "GVAS", 4) == 0 || memcmp(data, "DSSS", 4) == 0))
        return false;
    if (data[0] == 0x78 && (data[1] == 0x01 || data[1] == 0x5e || data[1] == 0x9c ||
                            data[1] == 0xda))
        return false; /* zlib stream */
    if (data[0] == 0x1f && data[1] == 0x8b)
        return false; /* gzip */

    unsigned counts[256];
    memset(counts, 0, sizeof(counts));
    const size_t sample = size < 4096 ? size : 4096;
    for (size_t i = 0; i < sample; ++i)
        ++counts[data[i]];
    double value = 0.0;
    for (int i = 0; i < 256; ++i) {
        if (!counts[i])
            continue;
        double share = (double)counts[i] / (double)sample;
        value -= share * (log(share) / log(2.0));
    }
    *entropy = value;
    return value >= 7.5;
}

/* --------------------------------------------------- detection (pairings) */
typedef struct {
    char save_name[64];
    char file[96];
    char marker[48];
} GvasFile;

static int ps5_collect_gvas(const SyncRequest *request, int save_index, const char *save_name,
                            GvasFile *out, int max, char *error, size_t error_size)
{
    int found = 0;
    if (ps5_mount(request->server, save_index, error, error_size) != 0)
        return -1;

    static Ps5FileList files;
    if (ps5_list_files(request->server, &files, error, error_size) != 0) {
        ps5_unmount(request->server, NULL, 0);
        return -1;
    }

    char work_path[UTIL_PATH_MAX];
    snprintf(work_path, sizeof(work_path), APP_WORK_DIR "/%s/%s",
             request->target.ps5_title, save_name);
    util_mkdir_p(work_path);

    for (int i = 0; i < files.count && found < max; ++i) {
        const Ps5File *file = &files.items[i];
        if (file->directory || file->size == 0 || file->size > MAX_SAVE_BYTES)
            continue;
        if (util_contains(file->name, "sce_sys/") || util_contains(file->name, "chives.json"))
            continue;

        char path[UTIL_PATH_MAX];
        snprintf(path, sizeof(path), "%s/%s", work_path, "probe.tmp");
        FILE *handle = fopen(path, "wb");
        if (!handle)
            continue;
        FileSink sink;
        memset(&sink, 0, sizeof(sink));
        sink.file = handle;
        snprintf(sink.label, sizeof(sink.label), "%s", file->name);
        size_t received = 0;
        int result = ps5_download_file(request->server, file->name, file_sink, &sink,
                                       &received, NULL, 0);
        fclose(handle);
        if (result != 0) {
            remove(path);
            continue;
        }

        size_t size = 0;
        uint8_t *data = util_read_file(path, &size);
        remove(path);
        if (!data)
            continue;

        char marker[48];
        bool is_gvas = gvas_is_save(data, size) &&
                       gvas_detect_marker(data, size, marker, sizeof(marker));
        free(data);
        if (!is_gvas)
            continue;

        snprintf(out[found].save_name, sizeof(out[found].save_name), "%s", save_name);
        snprintf(out[found].file, sizeof(out[found].file), "%s", file->name);
        snprintf(out[found].marker, sizeof(out[found].marker), "%s", marker);
        ++found;
    }

    ps5_unmount(request->server, NULL, 0);
    return found;
}

static int nx_collect_gvas(GvasFile *out, int max)
{
    static char names[64][96];
    int count = nx_collect_files(names, 64);
    int found = 0;
    for (int i = 0; i < count && found < max; ++i) {
        size_t size = 0;
        uint8_t *data = nx_read_file(names[i], &size);
        if (!data)
            continue;
        char marker[48];
        bool is_gvas = size <= MAX_SAVE_BYTES && gvas_is_save(data, size) &&
                       gvas_detect_marker(data, size, marker, sizeof(marker));
        free(data);
        if (!is_gvas)
            continue;
        snprintf(out[found].save_name, sizeof(out[found].save_name), "%s", "");
        snprintf(out[found].file, sizeof(out[found].file), "%s", names[i]);
        snprintf(out[found].marker, sizeof(out[found].marker), "%s", marker);
        ++found;
    }
    return found;
}

/* Builds a mapping by matching GVAS class names, so a hand-made pairing works
 * without a profile. When the Switch 2 save has no UE4 file yet (fresh install,
 * nothing ever saved) the PS5 file names are used as a best effort so the sync
 * can still be attempted instead of being refused. */
static int mapping_detect(const SyncRequest *request, const Ps5SaveList *saves,
                          Mapping *mapping, char *error, size_t error_size)
{
    mapping->count = 0;

    static GvasFile ns2_files[SYNC_MAX_FILES * 2];
    int ns2_count = nx_collect_gvas(ns2_files, SYNC_MAX_FILES * 2);

    /* Walk the PS5 saves of this title; the first save with a known marker wins. */
    static const char *order[8] = {0};
    int tried = 0;
    for (int i = 0; i < saves->count && tried < 8; ++i) {
        if (strcmp(saves->items[i].title_id, request->target.ps5_title) != 0)
            continue;
        if (saves->items[i].backup || saves->items[i].usb)
            continue;
        order[tried++] = saves->items[i].save_name;
        if (tried == 8)
            break;
    }

    for (int s = 0; s < tried && mapping->count == 0; ++s) {
        int save_index = ps5_find_save(saves, request->target.ps5_title, order[s]);
        if (save_index < 0)
            continue;
        app_progress(20, order[s]);

        static GvasFile ps5_files[SYNC_MAX_FILES * 2];
        int ps5_count = ps5_collect_gvas(request, save_index, order[s], ps5_files,
                                         SYNC_MAX_FILES * 2, error, error_size);
        if (ps5_count <= 0)
            continue;

        for (int p = 0; p < ps5_count && mapping->count < SYNC_MAX_FILES; ++p) {
            bool matched = false;
            for (int n = 0; n < ns2_count; ++n) {
                if (strcmp(ps5_files[p].marker, ns2_files[n].marker) != 0)
                    continue;
                FileMap *map = &mapping->items[mapping->count++];
                memset(map, 0, sizeof(*map));
                snprintf(map->ps5_save, sizeof(map->ps5_save), "%s", order[s]);
                snprintf(map->ps5_file, sizeof(map->ps5_file), "%s", ps5_files[p].file);
                snprintf(map->ns2_file, sizeof(map->ns2_file), "%s", ns2_files[n].file);
                snprintf(map->marker, sizeof(map->marker), "%s", ps5_files[p].marker);
                map->optional = mapping->count > 1;
                matched = true;
                break;
            }
            if (!matched && ns2_count == 0 && mapping->count == 0) {
                /* No Switch 2 file to compare with: keep the PS5 file name and
                 * let the caller try. */
                FileMap *map = &mapping->items[mapping->count++];
                memset(map, 0, sizeof(*map));
                snprintf(map->ps5_save, sizeof(map->ps5_save), "%s", order[s]);
                snprintf(map->ps5_file, sizeof(map->ps5_file), "%s", ps5_files[p].file);
                snprintf(map->ns2_file, sizeof(map->ns2_file), "%s", ps5_files[p].file);
                snprintf(map->marker, sizeof(map->marker), "%s", ps5_files[p].marker);
                map->optional = false;
                app_log("  no Switch 2 save file yet: trying %s as %s", ps5_files[p].file,
                        ps5_files[p].file);
            }
        }
    }

    if (mapping->count == 0) {
        /* Not a UE4 save pair: pair files that carry the exact same name on both
         * sides. Every Switch 2 file is examined across ALL PS5 slots (each slot
         * of a multi-slot game holds one differently named file, so stopping at
         * the first slot copied the settings blob and left the progress alone).
         *
         * RE Engine saves ("DSSS") are refused here: the Switch 2 container is
         * encrypted (flags 0x10) while the PS5 one is plain (0x0), so writing
         * those bytes only makes the game throw the file away and re-initialise
         * its settings. */
        static char ns2_names[64][96];
        int ns2_files = nx_collect_files(ns2_names, 64);

        for (int n = 0; n < ns2_files; ++n) {
            uint8_t head[12] = {0};
            size_t head_size = 0;
            if (!nx_read_head(ns2_names[n], head, sizeof(head), &head_size))
                continue;
            if (head_size < 12 || memcmp(head, "DSSS", 4) != 0)
                continue;
            unsigned flags = (unsigned)head[8] | ((unsigned)head[9] << 8) |
                             ((unsigned)head[10] << 16) | ((unsigned)head[11] << 24);
            if (flags != 0) {
                app_log("%s is a DSSS container with flags 0x%x (encrypted payload)", ns2_names[n],
                        flags);
                set_error(error, error_size,
                          "this game stores an encrypted DSSS (RE Engine) save on Switch 2; "
                          "copying the PS5 file into it cannot work, so nothing was written");
                return -1;
            }
        }

        /* Gather the PS5 file names of every slot, with their sizes. */
        typedef struct {
            char name[96];
            uint64_t size;
            int slot;
        } Candidate;
        static Candidate candidates[96];
        int candidate_count = 0;
        for (int s = 0; s < tried && candidate_count < 96; ++s) {
            int save_index = ps5_find_save(saves, request->target.ps5_title, order[s]);
            if (save_index < 0)
                continue;
            app_progress(20, order[s]);
            static Ps5FileList files;
            if (ps5_mount(request->server, save_index, NULL, 0) != 0)
                continue;
            int listed = ps5_list_files(request->server, &files, NULL, 0);
            ps5_unmount(request->server, NULL, 0);
            if (listed != 0)
                continue;

            for (int f = 0; f < files.count && candidate_count < 96; ++f) {
                if (files.items[f].directory)
                    continue;
                if (util_contains(files.items[f].name, "sce_sys/"))
                    continue;
                if (strcmp(files.items[f].name, "chives.json") == 0)
                    continue;
                const char *base = strrchr(files.items[f].name, '/');
                base = base ? base + 1 : files.items[f].name;
                Candidate *entry = &candidates[candidate_count++];
                snprintf(entry->name, sizeof(entry->name), "%s", base);
                entry->size = files.items[f].size;
                entry->slot = s;
            }
        }

        /* One mapping per Switch 2 file, preferring the PS5 file with the same
         * name, then the same size, then the PS5 save whose folder name matches
         * the Switch 2 folder the file sits in ("SystemData/data.save" belongs to
         * the PS5 save called ...SystemData). */
        for (int n = 0; n < ns2_files && mapping->count < SYNC_MAX_FILES; ++n) {
            uint64_t ns2_size = 0;
            bool have_size = nx_file_size(ns2_names[n], &ns2_size);
            const char *ns2_base = util_basename(ns2_names[n]);
            char ns2_folder[96] = {0};
            const char *slash = strrchr(ns2_names[n], '/');
            if (slash && slash != ns2_names[n])
                snprintf(ns2_folder, sizeof(ns2_folder), "%.*s",
                         (int)(slash - ns2_names[n]), ns2_names[n]);

            int best = -1;
            int best_score = -1;
            for (int c = 0; c < candidate_count; ++c) {
                if (strcmp(candidates[c].name, ns2_base) != 0)
                    continue;
                int score = 0;
                if (!ns2_folder[0] || util_contains(order[candidates[c].slot], ns2_folder))
                    score += 2;
                if (have_size && candidates[c].size == ns2_size)
                    score += 4;
                if (score > best_score) {
                    best_score = score;
                    best = c;
                }
                if (best_score == 6)
                    break;
            }
            if (best < 0)
                continue;
            FileMap *map = &mapping->items[mapping->count++];
            memset(map, 0, sizeof(*map));
            snprintf(map->ps5_save, sizeof(map->ps5_save), "%s", order[candidates[best].slot]);
            snprintf(map->ps5_file, sizeof(map->ps5_file), "%s", candidates[best].name);
            snprintf(map->ns2_file, sizeof(map->ns2_file), "%s", ns2_names[n]);
            map->marker[0] = '\0'; /* no conversion: byte copy */
            map->optional = false;
            app_log("  same name: %s <-> %s/%s (PS5 %llu bytes, Switch 2 %llu bytes)",
                    ns2_names[n], order[candidates[best].slot], candidates[best].name,
                    candidates[best].size, ns2_size);
        }

        if (mapping->count == 0 && ns2_files == 1 && candidate_count == 1) {
            /* One data file on each side with different names (It Takes Two keeps a
             * single JSON profile called ue4savegame.dpx.sav on the PS5 and
             * ProfileData on the Switch 2): pair them as they are. */
            FileMap *map = &mapping->items[mapping->count++];
            memset(map, 0, sizeof(*map));
            snprintf(map->ps5_save, sizeof(map->ps5_save), "%s", order[candidates[0].slot]);
            snprintf(map->ps5_file, sizeof(map->ps5_file), "%s", candidates[0].name);
            snprintf(map->ns2_file, sizeof(map->ns2_file), "%s", ns2_names[0]);
            map->marker[0] = '\0'; /* no conversion: byte copy */
            map->optional = false;
            app_log("  one file on each side: %s <- %s (byte copy)", ns2_names[0],
                    candidates[0].name);
        }
    }

    if (mapping->count == 0) {
        /* Say exactly what is on both sides, so the log is actionable. */
        app_log("PS5 save files of %s:", request->target.ps5_title);
        for (int s = 0; s < tried; ++s) {
            int save_index = ps5_find_save(saves, request->target.ps5_title, order[s]);
            if (save_index < 0)
                continue;
            static Ps5FileList files;
            if (ps5_mount(request->server, save_index, NULL, 0) != 0)
                continue;
            int listed = ps5_list_files(request->server, &files, NULL, 0);
            ps5_unmount(request->server, NULL, 0);
            if (listed != 0)
                continue;
            for (int f = 0; f < files.count; ++f) {
                if (files.items[f].directory)
                    continue;
                app_log("  [%s] %s (%llu bytes)", order[s], files.items[f].name,
                        files.items[f].size);
            }
        }
        static char names[64][96];
        int count = nx_collect_files(names, 64);
        app_log("Switch 2 save files (%d) of %s:", count, request->target.ns2_title);
        for (int i = 0; i < count; ++i) {
            uint8_t head[24] = {0};
            size_t got = 0;
            char hex_text[24 * 3 + 1] = {0};
            char ascii_text[24 + 1] = {0};
            if (nx_read_head(names[i], head, sizeof(head), &got)) {
                for (size_t b = 0; b < got; ++b) {
                    snprintf(hex_text + b * 3, 4, "%02x ", head[b]);
                    ascii_text[b] = (head[b] >= 32 && head[b] < 127) ? (char)head[b] : '.';
                }
            }
            /* Size and entropy decide the next question after a mismatch: is the
             * Switch 2 file plain text (a converter can be written) or opaque
             * too (only the game's own key would help)? */
            uint64_t size = 0;
            nx_file_size(names[i], &size);
            char size_text[32];
            util_format_size(size_text, sizeof(size_text), size);
            bool dsss = false;
            unsigned flags = 0;
            int distinct = 0;
            double entropy = 0.0;
            nx_encrypted_container(names[i], &dsss, &flags, &distinct, &entropy);
            app_log("  %s (%s, entropy %.2f) head[%d]: %s (%s)", names[i], size_text, entropy,
                    (int)got, hex_text, ascii_text);
        }
        set_error(error, error_size,
                  "these two saves have no matching file (add a profile for this game)");
        return -1;
    }
    if (mapping->items[0].marker[0])
        app_log("paired by save class: %s", mapping->items[0].marker);
    else
        app_log("paired by file name (no conversion)");
    return 0;
}

/* ---------------------------------------------------------------- entries */

static int pull_file(const SyncRequest *request, const Ps5SaveList *saves,
                     const FileMap *map, SyncResult *result, char *error, size_t error_size)
{
    int save_index = ps5_find_save(saves, request->target.ps5_title, map->ps5_save);
    if (save_index < 0) {
        if (map->optional) {
            app_log("skip %s: no matching PS5 save", map->ns2_file);
            ++result->files_skipped;
            return 0;
        }
        char message[192];
        const char *missing_format = t("PS5 save %s not found", "找不到 PS5 存档 %s");
        snprintf(message, sizeof(message), missing_format, map->ps5_save);
        set_error(error, error_size, message);
        return -1;
    }

    app_progress(25, map->ps5_file);
    uint8_t *ps5_data = NULL;
    size_t ps5_size = 0;
    if (ps5_fetch(request, save_index, map->ps5_save, map->ps5_file, &ps5_data, &ps5_size,
                  error, error_size) != 0)
        return -1;

    char size_text[32];
    util_format_size(size_text, sizeof(size_text), ps5_size);
    app_log("  PS5 %s: %s", map->ps5_file, size_text);

    /* The platform header comes from the current Switch 2 file, or from a
     * sibling GVAS save when this file does not exist yet. */
    uint8_t *existing = NULL;
    size_t existing_size = 0;
    if (nx_file_exists(map->ns2_file))
        existing = nx_read_file(map->ns2_file, &existing_size);

    GvasReport report;
    memset(&report, 0, sizeof(report));
    uint8_t *output = NULL;
    size_t output_size = 0;
    char gvas_error[GVAS_ERR_LEN] = {0};

    const ProfileConverter converter = resolve_converter(map, ps5_data, ps5_size, existing,
                                                         existing_size);
    app_log("  converter: %s", profile_converter_name(converter));
    int converted = -1;

    if (converter == PROFILE_CONVERTER_JSON) {
        /* The two consoles store different field sets, so the target document is
         * the base and the source's fields are merged in: a plain copy throws the
         * Switch 2 side away. */
        char ps5_head[96] = {0};
        char ns2_head[96] = {0};
        format_head(ps5_data, ps5_size, ps5_head, sizeof(ps5_head));
        if (existing && existing_size > 0)
            format_head(existing, existing_size, ns2_head, sizeof(ns2_head));
        app_log("  PS5 %s [%s]", map->ps5_file, ps5_head);
        app_log("  NS2 %s [%s]", map->ns2_file, ns2_head[0] ? ns2_head : "new file");

        if (!existing || existing_size == 0) {
            if (map->optional) {
                /* An options save that has never been written on this console is
                 * not an error: there is nothing to merge into. */
                app_log("skip %s: not present here", map->ns2_file);
                free(existing);
                free(ps5_data);
                ++result->files_skipped;
                return 0;
            }
            set_error(error, error_size,
                      "this rule merges JSON, but the Switch 2 file does not exist yet");
        } else if (!jsonsave_looks_like_json(ps5_data, ps5_size)) {
            set_error(error, error_size, "this rule merges JSON, but the PS5 file is not JSON");
        } else {
            output = jsonsave_merge(existing, existing_size, ps5_data, ps5_size, &output_size,
                                    gvas_error, sizeof(gvas_error));
            if (!output) {
                set_error(error, error_size, gvas_error);
            } else {
                app_log("  merged JSON fields (%zu -> %zu bytes)", existing_size, output_size);
                converted = 0;
            }
        }
        free(existing);
        existing = NULL;
    } else if (converter == PROFILE_CONVERTER_RAW) {
        char ps5_head[96] = {0};
        format_head(ps5_data, ps5_size, ps5_head, sizeof(ps5_head));
        app_log("  PS5 %s [%s]", map->ps5_file, ps5_head);
        app_log("  byte copy, no conversion");
        double entropy = 0.0;
        if (looks_encrypted(ps5_data, ps5_size, &entropy))
            app_log("  warning: the PS5 file looks encrypted (entropy %.2f); a byte copy will"
                    " probably not be readable by the game", entropy);
        free(existing);
        existing = NULL;
        output = copy_bytes(ps5_data, ps5_size, &output_size, error, error_size);
        if (output)
            converted = 0;
    } else {
        converted = gvas_pull(map, ps5_data, ps5_size, existing, existing_size, &output,
                              &output_size, &report, error, error_size);
        free(existing);
        existing = NULL;
    }
    free(ps5_data);

    if (converted != 0) {
        free(output);
        return -1;
    }

    app_progress(65, map->ns2_file);
    if (nx_write_file(map->ns2_file, output, output_size, error, error_size) != 0) {
        free(output);
        return -1;
    }

    char out_text[32];
    util_format_size(out_text, sizeof(out_text), output_size);
    app_log("  NS2 %s <- %s", map->ns2_file, out_text);
    if (report.custom_versions > 0 && !report.custom_versions_equal)
        app_log("  warning: the two builds disagree on custom versions");
    free(output);
    ++result->files_written;
    return 0;
}

static int push_file(const SyncRequest *request, const Ps5SaveList *saves,
                     const FileMap *map, SyncResult *result, char *error, size_t error_size)
{
    size_t ns2_size = 0;
    uint8_t *ns2_data = nx_read_file(map->ns2_file, &ns2_size);
    if (!ns2_data || ns2_size == 0) {
        free(ns2_data);
        if (map->optional) {
            app_log("skip %s: not present here", map->ns2_file);
            ++result->files_skipped;
            return 0;
        }
        char message[192];
        const char *missing_ns2_format = t("%s is missing in the Switch 2 save",
                                         "Switch 2 存档里缺少 %s");
        snprintf(message, sizeof(message), missing_ns2_format, map->ns2_file);
        set_error(error, error_size, message);
        return -1;
    }

    int save_index = ps5_find_save(saves, request->target.ps5_title, map->ps5_save);
    if (save_index < 0) {
        free(ns2_data);
        char message[192];
        const char *notfound_format = t("PS5 save %s not found", "找不到 PS5 存档 %s");
        snprintf(message, sizeof(message), notfound_format, map->ps5_save);
        set_error(error, error_size, message);
        return -1;
    }

    app_progress(35, map->ps5_file);
    uint8_t *ps5_data = NULL;
    size_t ps5_size = 0;
    if (ps5_fetch(request, save_index, map->ps5_save, map->ps5_file, &ps5_data, &ps5_size,
                  error, error_size) != 0) {
        free(ns2_data);
        return -1;
    }
    backup_ps5_file(request, map->ps5_save, map->ps5_file, ps5_data, ps5_size);

    GvasReport report;
    memset(&report, 0, sizeof(report));
    uint8_t *output = NULL;
    size_t output_size = 0;
    char gvas_error[GVAS_ERR_LEN] = {0};

    const ProfileConverter converter = resolve_converter(map, ns2_data, ns2_size, ps5_data,
                                                         ps5_size);
    app_log("  converter: %s", profile_converter_name(converter));
    int converted = -1;

    if (converter == PROFILE_CONVERTER_JSON) {
        /* Merged into the PS5 document, so its account UID and its own fields
         * survive the transfer. */
        if (!jsonsave_looks_like_json(ps5_data, ps5_size) ||
            !jsonsave_looks_like_json(ns2_data, ns2_size)) {
            set_error(error, error_size, "this rule merges JSON, but one side is not JSON");
        } else {
            output = jsonsave_merge(ps5_data, ps5_size, ns2_data, ns2_size, &output_size,
                                    gvas_error, sizeof(gvas_error));
            if (!output) {
                set_error(error, error_size, gvas_error);
            } else {
                app_log("  merged JSON fields (%zu -> %zu bytes)", ps5_size, output_size);
                converted = 0;
            }
        }
    } else if (converter == PROFILE_CONVERTER_RAW) {
        app_log("  byte copy, no conversion");
        double entropy = 0.0;
        if (looks_encrypted(ns2_data, ns2_size, &entropy))
            app_log("  warning: the Switch 2 file looks encrypted (entropy %.2f); a byte copy"
                    " will probably not be readable by the game", entropy);
        output = copy_bytes(ns2_data, ns2_size, &output_size, error, error_size);
        if (output)
            converted = 0;
    } else {
        if (!map->marker[0]) {
            set_error(error, error_size, "this rule asks for a GVAS splice but sets no marker");
        } else {
            converted = gvas_convert(ns2_data, ns2_size, ps5_data, ps5_size, map->marker,
                                     &output, &output_size, &report, gvas_error,
                                     sizeof(gvas_error));
            if (converted != 0)
                set_error(error, error_size, gvas_error);
        }
    }
    free(ps5_data);
    free(ns2_data);
    if (converted != 0) {
        free(output);
        return -1;
    }

    app_progress(70, map->ps5_file);
    if (ps5_mount(request->server, save_index, error, error_size) != 0) {
        free(output);
        return -1;
    }
    int upload = ps5_upload_file(request->server, map->ps5_file, output, output_size,
                                 error, error_size);
    int unmount = ps5_unmount(request->server, NULL, 0);
    free(output);
    if (upload != 0)
        return -1;
    if (unmount != 0) {
        set_error(error, error_size, "uploaded, but the PS5 refused to unmount");
        return -1;
    }
    app_log("  PS5 %s updated", map->ps5_file);
    ++result->files_written;
    return 0;
}

static bool newest_backup(const char *ns2_title, const char *uid_text, char *out,
                          size_t out_size);

/* Newest first list of the backups of this save, with a readable label. */
int sync_backup_list(const SyncRequest *request, char labels[][96], char dirs[][128], int max)
{
    char uid_text[40];
    nx_uid_text(request->target.uid, uid_text, sizeof(uid_text));

    char with_uid[UTIL_PATH_MAX];
    char without_uid[UTIL_PATH_MAX];
    snprintf(with_uid, sizeof(with_uid), APP_BACKUP_DIR "/%s/%s", request->target.ns2_title,
             uid_text);
    snprintf(without_uid, sizeof(without_uid), APP_BACKUP_DIR "/%s", request->target.ns2_title);

    const char *bases[2] = {with_uid, without_uid};
    static char found[SYNC_MAX_BACKUPS][96];
    static char found_dir[SYNC_MAX_BACKUPS][128];
    int count = 0;

    for (int b = 0; b < 2 && count < max; ++b) {
        static char stamps[64][96];
        int stamp_count = util_list_dir(bases[b], stamps, 64, true);
        for (int i = 0; i < stamp_count && count < max; ++i) {
            if (strchr(stamps[i], '-') == NULL && strlen(stamps[i]) == 32)
                continue;
            snprintf(found[count], sizeof(found[0]), "%s", stamps[i]);
            snprintf(found_dir[count], sizeof(found_dir[0]), "%s/%s", bases[b], stamps[i]);
            ++count;
        }
    }

    /* Newest first: the stamps are YYYYMMDD-HHMMSS. */
    for (int i = 1; i < count; ++i) {
        char key[96];
        char key_dir[128];
        snprintf(key, sizeof(key), "%s", found[i]);
        snprintf(key_dir, sizeof(key_dir), "%s", found_dir[i]);
        int j = i - 1;
        while (j >= 0 && strcmp(found[j], key) < 0) {
            snprintf(found[j + 1], sizeof(found[0]), "%s", found[j]);
            snprintf(found_dir[j + 1], sizeof(found_dir[0]), "%s", found_dir[j]);
            --j;
        }
        snprintf(found[j + 1], sizeof(found[0]), "%s", key);
        snprintf(found_dir[j + 1], sizeof(found_dir[0]), "%s", key_dir);
    }

    for (int i = 0; i < count; ++i) {
        static char files[64][96];
        int file_count = util_list_dir(found_dir[i], files, 64, false);
        uint64_t total = 0;
        int real_files = 0;
        for (int f = 0; f < file_count && f < 64; ++f) {
            if (strcmp(files[f], "manifest.txt") == 0)
                continue;
            char path[UTIL_PATH_MAX];
            snprintf(path, sizeof(path), "%s/%s", found_dir[i], files[f]);
            size_t size = 0;
            uint8_t *data = util_read_file(path, &size);
            if (data) {
                total += size;
                free(data);
                ++real_files;
            }
        }
        char size_text[32];
        util_format_size(size_text, sizeof(size_text), total);
        const char *label_format = t("%s   %d file(s)   %s", "%s   %d 个文件   %s");
        snprintf(labels[i], 96, label_format, found[i], real_files, size_text);
        snprintf(dirs[i], 128, "%s", found_dir[i]);
    }
    return count;
}

int sync_preview_restore(const SyncRequest *request, char *text, size_t text_size,
                         char *error, size_t error_size)
{
    char uid_text[40];
    nx_uid_text(request->target.uid, uid_text, sizeof(uid_text));
    char dir[UTIL_PATH_MAX];
    if (!newest_backup(request->target.ns2_title, uid_text, dir, sizeof(dir)))
        return sync_preview_restore_at(request, NULL, text, text_size, error, error_size);
    return sync_preview_restore_at(request, dir, text, text_size, error, error_size);
}

int sync_restore_backup(const SyncRequest *request, SyncResult *result, char *error,
                        size_t error_size)
{
    char uid_text[40];
    nx_uid_text(request->target.uid, uid_text, sizeof(uid_text));
    char dir[UTIL_PATH_MAX];
    if (!newest_backup(request->target.ns2_title, uid_text, dir, sizeof(dir)))
        return sync_restore_backup_at(request, NULL, result, error, error_size);
    return sync_restore_backup_at(request, dir, result, error, error_size);
}

/* ------------------------------------------------------------------ public */

int sync_preview(const SyncRequest *request, char *text, size_t text_size,
                 char *error, size_t error_size)
{
    text[0] = '\0';

    Ps5SaveList saves;
    if (ps5_list_saves(request->server, &saves, error, error_size) != 0)
        return -1;

    int count = 0;
    char names[192] = {0};
    for (int i = 0; i < saves.count; ++i) {
        if (strcmp(saves.items[i].title_id, request->target.ps5_title) != 0)
            continue;
        if (saves.items[i].backup || saves.items[i].usb)
            continue;
        if (count > 0)
            strncat(names, ", ", sizeof(names) - strlen(names) - 1);
        strncat(names, saves.items[i].save_name, sizeof(names) - strlen(names) - 1);
        ++count;
    }

    bool id_ok = false;
    uint64_t ns2_id = util_parse_title_id(request->target.ns2_title, &id_ok);
    NxSave save;
    char save_error[128] = {0};
    bool has_ns2 = id_ok && nx_find_save(ns2_id, request->target.uid, &save,
                                         save_error, sizeof(save_error)) == 0;

    char ns2_size[32] = "0 B";
    if (has_ns2)
        util_format_size(ns2_size, sizeof(ns2_size), save.size);

    const char *preview_format =
        t("PS5  %s · %d save(s)\n      %s\nNS2  %s · %s\nDirection  %s",
          "PS5  %s · %d 个存档\n      %s\nNS2  %s · %s\n方向  %s");
    snprintf(text, text_size, preview_format, request->target.ps5_title, count,
             names[0] ? names : "-", request->target.ns2_title,
             has_ns2 ? ns2_size : t("no save yet, it will be created",
                                    "还没有存档，将自动创建"),
             request->direction == SyncPull ? t("PS5 -> Switch 2", "PS5 到 Switch 2")
                                            : t("Switch 2 -> PS5", "Switch 2 到 PS5"));

    if (!request->target.profile) {
        size_t used = strlen(text);
        if (used + 260 < text_size)
            snprintf(text + used, text_size - used, "%s",
                     t("\n\nNo built-in profile for this game: files are copied byte for byte "
                       "without conversion, and the game may reject them (that is also how a "
                       "byte copy can reset in-game settings).",
                       "\n\n这个游戏没有内置档案：只能按文件字节原样复制、不做格式转换，"
                       "游戏可能不认（按字节复制也可能把游戏内设置重置）。"));
    }
    return 0;
}

/* ------------------------------------------------------------- restore ---- */

/* Finds the newest backup folder of this save (either layout, with or without
 * the account level that newer versions added). */
static bool newest_backup(const char *ns2_title, const char *uid_text, char *out,
                          size_t out_size)
{
    const char *bases[2];
    char with_uid[UTIL_PATH_MAX];
    char without_uid[UTIL_PATH_MAX];
    snprintf(with_uid, sizeof(with_uid), APP_BACKUP_DIR "/%s/%s", ns2_title, uid_text);
    snprintf(without_uid, sizeof(without_uid), APP_BACKUP_DIR "/%s", ns2_title);
    bases[0] = with_uid;
    bases[1] = without_uid;

    for (int b = 0; b < 2; ++b) {
        static char dirs[64][96];
        int count = util_list_dir(bases[b], dirs, 64, true);
        int best = -1;
        for (int i = 0; i < count && i < 64; ++i) {
            /* Skip the account level of the older layout. */
            if (strchr(dirs[i], '-') == NULL && strlen(dirs[i]) == 32)
                continue;
            if (best < 0 || strcmp(dirs[i], dirs[best]) > 0)
                best = i;
        }
        if (best >= 0) {
            snprintf(out, out_size, "%s/%s", bases[b], dirs[best]);
            return true;
        }
    }
    return false;
}

int sync_preview_restore_at(const SyncRequest *request, const char *dir, char *text,
                            size_t text_size, char *error, size_t error_size)
{
    text[0] = '\0';
    if (!dir || !dir[0]) {
        set_error(error, error_size, "no backup of this save exists yet");
        return -1;
    }

    static char files[64][96];
    int count = util_list_files(dir, files, 64);
    int shown = 0;
    char list[256] = {0};
    for (int i = 0; i < count && i < 64; ++i) {
        if (strcmp(files[i], "manifest.txt") == 0)
            continue;
        if (shown < 3) {
            if (shown > 0)
                strncat(list, ", ", sizeof(list) - strlen(list) - 1);
            strncat(list, files[i], sizeof(list) - strlen(list) - 1);
        }
        ++shown;
    }

    snprintf(text, text_size,
             t("Restore the newest backup into the Switch 2 save?\n\nBackup: %s\n%d file(s): %s\n\n"
               "The current save is replaced by these files. Nothing is sent to the PS5.",
               "用最新的备份覆盖 Switch 2 存档？\n\n备份：%s\n%d 个文件：%s\n\n"
               "当前存档会被这些文件替换，不会动 PS5。"),
             dir, shown, list);
    return 0;
}

int sync_restore_backup_at(const SyncRequest *request, const char *dir, SyncResult *result,
                           char *error, size_t error_size)
{
    memset(result, 0, sizeof(*result));
    if (error && error_size)
        error[0] = '\0';

    if (!dir || !dir[0]) {
        set_error(error, error_size, "no backup of this save exists yet");
        return -1;
    }
    app_log("restoring from %s", dir);

    bool id_ok = false;
    uint64_t ns2_id = util_parse_title_id(request->target.ns2_title, &id_ok);
    if (!id_ok) {
        set_error(error, error_size, "invalid Switch 2 title id");
        return -1;
    }

    NxSave save;
    if (nx_find_save(ns2_id, request->target.uid, &save, error, error_size) != 0)
        return -1;
    if (nx_mount(&save, NX_DEVICE, error, error_size) != 0)
        return -1;

    static char files[64][96];
    int count = util_list_files(dir, files, 64);
    int restored = 0;
    int status = 0;
    for (int i = 0; i < count && i < 64 && status == 0; ++i) {
        if (strcmp(files[i], "manifest.txt") == 0)
            continue;
        char from[UTIL_PATH_MAX];
        snprintf(from, sizeof(from), "%s/%s", dir, files[i]);
        size_t size = 0;
        uint8_t *data = util_read_file(from, &size);
        if (!data) {
            set_error(error, error_size, "cannot read a file from the backup");
            status = -1;
            break;
        }
        if (nx_write_file(files[i], data, size, error, error_size) != 0) {
            status = -1;
        } else {
            char size_text[32];
            util_format_size(size_text, sizeof(size_text), size);
            app_log("  restored %s (%s)", files[i], size_text);
            ++restored;
        }
        free(data);
    }

    char unmount_error[160] = {0};
    if (nx_unmount(NX_DEVICE, status == 0, unmount_error, sizeof(unmount_error)) != 0 &&
        status == 0) {
        set_error(error, error_size, unmount_error);
        status = -1;
    }

    if (status == 0) {
        snprintf(result->summary, sizeof(result->summary),
               t("%d file(s) restored", "%d 个文件已恢复"), restored);
        result->files_written = restored;
        snprintf(result->backup_dir, sizeof(result->backup_dir), "%s", dir);
    }
    return status;
}

/* Size hint for a container that has to be created: the mapped PS5 file is the
 * best guess, so the console does not get a save slot that is far too small. */
static uint64_t estimate_payload(const SyncRequest *request, const Ps5SaveList *saves)
{
    const uint64_t fallback = 24u * 1024u * 1024u;
    if (!request->target.profile || request->target.profile->file_count == 0)
        return fallback;

    const ProfileFile *file = &request->target.profile->files[0];
    /* A rule with placeholders names no single file, so it cannot be measured
     * before the sync runs; the fallback is the safe answer. */
    if (rule_has_placeholder(file))
        return fallback;
    int save_index = ps5_find_save(saves, request->target.ps5_title, file->ps5_save);
    if (save_index < 0)
        return fallback;
    if (ps5_mount(request->server, save_index, NULL, 0) != 0)
        return fallback;

    static Ps5FileList files;
    uint64_t size = 0;
    if (ps5_list_files(request->server, &files, NULL, 0) == 0) {
        for (int i = 0; i < files.count; ++i) {
            if (strcmp(files.items[i].name, file->ps5_file) == 0) {
                size = files.items[i].size;
                break;
            }
        }
    }
    ps5_unmount(request->server, NULL, 0);
    if (size == 0)
        return fallback;
    /* Room for the settings save and file growth. */
    return size * 2 + (2u * 1024u * 1024u);
}

int sync_run(const SyncRequest *request, SyncResult *result, char *error, size_t error_size)
{
    memset(result, 0, sizeof(*result));
    if (error && error_size)
        error[0] = '\0';
    util_timestamp(g_run_stamp, sizeof(g_run_stamp));

    char uid_text[40];
    nx_uid_text(request->target.uid, uid_text, sizeof(uid_text));

    bool id_ok = false;
    uint64_t ns2_id = util_parse_title_id(request->target.ns2_title, &id_ok);
    if (!id_ok) {
        set_error(error, error_size, "invalid Switch 2 title id");
        return -1;
    }

    app_progress(5, request->target.ns2_title);
    Ps5SaveList saves;
    if (ps5_list_saves(request->server, &saves, error, error_size) != 0)
        return -1;
    app_log("PS5 reports %d save(s)", saves.count);

    /* The Switch 2 container: use it, or create it when the game never saved. */
    NxSave save;
    if (nx_find_save(ns2_id, request->target.uid, &save, error, error_size) != 0) {
        char lookup[160];
        snprintf(lookup, sizeof(lookup), "%s", error);
        if (request->direction == SyncPush) {
            set_error(error, error_size,
                      "this account has no Switch 2 save yet, so there is nothing to upload");
            app_log("%s", lookup);
            return -1;
        }
        app_log("%s", lookup);
        app_log("no Switch 2 save yet: creating one");
        uint64_t hint = estimate_payload(request, &saves);
        if (nx_create_save(ns2_id, request->target.uid, hint, &save, error, error_size) != 0) {
            app_log("cannot create the save: %s", error);
            return -1;
        }
        result->save_created = true;
        char size_text[32];
        util_format_size(size_text, sizeof(size_text), save.size);
        app_log("created a %s save container for %s", size_text, request->target.ns2_title);
    } else {
        char size_text[32];
        util_format_size(size_text, sizeof(size_text), save.size);
        app_log("Switch 2 save %s: %s", request->target.ns2_title, size_text);
    }

    if (nx_mount(&save, NX_DEVICE, error, error_size) != 0) {
        app_log("cannot mount the Switch 2 save: %s", error);
        return -1;
    }

    /* Nothing can convert an encrypted save, so stop before writing anything.
     * (RE Engine titles store the Switch 2 save as an encrypted DSSS container
     * while the PS5 one is plain text.) */
    {
        static char probe[64][96];
        int probe_count = nx_collect_files(probe, 64);
        for (int i = 0; i < probe_count; ++i) {
            bool dsss = false;
            unsigned flags = 0;
            int distinct = 0;
            double entropy = 0.0;
            if (!nx_encrypted_container(probe[i], &dsss, &flags, &distinct, &entropy))
                continue;
            /* Only the explicit container marker counts: an ordinary binary save is
             * dense enough to look random, which produced false alarms before. */
            if (dsss && flags != 0) {
                app_log("%s is an encrypted DSSS container (flags=0x%x, entropy=%.2f)",
                        probe[i], flags, entropy);
                set_error(error, error_size,
                          "this game encrypts its Switch 2 save (DSSS flags != 0), so the PS5 "
                          "file cannot be read back by the game - nothing was changed");
                nx_unmount(NX_DEVICE, false, NULL, 0);
                return -1;
            }
        }
    }

    static Mapping mapping;
    if (request->target.profile) {
        if (mapping_from_profile(request, &saves, request->target.profile, &mapping) != 0) {
            set_error(error, error_size,
                      "no file of this profile matched the two saves (check its file rules)");
            nx_unmount(NX_DEVICE, false, NULL, 0);
            return -1;
        }
        app_log("using the profile of %s (%d file(s))",
                profile_name(request->target.profile, false), mapping.count);
    } else if (mapping_detect(request, &saves, &mapping, error, error_size) != 0) {
        nx_unmount(NX_DEVICE, false, NULL, 0);
        return -1;
    }

    /* Full backup of the current Switch 2 save, before anything is touched. */
    if (!result->save_created &&
        backup_ns2_save(request->target.ns2_title, uid_text,
                        request->direction == SyncPull ? "before PS5 -> NS2" : "before NS2 -> PS5",
                        result->backup_dir, sizeof(result->backup_dir),
                        error, error_size) != 0) {
        app_log("backup failed: %s", error);
        nx_unmount(NX_DEVICE, false, NULL, 0);
        return -1;
    }

    int status = 0;
    for (int i = 0; i < mapping.count && status == 0; ++i) {
        const FileMap *map = &mapping.items[i];
        if (map->optional && !request->include_settings)
            continue;
        app_status(map->ns2_file);
        status = request->direction == SyncPull
                     ? pull_file(request, &saves, map, result, error, error_size)
                     : push_file(request, &saves, map, result, error, error_size);
        if (status != 0)
            app_log("failed on %s: %s", map->ns2_file, error);
    }

    char unmount_error[160] = {0};
    bool commit = status == 0 && request->direction == SyncPull;
    if (nx_unmount(NX_DEVICE, commit, unmount_error, sizeof(unmount_error)) != 0 && status == 0) {
        set_error(error, error_size, unmount_error);
        status = -1;
    }

    if (status == 0) {
        app_progress(100, NULL);
        const char *summary_format = t("%d file(s) synced, %d skipped",
                                       "%d 个文件已同步，%d 个跳过");
        snprintf(result->summary, sizeof(result->summary), summary_format,
                 result->files_written, result->files_skipped);
    }
    return status;
}
