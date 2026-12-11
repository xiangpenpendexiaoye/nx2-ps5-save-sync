#include "gvas.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void set_error(char *error, size_t error_size, const char *text)
{
    if (error && error_size)
        snprintf(error, error_size, "%s", text);
}

bool gvas_is_save(const uint8_t *data, size_t size)
{
    return data && size >= 4 && memcmp(data, "GVAS", 4) == 0;
}

bool gvas_find_marker(const uint8_t *data, size_t size, const char *marker, size_t *offset)
{
    size_t length = marker ? strlen(marker) : 0;
    if (!data || length == 0 || size < length)
        return false;
    for (size_t i = 0; i + length <= size; ++i) {
        if (data[i] == (uint8_t)marker[0] && memcmp(data + i, marker, length) == 0) {
            *offset = i;
            return true;
        }
    }
    return false;
}

bool gvas_detect_marker(const uint8_t *data, size_t size, char *out, size_t out_size)
{
    static const char prefix[] = "/Script/";
    const size_t prefix_length = sizeof(prefix) - 1;
    if (!data || !out || out_size < prefix_length + 2 || !gvas_is_save(data, size))
        return false;

    size_t limit = out_size - 1 < 95 ? out_size - 1 : 95;
    for (size_t i = 4; i + prefix_length < size; ++i) {
        if (memcmp(data + i, prefix, prefix_length) != 0)
            continue;

        size_t length = 0;
        while (length < limit && i + length < size && data[i + length])
            ++length;
        if (length < prefix_length || i + length >= size || data[i + length] != 0)
            continue;

        int32_t stored_length = 0;
        memcpy(&stored_length, data + i - 4, 4);
        if (stored_length != (int32_t)(length + 1))
            continue;

        memcpy(out, data + i, length);
        out[length] = '\0';
        return true;
    }
    return false;
}

/* Parses the custom-version list so the caller can prove both saves were
 * written by the same game build (the sets must match, the order may differ). */typedef struct {
    size_t count;
    uint8_t *entries; /* count * 20 bytes: 16-byte GUID + int32 version */
} VersionSet;

static bool parse_versions(const uint8_t *data, size_t size, size_t marker,
                           VersionSet *out, char *error, size_t error_size)
{
    out->count = 0;
    out->entries = NULL;

    /* 4 magic + 4 save version + 4 UE4 version, then FEngineVersion
     * (2+2+2+4 bytes) and the branch FString. */
    if (size < 0x14 || !gvas_is_save(data, size))
        return false;
    size_t offset = 0x0C + 10;
    if (offset + 4 > size)
        return false;

    int32_t branch_length;
    memcpy(&branch_length, data + offset, 4);
    offset += 4;
    if (branch_length < 0) {
        size_t bytes = (size_t)(-branch_length) * 2;
        if (offset + bytes > size)
            return false;
        offset += bytes;
    } else if (branch_length > 0) {
        if (offset + (size_t)branch_length > size)
            return false;
        offset += (size_t)branch_length;
    }

    if (offset + 8 > size)
        return false;
    int32_t format, count;
    memcpy(&format, data + offset, 4);
    memcpy(&count, data + offset + 4, 4);
    offset += 8;
    if (format < 1 || format > 3 || count < 0 || count > 8192)
        return false;

    size_t bytes = (size_t)count * 20;
    if (offset + bytes > size)
        return false;
    /* The list ends right before the class-name length prefix. */
    if (offset + bytes != marker - 4) {
        set_error(error, error_size, "custom-version list does not reach the class name");
        return false;
    }

    out->count = (size_t)count;
    out->entries = malloc(bytes ? bytes : 1);
    if (!out->entries)
        return false;
    memcpy(out->entries, data + offset, bytes);
    return true;
}

static bool versions_equal(const VersionSet *a, const VersionSet *b)
{
    if (a->count != b->count)
        return false;
    for (size_t i = 0; i < a->count; ++i) {
        const uint8_t *entry = a->entries + i * 20;
        bool found = false;
        for (size_t j = 0; j < b->count && !found; ++j)
            found = memcmp(entry, b->entries + j * 20, 20) == 0;
        if (!found)
            return false;
    }
    return true;
}

int gvas_header_copy(const uint8_t *data, size_t size, const char *marker,
                     uint8_t **out, size_t *out_size, char *error, size_t error_size)
{
    size_t position;
    if (!gvas_is_save(data, size)) {
        set_error(error, error_size, "not an Unreal GVAS save");
        return -1;
    }
    if (!gvas_find_marker(data, size, marker, &position) || position < 4) {
        set_error(error, error_size, "save-game class name not found");
        return -1;
    }
    size_t header = position - 4;
    uint8_t *copy = malloc(header ? header : 1);
    if (!copy) {
        set_error(error, error_size, "out of memory");
        return -1;
    }
    memcpy(copy, data, header);
    *out = copy;
    *out_size = header;
    return 0;
}

int gvas_convert(const uint8_t *source, size_t source_size,
                 const uint8_t *target, size_t target_size,
                 const char *marker, uint8_t **out, size_t *out_size,
                 GvasReport *report, char *error, size_t error_size)
{
    *out = NULL;
    *out_size = 0;
    if (report)
        memset(report, 0, sizeof(*report));

    if (!gvas_is_save(source, source_size)) {
        set_error(error, error_size, "source is not an Unreal GVAS save");
        return -1;
    }
    if (!gvas_is_save(target, target_size)) {
        set_error(error, error_size, "target is not an Unreal GVAS save");
        return -1;
    }

    size_t source_marker, target_marker;
    if (!gvas_find_marker(source, source_size, marker, &source_marker)) {
        set_error(error, error_size, "marker not found in source save");
        return -1;
    }
    if (!gvas_find_marker(target, target_size, marker, &target_marker)) {
        set_error(error, error_size, "marker not found in target save");
        return -1;
    }
    if (source_marker < 4 || target_marker < 4) {
        set_error(error, error_size, "marker at an impossible offset");
        return -1;
    }

    size_t payload = source_size - source_marker;
    size_t total = target_marker + payload;
    uint8_t *output = malloc(total ? total : 1);
    if (!output) {
        set_error(error, error_size, "out of memory");
        return -1;
    }
    memcpy(output, target, target_marker);
    memcpy(output + target_marker, source + source_marker, payload);

    if (report) {
        report->source_marker = source_marker;
        report->target_marker = target_marker;
        report->source_size = source_size;
        report->target_size = target_size;
        report->output_size = total;
        report->custom_versions = -1;
        report->custom_versions_equal = false;

        VersionSet source_versions = {0}, target_versions = {0};
        char ignored[GVAS_ERR_LEN] = {0};
        bool have_source = parse_versions(source, source_size, source_marker,
                                          &source_versions, ignored, sizeof(ignored));
        bool have_target = parse_versions(target, target_size, target_marker,
                                          &target_versions, ignored, sizeof(ignored));
        if (have_source && have_target) {
            report->custom_versions = (int)source_versions.count;
            report->custom_versions_equal = versions_equal(&source_versions, &target_versions);
        }
        free(source_versions.entries);
        free(target_versions.entries);
    }

    *out = output;
    *out_size = total;
    return 0;
}
