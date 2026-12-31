#ifndef COPPERLINE_JSON_SCAN_H
#define COPPERLINE_JSON_SCAN_H

#include <stdbool.h>
#include <stddef.h>

/* Fixed budgets for the schema-neutral JSON scanner. */
enum {
    CP_JSON_SCAN_DEPTH_CAP = 32,
    CP_JSON_SCAN_TOKEN_CAP = 262144,
    CP_JSON_SCAN_BYTE_CAP = 8388608
};

typedef enum {
    CP_JSON_SCAN_OK = 0,
    CP_JSON_SCAN_DONE = 1,
    CP_JSON_SCAN_INVALID = 2,
    CP_JSON_SCAN_INVALID_UTF8 = 3,
    CP_JSON_SCAN_INVALID_SURROGATE = 4,
    CP_JSON_SCAN_LIMIT_DEPTH = 5,
    CP_JSON_SCAN_LIMIT_TOKENS = 6,
    CP_JSON_SCAN_LIMIT_BYTES = 7,
    CP_JSON_SCAN_INVALID_ARGUMENT = 8
} CpJsonScanStatus;

typedef enum {
    CP_JSON_TOKEN_OBJECT_BEGIN = 0,
    CP_JSON_TOKEN_OBJECT_END = 1,
    CP_JSON_TOKEN_ARRAY_BEGIN = 2,
    CP_JSON_TOKEN_ARRAY_END = 3,
    CP_JSON_TOKEN_KEY = 4,
    CP_JSON_TOKEN_STRING = 5,
    CP_JSON_TOKEN_NUMBER = 6,
    CP_JSON_TOKEN_TRUE = 7,
    CP_JSON_TOKEN_FALSE = 8,
    CP_JSON_TOKEN_NULL = 9
} CpJsonTokenKind;

typedef struct {
    size_t max_depth;
    size_t max_tokens;
    size_t max_bytes;
} CpJsonScanLimits;

typedef struct {
    CpJsonTokenKind kind;
    size_t offset;
    size_t length;
    const char *lexeme;
    size_t lexeme_len;
    size_t decoded_len;
    bool truncated;
    bool has_nul;
} CpJsonToken;

typedef struct {
    const char *text;
    size_t len;
    size_t pos;
    size_t tokens;
    size_t depth;
    CpJsonScanLimits limits;
    CpJsonScanStatus fatal;
    unsigned char state;
    unsigned char kinds[CP_JSON_SCAN_DEPTH_CAP];
} CpJsonScanner;

void cp_json_scan_limits_default(CpJsonScanLimits *limits);
CpJsonScanStatus cp_json_scan_init(CpJsonScanner *scanner, const char *text,
                                   size_t len, const CpJsonScanLimits *limits);
CpJsonScanStatus cp_json_scan_next(CpJsonScanner *scanner, CpJsonToken *token,
                                   char *str_out, size_t str_cap);

#endif
