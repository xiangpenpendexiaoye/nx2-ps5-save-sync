#include "json.h"

#include <stdlib.h>
#include <string.h>

static bool is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

bool json_skip_ws(const char **cursor, const char *end)
{
    const char *p = *cursor;
    while (p < end && is_space(*p))
        ++p;
    *cursor = p;
    return p < end;
}

static bool skip_string(const char **cursor, const char *end)
{
    const char *p = *cursor;
    if (p >= end || *p != '"')
        return false;
    ++p;
    while (p < end) {
        if (*p == '\\') {
            p += 2;
            continue;
        }
        if (*p == '"') {
            *cursor = p + 1;
            return true;
        }
        ++p;
    }
    return false;
}

/* Container-aware skip: handles strings, nesting and both bracket types. */
static bool skip_container(const char **cursor, const char *end)
{
    const char *p = *cursor;
    if (p >= end || (*p != '{' && *p != '['))
        return false;

    int depth = 0;
    while (p < end) {
        char c = *p;
        if (c == '"') {
            if (!skip_string(&p, end))
                return false;
            continue;
        }
        if (c == '{' || c == '[') {
            ++depth;
            ++p;
            continue;
        }
        if (c == '}' || c == ']') {
            --depth;
            ++p;
            if (depth == 0) {
                *cursor = p;
                return true;
            }
            continue;
        }
        ++p;
    }
    return false;
}

bool json_skip_value(const char **cursor, const char *end)
{
    if (!json_skip_ws(cursor, end))
        return false;
    const char *p = *cursor;

    if (*p == '{' || *p == '[')
        return skip_container(cursor, end);
    if (*p == '"')
        return skip_string(cursor, end);

    const char *start = p;
    while (p < end && *p != ',' && *p != '}' && *p != ']' && !is_space(*p))
        ++p;
    *cursor = p;
    return p > start;
}

/* Unified skip used by the public iterator. */
static bool skip_any(const char **cursor, const char *end)
{
    if (!json_skip_ws(cursor, end))
        return false;
    if (**cursor == '{' || **cursor == '[')
        return skip_container(cursor, end);
    return json_skip_value(cursor, end);
}

static bool decode_string(const char *p, const char *end, char *out, size_t out_size)
{
    if (p >= end || *p != '"')
        return false;
    ++p;
    size_t used = 0;
    while (p < end && *p != '"') {
        unsigned char c = (unsigned char)*p;
        if (c == '\\' && p + 1 < end) {
            ++p;
            char escape = *p++;
            char decoded = escape;
            switch (escape) {
            case 'n': decoded = '\n'; break;
            case 't': decoded = '\t'; break;
            case 'r': decoded = '\r'; break;
            case 'b': decoded = '\b'; break;
            case 'f': decoded = '\f'; break;
            case 'u': {
                unsigned value = 0;
                for (int i = 0; i < 4 && p < end; ++i, ++p) {
                    char digit = *p;
                    value <<= 4;
                    if (digit >= '0' && digit <= '9')
                        value |= (unsigned)(digit - '0');
                    else if (digit >= 'a' && digit <= 'f')
                        value |= (unsigned)(digit - 'a' + 10);
                    else if (digit >= 'A' && digit <= 'F')
                        value |= (unsigned)(digit - 'A' + 10);
                }
                if (used + 4 < out_size) {
                    if (value < 0x80) {
                        out[used++] = (char)value;
                    } else if (value < 0x800) {
                        out[used++] = (char)(0xC0 | (value >> 6));
                        out[used++] = (char)(0x80 | (value & 0x3F));
                    } else {
                        out[used++] = (char)(0xE0 | (value >> 12));
                        out[used++] = (char)(0x80 | ((value >> 6) & 0x3F));
                        out[used++] = (char)(0x80 | (value & 0x3F));
                    }
                }
                continue;
            }
            default: break;
            }
            if (used + 1 < out_size)
                out[used++] = decoded;
            continue;
        }
        if (used + 1 < out_size)
            out[used++] = (char)c;
        ++p;
    }
    out[used < out_size ? used : out_size - 1] = '\0';
    return true;
}

const char *json_object_value(const char *object, const char *end, const char *key,
                              const char **value_end)
{
    if (!object || object >= end || *object != '{')
        return NULL;

    const char *p = object + 1;
    for (;;) {
        if (!json_skip_ws(&p, end))
            return NULL;
        if (*p == '}') {
            ++p;
            return NULL;
        }
        if (*p == ',') {
            ++p;
            continue;
        }
        if (*p != '"')
            return NULL;

        char name[128];
        const char *after_key = p;
        if (!skip_string(&after_key, end))
            return NULL;
        decode_string(p, after_key, name, sizeof(name));
        p = after_key;

        if (!json_skip_ws(&p, end) || *p != ':')
            return NULL;
        ++p;
        if (!json_skip_ws(&p, end))
            return NULL;

        const char *element_end = p;
        if (!skip_any(&element_end, end))
            return NULL;

        if (strcmp(name, key) == 0) {
            if (value_end)
                *value_end = element_end;
            return p;
        }
        p = element_end;
    }
}

bool json_object_string(const char *object, const char *end, const char *key,
                        char *out, size_t out_size)
{
    const char *value_end = NULL;
    const char *value = json_object_value(object, end, key, &value_end);
    if (!value || value >= value_end || *value != '"')
        return false;
    return decode_string(value, value_end, out, out_size);
}

bool json_object_int(const char *object, const char *end, const char *key, long long *out)
{
    const char *value_end = NULL;
    const char *value = json_object_value(object, end, key, &value_end);
    if (!value || value >= value_end)
        return false;
    char buffer[32];
    size_t length = (size_t)(value_end - value);
    if (length >= sizeof(buffer))
        return false;
    memcpy(buffer, value, length);
    buffer[length] = '\0';
    if (strcmp(buffer, "true") == 0) {
        *out = 1;
        return true;
    }
    if (strcmp(buffer, "false") == 0) {
        *out = 0;
        return true;
    }
    char *parse_end = NULL;
    long long parsed = strtoll(buffer, &parse_end, 10);
    if (parse_end == buffer)
        return false;
    *out = parsed;
    return true;
}

bool json_object_bool(const char *object, const char *end, const char *key, bool *out)
{
    long long value = 0;
    if (!json_object_int(object, end, key, &value))
        return false;
    *out = value != 0;
    return true;
}

const char *json_object_array(const char *object, const char *end, const char *key)
{
    const char *value_end = NULL;
    const char *value = json_object_value(object, end, key, &value_end);
    if (!value || value >= value_end || *value != '[')
        return NULL;
    return value;
}

/* Walks an array element by element: the cursor starts at '[' and is advanced
 * past each value, so a caller never has to know the container syntax. */
const char *json_array_next(const char **cursor, const char *end, const char **element_end)
{
    const char *p = *cursor;
    if (!json_skip_ws(&p, end))
        return NULL;

    if (*p == '[') {
        ++p;
    } else if (*p == ',') {
        ++p;
    } else if (*p == ']') {
        return NULL;
    } else {
        return NULL;
    }

    if (!json_skip_ws(&p, end))
        return NULL;
    if (*p == ']') {
        *cursor = p;
        return NULL;
    }

    const char *start = p;
    if (!skip_any(&p, end))
        return NULL;
    if (element_end)
        *element_end = p;
    *cursor = p;
    return start;
}

/* Exposed for modules that receive a whole document and only need a value. */
const char *json_document_object(const char *text, size_t length)
{
    const char *p = text;
    const char *end = text + length;
    if (!json_skip_ws(&p, end) || *p != '{')
        return NULL;
    return p;
}
