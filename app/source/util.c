#include "util.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

void util_mkdir_p(const char *path)
{
    char buffer[UTIL_PATH_MAX];
    size_t length = strlen(path);
    if (length == 0 || length >= sizeof(buffer))
        return;

    memcpy(buffer, path, length + 1);
    for (size_t i = 1; i <= length; ++i) {
        if (buffer[i] != '/' && buffer[i] != '\0')
            continue;
        char saved = buffer[i];
        buffer[i] = '\0';
        /* "sdmc:" style device prefixes must keep their colon. */
        if (buffer[i - 1] != ':')
            mkdir(buffer, 0777);
        buffer[i] = saved;
    }
}

uint8_t *util_read_file(const char *path, size_t *size)
{
    *size = 0;
    FILE *file = fopen(path, "rb");
    if (!file)
        return NULL;

    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return NULL;
    }
    long end = ftell(file);
    if (end < 0) {
        fclose(file);
        return NULL;
    }
    rewind(file);

    uint8_t *data = malloc((size_t)end + 1);
    if (!data) {
        fclose(file);
        return NULL;
    }
    size_t read = end > 0 ? fread(data, 1, (size_t)end, file) : 0;
    fclose(file);
    data[read] = 0;
    *size = read;
    return data;
}

int util_write_file(const char *path, const void *data, size_t size)
{
    char temporary[UTIL_PATH_MAX];
    int written = snprintf(temporary, sizeof(temporary), "%s.tmp", path);
    if (written <= 0 || (size_t)written >= sizeof(temporary))
        return -1;

    FILE *file = fopen(temporary, "wb");
    if (!file)
        return -1;
    if (size > 0 && fwrite(data, 1, size, file) != size) {
        fclose(file);
        remove(temporary);
        return -1;
    }
    if (fclose(file) != 0) {
        remove(temporary);
        return -1;
    }
    remove(path);
    if (rename(temporary, path) != 0) {
        remove(temporary);
        return -1;
    }
    return 0;
}

int util_copy_file(const char *from, const char *to)
{
    FILE *in = fopen(from, "rb");
    if (!in)
        return -1;
    FILE *out = fopen(to, "wb");
    if (!out) {
        fclose(in);
        return -1;
    }

    static uint8_t buffer[65536];
    int result = 0;
    for (;;) {
        size_t got = fread(buffer, 1, sizeof(buffer), in);
        if (got == 0)
            break;
        if (fwrite(buffer, 1, got, out) != got) {
            result = -1;
            break;
        }
    }
    if (ferror(in))
        result = -1;
    fclose(in);
    if (fclose(out) != 0)
        result = -1;
    if (result != 0)
        remove(to);
    return result;
}

void util_format_size(char *out, size_t out_size, uint64_t bytes)
{
    if (bytes < 1024) {
        snprintf(out, out_size, "%llu B", (unsigned long long)bytes);
        return;
    }
    double value = (double)bytes;
    const char *unit = "KiB";
    if (value >= 1024.0 * 1024.0) {
        value /= 1024.0 * 1024.0;
        unit = value >= 1024.0 ? "GiB" : "MiB";
        if (value >= 1024.0)
            value /= 1024.0;
    } else {
        value /= 1024.0;
    }
    snprintf(out, out_size, "%.1f %s", value, unit);
}

bool util_has_prefix(const char *text, const char *prefix)
{
    size_t length = strlen(prefix);
    return strncmp(text, prefix, length) == 0;
}

bool util_has_suffix(const char *text, const char *suffix)
{
    size_t text_length = strlen(text);
    size_t suffix_length = strlen(suffix);
    if (suffix_length > text_length)
        return false;
    return strcmp(text + text_length - suffix_length, suffix) == 0;
}

bool util_contains(const char *haystack, const char *needle)
{
    return haystack && needle && strstr(haystack, needle) != NULL;
}

void util_dirname(const char *path, char *out, size_t out_size)
{
    const char *slash = strrchr(path, '/');
    if (!slash) {
        snprintf(out, out_size, ".");
        return;
    }
    size_t length = (size_t)(slash - path);
    if (length >= out_size)
        length = out_size - 1;
    memcpy(out, path, length);
    out[length] = '\0';
}

void util_url_encode(const char *in, char *out, size_t out_size)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t used = 0;
    for (const unsigned char *p = (const unsigned char *)in; *p; ++p) {
        bool plain = isalnum(*p) || *p == '-' || *p == '_' || *p == '.' || *p == '~';
        size_t need = plain ? 1 : 3;
        if (used + need + 1 >= out_size)
            break;
        if (plain) {
            out[used++] = (char)*p;
        } else {
            out[used++] = '%';
            out[used++] = hex[*p >> 4];
            out[used++] = hex[*p & 15];
        }
    }
    out[used] = '\0';
}

uint64_t util_parse_title_id(const char *text, bool *ok)
{
    uint64_t value = 0;
    bool good = text && strlen(text) == 16;
    for (int i = 0; good && i < 16; ++i) {
        char c = text[i];
        int digit;
        if (c >= '0' && c <= '9')
            digit = c - '0';
        else if (c >= 'a' && c <= 'f')
            digit = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F')
            digit = c - 'A' + 10;
        else {
            good = false;
            break;
        }
        value = (value << 4) | (uint64_t)digit;
    }
    if (ok)
        *ok = good;
    return good ? value : 0;
}

void util_timestamp(char *out, size_t out_size)
{
    time_t now = time(NULL);
    struct tm parts;
    if (localtime_r(&now, &parts) == NULL) {
        snprintf(out, out_size, "unknown-time");
        return;
    }
    strftime(out, out_size, "%Y%m%d-%H%M%S", &parts);
}
int util_list_dir(const char *path, char names[][96], int max, bool dirs_only)
{
    DIR *directory = opendir(path);
    if (!directory)
        return 0;

    int count = 0;
    struct dirent *entry;
    while ((entry = readdir(directory)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
            continue;
        if (dirs_only && entry->d_type != DT_DIR)
            continue;
        if (count < max) {
            size_t length = strlen(entry->d_name);
            if (length > 95)
                length = 95;
            memcpy(names[count], entry->d_name, length);
            names[count][length] = '\0';
        }
        ++count;
    }
    closedir(directory);
    return count;
}

const char *util_basename(const char *path)
{
    if (!path)
        return "";
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

/* Walks `root` and collects every regular file as a path relative to it, keeping
 * the folder layout ("SystemData/data.save"), the way a save may nest its files. */
static void list_files_walk(const char *root, const char *prefix, char names[][96], int *count,
                            int max, int depth)
{
    char directory_path[UTIL_PATH_MAX];
    if (prefix[0])
        snprintf(directory_path, sizeof(directory_path), "%s/%s", root, prefix);
    else
        snprintf(directory_path, sizeof(directory_path), "%s", root);

    DIR *directory = opendir(directory_path);
    if (!directory)
        return;
    struct dirent *entry;
    while (*count < max && (entry = readdir(directory)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
            continue;
        char relative[UTIL_PATH_MAX];
        if (prefix[0])
            snprintf(relative, sizeof(relative), "%s/%s", prefix, entry->d_name);
        else
            snprintf(relative, sizeof(relative), "%s", entry->d_name);
        size_t root_length = strlen(root);
        size_t relative_length = strlen(relative);
        char full[UTIL_PATH_MAX];
        if (root_length + relative_length + 2 > sizeof(full))
            continue;
        memcpy(full, root, root_length);
        full[root_length] = '/';
        memcpy(full + root_length + 1, relative, relative_length + 1);
        struct stat info;
        if (stat(full, &info) != 0)
            continue;
        if (S_ISDIR(info.st_mode)) {
            if (depth > 1)
                list_files_walk(root, relative, names, count, max, depth - 1);
            continue;
        }
        if (!S_ISREG(info.st_mode))
            continue;
        /* Too long for the table: skip it instead of storing a truncated path
         * that would name the wrong file. */
        size_t length = strlen(relative);
        if (length >= 96)
            continue;
        memcpy(names[*count], relative, length + 1);
        ++*count;
    }
    closedir(directory);
}

int util_list_files(const char *root, char names[][96], int max)
{
    int count = 0;
    list_files_walk(root, "", names, &count, max, 4);
    return count;
}