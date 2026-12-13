/* Small helpers shared by every module: paths, files, formatting. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define UTIL_PATH_MAX 1024

/* Creates every missing component of `path` (POSIX mkdir, ignores EEXIST). */
void util_mkdir_p(const char *path);

/* Reads a whole file into a malloc'd buffer. NULL on error, *size is 0 then. */
uint8_t *util_read_file(const char *path, size_t *size);

/* Writes `data` to `path` through a temporary file in the same directory, so a
 * failure never leaves a truncated save behind. */
int util_write_file(const char *path, const void *data, size_t size);

/* Copy through a 64 KiB buffer; returns 0 on success. */
int util_copy_file(const char *from, const char *to);

void util_format_size(char *out, size_t out_size, uint64_t bytes);

bool util_has_prefix(const char *text, const char *prefix);
bool util_has_suffix(const char *text, const char *suffix);
bool util_contains(const char *haystack, const char *needle);

/* Copies the directory part of `path` (without trailing slash) into `out`. */
void util_dirname(const char *path, char *out, size_t out_size);

/* Percent-encodes everything except unreserved characters, for query strings. */
void util_url_encode(const char *in, char *out, size_t out_size);

/* Parses 16 hex digits ("0400341027e14000") into a title id. */
uint64_t util_parse_title_id(const char *text, bool *ok);

/* Locale-independent timestamp used for backup folder names. */
void util_timestamp(char *out, size_t out_size);

/* Lists the names directly under `path` (no recursion, no sorting). Copies at
 * most `max` names of up to 95 characters into `names` and returns how many
 * entries were found. With dirs_only, files are skipped. */
int util_list_dir(const char *path, char names[][96], int max, bool dirs_only);

/* Every regular file under `root`, as a path relative to it, so a save that keeps
 * its files in folders ("SystemData/data.save") can be listed, backed up and
 * restored without flattening anything. Depth limit 4, `max` names. */
int util_list_files(const char *root, char names[][96], int max);

/* The part of `path` after its last '/', or `path` itself. Never NULL. */
const char *util_basename(const char *path);
