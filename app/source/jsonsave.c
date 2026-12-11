#include "jsonsave.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Fields that belong to one console's account and must never travel across. */
static bool jsonsave_is_platform_key(const char *key, size_t length)
{
    static const char *const blocked[] = {"UID", "AccountId", "UserId", "Puid"};
    for (size_t i = 0; i < sizeof(blocked) / sizeof(blocked[0]); ++i) {
        if (strlen(blocked[i]) == length && memcmp(blocked[i], key, length) == 0)
            return true;
    }
    return false;
}

typedef struct {
    char *data;
    size_t length;
    size_t capacity;
    bool failed;
} Buffer;

static void buffer_add(Buffer *buffer, const char *text, size_t length)
{
    if (buffer->failed || length == 0)
        return;
    if (buffer->length + length + 1 > buffer->capacity) {
        size_t capacity = buffer->capacity ? buffer->capacity * 2 : 512;
        while (capacity < buffer->length + length + 1)
            capacity *= 2;
        char *grown = realloc(buffer->data, capacity);
        if (!grown) {
            buffer->failed = true;
            return;
        }
        buffer->data = grown;
        buffer->capacity = capacity;
    }
    memcpy(buffer->data + buffer->length, text, length);
    buffer->length += length;
    buffer->data[buffer->length] = '\0';
}

static const char *skip_ws(const char *cursor, const char *end)
{
    while (cursor < end && (*cursor == ' ' || *cursor == '\t' || *cursor == '\n' || *cursor == '\r'))
        ++cursor;
    return cursor;
}

/* Skips a whole value, honouring nested braces/brackets and strings. */
static const char *skip_value(const char *cursor, const char *end)
{
    cursor = skip_ws(cursor, end);
    if (cursor >= end)
        return end;
    if (*cursor == '"') {
        ++cursor;
        while (cursor < end) {
            if (*cursor == '\\' && cursor + 1 < end) {
                cursor += 2;
                continue;
            }
            if (*cursor == '"')
                return cursor + 1;
            ++cursor;
        }
        return end;
    }
    if (*cursor == '{' || *cursor == '[') {
        char open = *cursor;
        char close = open == '{' ? '}' : ']';
        int depth = 0;
        while (cursor < end) {
            if (*cursor == '"') {
                cursor = skip_value(cursor, end);
                continue;
            }
            if (*cursor == open)
                ++depth;
            else if (*cursor == close) {
                --depth;
                if (depth == 0)
                    return cursor + 1;
            }
            ++cursor;
        }
        return end;
    }
    while (cursor < end && *cursor != ',' && *cursor != '}' && *cursor != ']')
        ++cursor;
    return cursor;
}

/* Iterates the members of an object that `cursor` points at.
 * Returns false at the closing brace. */
static bool member_next(const char **cursor, const char *end, const char **key,
                        size_t *key_length, const char **value, const char **value_end)
{
    const char *at = skip_ws(*cursor, end);
    if (at < end && *at == ',')
        at = skip_ws(at + 1, end);
    if (at >= end || *at != '"')
        return false;
    const char *key_start = at + 1;
    const char *key_end = key_start;
    while (key_end < end && *key_end != '"') {
        if (*key_end == '\\' && key_end + 1 < end)
            key_end += 2;
        else
            ++key_end;
    }
    at = skip_ws(key_end + 1, end);
    if (at >= end || *at != ':')
        return false;
    at = skip_ws(at + 1, end);
    const char *stop = skip_value(at, end);
    *key = key_start;
    *key_length = (size_t)(key_end - key_start);
    *value = at;
    *value_end = stop;
    *cursor = stop;
    return true;
}

/* Finds a member of the object at `object`; NULL when absent. */
static const char *find_member(const char *object, const char *end, const char *key,
                               size_t key_length, const char **value_end)
{
    const char *cursor = object + 1; /* skip the opening brace */
    const char *found_key = NULL;
    size_t found_length = 0;
    const char *value = NULL;
    const char *stop = NULL;
    while (member_next(&cursor, end, &found_key, &found_length, &value, &stop)) {
        if (found_length == key_length && memcmp(found_key, key, key_length) == 0) {
            *value_end = stop;
            return value;
        }
    }
    return NULL;
}

static void merge_object(Buffer *out, const char *target, const char *target_end,
                         const char *source, const char *source_end);

static void emit_value(Buffer *out, const char *target, const char *target_end,
                       const char *source, const char *source_end)
{
    target = skip_ws(target, target_end);
    source = skip_ws(source, source_end);
    if (*target == '{' && *source == '{') {
        merge_object(out, target, target_end, source, source_end);
        return;
    }
    /* Scalars and arrays: the source wins, taking its exact text. */
    buffer_add(out, source, (size_t)(source_end - source));
}

static void merge_object(Buffer *out, const char *target, const char *target_end,
                         const char *source, const char *source_end)
{
    buffer_add(out, "{", 1);
    bool first = true;
    const char *cursor = target + 1; /* skip the opening brace */
    const char *key = NULL;
    size_t key_length = 0;
    const char *value = NULL;
    const char *value_end = NULL;

    while (member_next(&cursor, target_end, &key, &key_length, &value, &value_end)) {
        const char *source_value_end = NULL;
        const char *source_value =
            find_member(source, source_end, key, key_length, &source_value_end);

        if (!first)
            buffer_add(out, ",", 1);
        first = false;
        buffer_add(out, "\"", 1);
        buffer_add(out, key, key_length);
        buffer_add(out, "\":", 2);
        if (source_value && !jsonsave_is_platform_key(key, key_length))
            emit_value(out, value, value_end, source_value, source_value_end);
        else
            buffer_add(out, value, (size_t)(value_end - value));
    }

    /* Fields the target does not have yet (progress from the other console). */
    cursor = source + 1;
    while (member_next(&cursor, source_end, &key, &key_length, &value, &value_end)) {
        const char *existing_end = NULL;
        if (find_member(target, target_end, key, key_length, &existing_end))
            continue;
        if (jsonsave_is_platform_key(key, key_length))
            continue;
        if (!first)
            buffer_add(out, ",", 1);
        first = false;
        buffer_add(out, "\"", 1);
        buffer_add(out, key, key_length);
        buffer_add(out, "\":", 2);
        buffer_add(out, value, (size_t)(value_end - value));
    }
    buffer_add(out, "}", 1);
}

bool jsonsave_looks_like_json(const uint8_t *data, size_t size)
{
    if (!data || size == 0)
        return false;
    for (size_t i = 0; i < size && i < 64; ++i) {
        char c = (char)data[i];
        if (c == '{' || c == '[')
            return true;
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n')
            return false;
    }
    return false;
}

uint8_t *jsonsave_merge(const uint8_t *target, size_t target_size,
                        const uint8_t *source, size_t source_size,
                        size_t *out_size, char *error, size_t error_size)
{
    *out_size = 0;
    const char *target_text = (const char *)target;
    const char *target_end = target_text + target_size;
    const char *source_text = (const char *)source;
    const char *source_end = source_text + source_size;

    const char *target_object = skip_ws(target_text, target_end);
    const char *source_object = skip_ws(source_text, source_end);
    if (target_object >= target_end || *target_object != '{' ||
        source_object >= source_end || *source_object != '{') {
        if (error && error_size)
            snprintf(error, error_size, "not a JSON object");
        return NULL;
    }

    Buffer out;
    memset(&out, 0, sizeof(out));
    merge_object(&out, target_object, target_end, source_object, source_end);
    if (out.failed) {
        free(out.data);
        if (error && error_size)
            snprintf(error, error_size, "out of memory");
        return NULL;
    }
    /* Keep the trailing newline the game writes. */
    buffer_add(&out, "\n", 1);
    *out_size = out.length;
    return (uint8_t *)out.data;
}
