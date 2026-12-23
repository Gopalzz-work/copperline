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

bool cp_copy(char *dst, size_t cap, const char *src);
bool cp_append(char *dst, size_t cap, const char *src);
bool cp_path_join(char out[CP_PATH_CAP], const char *base, const char *name);
bool cp_path_dirname(char out[CP_PATH_CAP], const char *path);
bool cp_path_split_parent(char parent[CP_PATH_CAP], char base[CP_NAME_CAP],
                          const char *path);
CpPathNameResult cp_path_basename(char out[CP_NAME_CAP], const char *path);
bool cp_printable(const char *text);
bool cp_utf8_valid(const char *text, size_t len);
bool cp_is_relative_name(const char *name);
bool cp_text_is(const char *value, const char *expected);
void cp_hash_fnv1a_update(uint64_t *hash, const unsigned char *data, size_t len);
void cp_hash_fnv1a_text(uint64_t *hash, const char *text);
bool cp_hash_format(char out[32], uint64_t hash);
bool cp_is_hex(const char *text, size_t min_len, size_t max_len);
bool cp_hex_equals_ci(const char *left, const char *right);
int cp_string_compare(const char *left, const char *right);
void cp_zero_bytes(void *object, size_t size);

#endif
