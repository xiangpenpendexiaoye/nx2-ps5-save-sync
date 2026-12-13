#include "pattern.h"

#include <stdio.h>
#include <string.h>

/* A pattern is split once into literal runs and placeholders, then matched with
 * a bounded backtracking walk: every placeholder tries the longest capture first
 * and shortens it until the rest of the pattern fits. The step budget keeps a
 * pathological pattern from spinning on the console. */
#define PATTERN_MAX_TOKENS 24
#define PATTERN_STEPS 20000

typedef struct {
    bool placeholder;
    size_t offset;   /* literal: start inside the pattern */
    size_t length;   /* literal: byte count */
    char name[PATTERN_NAME_MAX];
} Token;

static const char *bind_lookup(const PatternBind *bind, const char *name)
{
    for (int i = 0; i < bind->count; ++i) {
        if (strcmp(bind->names[i], name) == 0)
            return bind->values[i];
    }
    return NULL;
}

/* Binds `name` to value[0..length). False when it is already bound to something
 * else (the caller then tries a different capture) or when the table is full. */
static bool bind_set(PatternBind *bind, const char *name, const char *value, size_t length)
{
    if (length == 0 || length >= PATTERN_VALUE_MAX)
        return false;
    const char *existing = bind_lookup(bind, name);
    if (existing)
        return strlen(existing) == length && memcmp(existing, value, length) == 0;
    if (bind->count >= PATTERN_MAX_BINDS)
        return false;
    snprintf(bind->names[bind->count], PATTERN_NAME_MAX, "%s", name);
    memcpy(bind->values[bind->count], value, length);
    bind->values[bind->count][length] = '\0';
    ++bind->count;
    return true;
}

/* `{name}` or `${name}`: returns the pointer to '{' and the closing brace. */
static const char *placeholder_at(const char *text, const char **close)
{
    const char *open = text;
    if (open[0] == '$' && open[1] == '{')
        ++open;
    if (open[0] != '{')
        return NULL;
    const char *end = strchr(open, '}');
    if (!end || end == open + 1)
        return NULL;
    *close = end;
    return open;
}

static int tokenize(const char *pattern, Token *tokens, int max)
{
    int count = 0;
    const char *literal = NULL;
    const char *cursor = pattern;

    while (*cursor) {
        const char *close = NULL;
        const char *open = placeholder_at(cursor, &close);
        if (!open) {
            if (!literal)
                literal = cursor;
            ++cursor;
            continue;
        }

        size_t name_length = (size_t)(close - open - 1);
        if (name_length >= PATTERN_NAME_MAX)
            return -1;
        if (count + 2 > max)
            return -1;
        if (literal) {
            tokens[count].placeholder = false;
            tokens[count].offset = (size_t)(literal - pattern);
            tokens[count].length = (size_t)(cursor - literal);
            tokens[count].name[0] = '\0';
            ++count;
        }
        tokens[count].placeholder = true;
        tokens[count].offset = 0;
        tokens[count].length = 0;
        memcpy(tokens[count].name, open + 1, name_length);
        tokens[count].name[name_length] = '\0';
        ++count;
        literal = NULL;
        cursor = close + 1;
    }

    if (literal) {
        if (count + 1 > max)
            return -1;
        tokens[count].placeholder = false;
        tokens[count].offset = (size_t)(literal - pattern);
        tokens[count].length = (size_t)(cursor - literal);
        tokens[count].name[0] = '\0';
        ++count;
    }
    return count;
}

/* Bytes the remaining literal tokens still need, so a placeholder never eats
 * text that the pattern needs later. */
static size_t literal_need(const Token *tokens, int from, int count)
{
    size_t need = 0;
    for (int i = from; i < count; ++i) {
        if (!tokens[i].placeholder)
            need += tokens[i].length;
    }
    return need;
}

static bool match_tokens(const char *pattern, const Token *tokens, int count, int index,
                         const char *text, size_t position, size_t text_length,
                         PatternBind *bind, int *steps)
{
    if (index == count)
        return position == text_length;
    if (--*steps <= 0)
        return false;

    const Token *token = &tokens[index];
    if (!token->placeholder) {
        if (position + token->length > text_length)
            return false;
        if (memcmp(pattern + token->offset, text + position, token->length) != 0)
            return false;
        return match_tokens(pattern, tokens, count, index + 1, text, position + token->length,
                            text_length, bind, steps);
    }

    const char *bound = bind_lookup(bind, token->name);
    if (bound) {
        size_t length = strlen(bound);
        if (position + length > text_length || memcmp(bound, text + position, length) != 0)
            return false;
        return match_tokens(pattern, tokens, count, index + 1, text, position + length,
                            text_length, bind, steps);
    }

    size_t need = literal_need(tokens, index + 1, count);
    if (position + need >= text_length)
        return false;
    size_t longest = text_length - position - need;
    for (size_t length = longest; length >= 1; --length) {
        if (!bind_set(bind, token->name, text + position, length))
            continue;
        if (match_tokens(pattern, tokens, count, index + 1, text, position + length,
                         text_length, bind, steps))
            return true;
        --bind->count;
    }
    return false;
}

static bool match_from(const char *pattern, const char *text, size_t start, PatternBind *bind)
{
    Token tokens[PATTERN_MAX_TOKENS];
    int count = tokenize(pattern, tokens, PATTERN_MAX_TOKENS);
    if (count < 0)
        return false;

    int saved = bind->count;
    int steps = PATTERN_STEPS;
    if (count == 0) {
        if (text[start] == '\0')
            return true;
        bind->count = saved;
        return false;
    }
    if (match_tokens(pattern, tokens, count, 0, text, start, strlen(text), bind, &steps))
        return true;
    bind->count = saved;
    return false;
}

bool pattern_has_placeholder(const char *pattern)
{
    if (!pattern)
        return false;
    const char *cursor = pattern;
    while (*cursor) {
        const char *close = NULL;
        const char *open = placeholder_at(cursor, &close);
        if (open)
            return true;
        ++cursor;
    }
    return false;
}

bool pattern_match(const char *pattern, const char *text, PatternBind *bind)
{
    if (!pattern || !text)
        return false;
    return match_from(pattern, text, 0, bind);
}

bool pattern_match_contains(const char *pattern, const char *text, PatternBind *bind)
{
    if (!pattern || !text)
        return false;
    size_t length = strlen(text);
    for (size_t start = 0; start <= length; ++start) {
        if (match_from(pattern, text, start, bind))
            return true;
    }
    return false;
}

int pattern_expand(const char *pattern, const PatternBind *bind, char *out, size_t out_size)
{
    if (!pattern || !out || out_size == 0)
        return -1;
    size_t used = 0;
    const char *cursor = pattern;

    while (*cursor) {
        const char *close = NULL;
        const char *open = placeholder_at(cursor, &close);
        if (!open) {
            if (used + 1 >= out_size)
                return -1;
            out[used++] = *cursor++;
            continue;
        }
        char name[PATTERN_NAME_MAX];
        size_t name_length = (size_t)(close - open - 1);
        if (name_length == 0 || name_length >= PATTERN_NAME_MAX)
            return -1;
        memcpy(name, open + 1, name_length);
        name[name_length] = '\0';
        const char *value = bind_lookup(bind, name);
        if (!value)
            return -1;
        size_t value_length = strlen(value);
        if (used + value_length >= out_size)
            return -1;
        memcpy(out + used, value, value_length);
        used += value_length;
        cursor = close + 1;
    }

    out[used] = '\0';
    return 0;
}
