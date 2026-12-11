/* A very small JSON reader.
 *
 * Garlic SaveMgr answers with flat, well-formed JSON such as
 *   {"saves":[{"title_id":"PPSA13198","save_name":"...","type":"ps5"}]}
 * so the app needs a scanner, not a DOM: every value is returned as a slice of
 * the original text, which keeps the code (and the heap) tiny.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

/* Skips whitespace; returns false at end of input. */
bool json_skip_ws(const char **cursor, const char *end);

/* Skips one complete value (string, number, object, array, literal). */
bool json_skip_value(const char **cursor, const char *end);

/* Given a pointer to the opening '{' of an object, returns the pointer to the
 * value of `key` and stores its extent in *value_end. NULL when absent.
 * Only keys of that object are matched, never keys of nested objects. */
const char *json_object_value(const char *object, const char *end, const char *key,
                              const char **value_end);

/* Same, but decodes a string value into out (escapes handled). */
bool json_object_string(const char *object, const char *end, const char *key,
                        char *out, size_t out_size);

/* Same, but parses a number (or a bool, as 0/1). */
bool json_object_int(const char *object, const char *end, const char *key, long long *out);
bool json_object_bool(const char *object, const char *end, const char *key, bool *out);

/* Iterates the elements of an array. `array` points at '['.
 * Each call returns the start of the next element and its end, or NULL. */
const char *json_array_next(const char **cursor, const char *end, const char **element_end);

/* Finds the array value of `key` inside an object; returns pointer to '['. */
const char *json_object_array(const char *object, const char *end, const char *key);

/* Returns a pointer to the opening '{' of a whole document, or NULL. */
const char *json_document_object(const char *text, size_t length);
