#ifndef COPPERLINE_TEXT_H
#define COPPERLINE_TEXT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "cp_limits.h"

typedef enum {
    CP_PATH_NAME_OK = 0,
    CP_PATH_NAME_INVALID = 1,
    CP_PATH_NAME_LIMIT = 2
} CpPathNameResult;

typedef enum {
    CP_TEXT_NAME = 0,
    CP_TEXT_FIELD = 1
} CpTextRule;

enum { CP_JSON_CHAR_CAP = 13 };

bool cp_copy(char *dst, size_t cap, const char *src);
bool cp_append(char *dst, size_t cap, const char *src);
bool cp_path_join(char out[CP_PATH_CAP], const char *base, const char *name);
bool cp_path_dirname(char out[CP_PATH_CAP], const char *path);
bool cp_path_split_parent(char parent[CP_PATH_CAP], char base[CP_NAME_CAP],
                          const char *path);
CpPathNameResult cp_path_basename(char out[CP_NAME_CAP], const char *path);
/* Nonempty printable ASCII without a double quote. */
bool cp_printable(const char *text);
/* Decode the UTF-8 character at the start of the text. Return its number of
 * bytes, or 0 for text that is not valid UTF-8. */
size_t cp_utf8_next(const char *text, size_t left, uint32_t *code);
bool cp_utf8_valid(const char *text, size_t len);
/* True for terminated valid UTF-8 below cap bytes without control characters.
 * CP_TEXT_FIELD also permits a tab, a line feed and a carriage return. */
bool cp_text_clean(const char *text, size_t cap, CpTextRule rule);
/* Nonempty clean text below CP_PATH_CAP bytes. */
bool cp_text_is_name(const char *text);
/* A name without a double quote. */
bool cp_text_is_path(const char *text);
/* Write the next character of a JSON string and return the bytes that it used,
 * or 0 at the end. Control characters, characters without a visible mark and
 * bidirectional controls become \u escapes, because a person reads the report.
 * A byte that is not valid UTF-8 becomes \ufffd. */
size_t cp_json_char(const char *text, size_t left, char out[CP_JSON_CHAR_CAP]);
bool cp_is_relative_name(const char *name);
bool cp_text_is(const char *value, const char *expected);
/* The start of an FNV-1a hash. */
#define CP_HASH_START 14695981039346656037ULL
void cp_hash_fnv1a_update(uint64_t *hash, const unsigned char *data, size_t len);
void cp_hash_fnv1a_text(uint64_t *hash, const char *text);
/* Add the hash of one part to a sum that has no order. The plain sum is not good:
 * two small changes of an FNV hash can cancel each other. */
void cp_hash_add(uint64_t *sum, uint64_t hash);
bool cp_hash_format(char out[32], uint64_t hash);
bool cp_is_hex(const char *text, size_t min_len, size_t max_len);
bool cp_hex_equals_ci(const char *left, const char *right);
int cp_string_compare(const char *left, const char *right);
/* Compare digit groups as numbers, so that A2 is before A10. The result is 0
 * only for equal texts. */
int cp_natural_compare(const char *left, const char *right);
/* A physical pin number: printable ASCII without a space, a quotation mark, a
 * comma or a square bracket. KiCad uses these characters for pin lists. */
bool cp_text_is_pin_number(const char *text);
void cp_zero_bytes(void *object, size_t size);
/* The two areas must have at least size bytes, and they must not overlap. */
void cp_copy_bytes(void *restrict to, const void *restrict from, size_t size);

#endif
