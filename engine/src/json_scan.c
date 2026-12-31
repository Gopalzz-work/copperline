#include "json_scan.h"
#include "text.h"

enum {
    SCAN_STATE_VALUE = 0,
    SCAN_STATE_ARRAY_FIRST = 1,
    SCAN_STATE_OBJECT_FIRST = 2,
    SCAN_STATE_OBJECT_KEY = 3,
    SCAN_STATE_COLON = 4,
    SCAN_STATE_COMMA_OR_END = 5,
    SCAN_STATE_DONE = 6
};

enum {
    SCAN_KIND_OBJECT = 1,
    SCAN_KIND_ARRAY = 2
};

static bool scan_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

static CpJsonScanStatus scan_fail(CpJsonScanner *scanner,
                                  CpJsonScanStatus status)
{
    if (scanner == NULL) {
        return CP_JSON_SCAN_INVALID_ARGUMENT;
    }
    if (scanner->fatal == CP_JSON_SCAN_OK) {
        scanner->fatal = status;
    }
    return scanner->fatal;
}

static void scan_zero_token(CpJsonToken *token)
{
    token->kind = CP_JSON_TOKEN_OBJECT_BEGIN;
    token->offset = 0U;
    token->length = 0U;
    token->lexeme = NULL;
    token->lexeme_len = 0U;
    token->decoded_len = 0U;
    token->truncated = false;
    token->has_nul = false;
}

static void scan_token_base(CpJsonToken *token, CpJsonTokenKind kind, // NOLINT(bugprone-easily-swappable-parameters)
                            size_t start, size_t end)
{
    scan_zero_token(token);
    token->kind = kind;
    token->offset = start;
    token->length = end - start;
}

static CpJsonScanStatus scan_reserve_token(CpJsonScanner *scanner)
{
    if (scanner->tokens >= scanner->limits.max_tokens) {
        return scan_fail(scanner, CP_JSON_SCAN_LIMIT_TOKENS);
    }
    scanner->tokens++;
    return CP_JSON_SCAN_OK;
}

static void scan_skip_ws(CpJsonScanner *scanner)
{
    for (size_t i = scanner->pos; i < scanner->len; ++i) {
        char c = scanner->text[i];
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
            scanner->pos = i;
            return;
        }
    }
    scanner->pos = scanner->len;
}

static void scan_after_value(CpJsonScanner *scanner)
{
    if (scanner->depth == 0U) {
        scanner->state = (unsigned char)SCAN_STATE_DONE;
    } else {
        scanner->state = (unsigned char)SCAN_STATE_COMMA_OR_END;
    }
}

static bool scan_hex_digit(char c, uint32_t *digit)
{
    if (c >= '0' && c <= '9') {
        *digit = (uint32_t)(c - '0');
        return true;
    }
    if (c >= 'a' && c <= 'f') {
        *digit = (uint32_t)(c - 'a') + 10U;
        return true;
    }
    if (c >= 'A' && c <= 'F') {
        *digit = (uint32_t)(c - 'A') + 10U;
        return true;
    }
    *digit = 0U;
    return false;
}

static CpJsonScanStatus scan_read_hex4(CpJsonScanner *scanner, uint32_t *value)
{
    if (scanner->len - scanner->pos < 4U) {
        return scan_fail(scanner, CP_JSON_SCAN_INVALID);
    }
    uint32_t result = 0U;
    for (size_t i = 0U; i < 4U; ++i) {
        uint32_t digit = 0U;
        if (!scan_hex_digit(scanner->text[scanner->pos + i], &digit)) {
            return scan_fail(scanner, CP_JSON_SCAN_INVALID);
        }
        result = (result << 4U) | digit;
    }
    scanner->pos += 4U;
    *value = result;
    return CP_JSON_SCAN_OK;
}

static size_t scan_utf8_encode(uint32_t code, unsigned char bytes[4])
{
    if (code <= 0x7FU) {
        bytes[0] = (unsigned char)code;
        return 1U;
    }
    if (code <= 0x7FFU) {
        bytes[0] = (unsigned char)(0xC0U | (code >> 6U));
        bytes[1] = (unsigned char)(0x80U | (code & 0x3FU));
        return 2U;
    }
    if (code <= 0xFFFFU) {
        bytes[0] = (unsigned char)(0xE0U | (code >> 12U));
        bytes[1] = (unsigned char)(0x80U | ((code >> 6U) & 0x3FU));
        bytes[2] = (unsigned char)(0x80U | (code & 0x3FU));
        return 3U;
    }
    bytes[0] = (unsigned char)(0xF0U | (code >> 18U));
    bytes[1] = (unsigned char)(0x80U | ((code >> 12U) & 0x3FU));
    bytes[2] = (unsigned char)(0x80U | ((code >> 6U) & 0x3FU));
    bytes[3] = (unsigned char)(0x80U | (code & 0x3FU));
    return 4U;
}

typedef struct {
    char *out;
    size_t cap;
    size_t used;
    size_t decoded_len;
    bool has_nul;
} ScanStringOut;

static void scan_string_byte(ScanStringOut *state, unsigned char value)
{
    if (state->out != NULL && state->cap > 0U
        && state->used < state->cap - 1U) {
        state->out[state->used] = (char)value;
        state->used = state->used + 1U;
    }
    if (value == 0U) {
        state->has_nul = true;
    }
    state->decoded_len = state->decoded_len + 1U;
}

static CpJsonScanStatus scan_string_unicode(CpJsonScanner *scanner,
                                            ScanStringOut *state)
{
    uint32_t high = 0U;
    CpJsonScanStatus status = scan_read_hex4(scanner, &high);
    if (status != CP_JSON_SCAN_OK) {
        return status;
    }
    uint32_t code = high;
    if (high >= 0xD800U && high <= 0xDBFFU) {
        if (scanner->len - scanner->pos < 2U
            || scanner->text[scanner->pos] != '\\'
            || scanner->text[scanner->pos + 1U] != 'u') {
            return scan_fail(scanner, CP_JSON_SCAN_INVALID_SURROGATE);
        }
        scanner->pos += 2U;
        uint32_t low = 0U;
        status = scan_read_hex4(scanner, &low);
        if (status != CP_JSON_SCAN_OK) {
            return status;
        }
        if (low < 0xDC00U || low > 0xDFFFU) {
            return scan_fail(scanner, CP_JSON_SCAN_INVALID_SURROGATE);
        }
        code = 0x10000U + ((high - 0xD800U) << 10U) + (low - 0xDC00U);
    } else if (high >= 0xDC00U && high <= 0xDFFFU) {
        return scan_fail(scanner, CP_JSON_SCAN_INVALID_SURROGATE);
    }
    unsigned char bytes[4] = {0};
    size_t count = scan_utf8_encode(code, bytes);
    for (size_t i = 0U; i < count; ++i) {
        scan_string_byte(state, bytes[i]);
    }
    return CP_JSON_SCAN_OK;
}

static CpJsonScanStatus scan_string_escape(CpJsonScanner *scanner,
                                           ScanStringOut *state)
{
    if (scanner->pos >= scanner->len) {
        return scan_fail(scanner, CP_JSON_SCAN_INVALID);
    }
    char e = scanner->text[scanner->pos++];
    if (e == 'u') {
        return scan_string_unicode(scanner, state);
    }
    unsigned char value = 0U;
    bool simple = true;
    switch (e) {
    case '"': value = (unsigned char)'"'; break;
    case '\\': value = (unsigned char)'\\'; break;
    case '/': value = (unsigned char)'/'; break;
    case 'b': value = 0x08U; break;
    case 'f': value = 0x0CU; break;
    case 'n': value = 0x0AU; break;
    case 'r': value = 0x0DU; break;
    case 't': value = 0x09U; break;
    default: simple = false; break;
    }
    if (!simple) {
        return scan_fail(scanner, CP_JSON_SCAN_INVALID);
    }
    scan_string_byte(state, value);
    return CP_JSON_SCAN_OK;
}

static CpJsonScanStatus scan_string_step(CpJsonScanner *scanner,
                                         ScanStringOut *state,
                                         unsigned char c, bool *closed)
{
    if (c == (unsigned char)'"') {
        *closed = true;
        return CP_JSON_SCAN_OK;
    }
    if (c < 0x20U) {
        return scan_fail(scanner, CP_JSON_SCAN_INVALID);
    }
    if (c != (unsigned char)'\\') {
        scan_string_byte(state, c);
        return CP_JSON_SCAN_OK;
    }
    return scan_string_escape(scanner, state);
}

static CpJsonScanStatus scan_string_content(CpJsonScanner *scanner,
                                            ScanStringOut *state)
{
    bool closed = false;
    for (size_t step = 0U; step < scanner->len && !closed; ++step) {
        if (scanner->pos >= scanner->len) {
            break;
        }
        unsigned char c = (unsigned char)scanner->text[scanner->pos];
        scanner->pos++;
        CpJsonScanStatus status = scan_string_step(scanner, state, c, &closed);
        if (status != CP_JSON_SCAN_OK) {
            return status;
        }
    }
    if (!closed) {
        return scan_fail(scanner, CP_JSON_SCAN_INVALID);
    }
    return CP_JSON_SCAN_OK;
}

static CpJsonScanStatus scan_string_token(CpJsonScanner *scanner,
                                          CpJsonToken *token,
                                          CpJsonTokenKind kind, char *out,
                                          size_t cap)
{
    size_t start = scanner->pos;
    if (scanner->pos >= scanner->len
        || scanner->text[scanner->pos] != '"') {
        return scan_fail(scanner, CP_JSON_SCAN_INVALID);
    }
    CpJsonScanStatus status = scan_reserve_token(scanner);
    if (status != CP_JSON_SCAN_OK) {
        return status;
    }
    if (out != NULL && cap > 0U) {
        out[0] = '\0';
    }
    scanner->pos++;
    size_t raw_start = scanner->pos;
    ScanStringOut state = {out, cap, 0U, 0U, false};
    status = scan_string_content(scanner, &state);
    if (status != CP_JSON_SCAN_OK) {
        return status;
    }
    size_t raw_end = scanner->pos - 1U;
    if (!cp_utf8_valid(scanner->text + raw_start, raw_end - raw_start)) {
        return scan_fail(scanner, CP_JSON_SCAN_INVALID_UTF8);
    }
    if (out != NULL && cap > 0U) {
        out[state.used] = '\0';
    }
    scan_token_base(token, kind, start, scanner->pos);
    token->decoded_len = state.decoded_len;
    token->truncated = (bool)(out == NULL || cap == 0U
                              || state.decoded_len >= cap);
    token->has_nul = state.has_nul;
    if (kind == CP_JSON_TOKEN_KEY) {
        scanner->state = (unsigned char)SCAN_STATE_COLON;
    } else {
        scan_after_value(scanner);
    }
    return CP_JSON_SCAN_OK;
}

static CpJsonScanStatus scan_number_syntax(CpJsonScanner *scanner)
{
    if (scanner->pos < scanner->len && scanner->text[scanner->pos] == '-') {
        scanner->pos++;
    }
    if (scanner->pos >= scanner->len) {
        return scan_fail(scanner, CP_JSON_SCAN_INVALID);
    }
    char first = scanner->text[scanner->pos];
    if (first == '0') {
        scanner->pos++;
        if (scanner->pos < scanner->len
            && scan_digit(scanner->text[scanner->pos])) {
            return scan_fail(scanner, CP_JSON_SCAN_INVALID);
        }
    } else if (first >= '1' && first <= '9') {
        while (scanner->pos < scanner->len
               && scan_digit(scanner->text[scanner->pos])) {
            scanner->pos++;
        }
    } else {
        return scan_fail(scanner, CP_JSON_SCAN_INVALID);
    }
    if (scanner->pos < scanner->len
        && scanner->text[scanner->pos] == '.') {
        scanner->pos++;
        if (scanner->pos >= scanner->len
            || !scan_digit(scanner->text[scanner->pos])) {
            return scan_fail(scanner, CP_JSON_SCAN_INVALID);
        }
        while (scanner->pos < scanner->len
               && scan_digit(scanner->text[scanner->pos])) {
            scanner->pos++;
        }
    }
    if (scanner->pos < scanner->len
        && (scanner->text[scanner->pos] == 'e'
            || scanner->text[scanner->pos] == 'E')) {
        scanner->pos++;
        if (scanner->pos < scanner->len
            && (scanner->text[scanner->pos] == '+'
                || scanner->text[scanner->pos] == '-')) {
            scanner->pos++;
        }
        if (scanner->pos >= scanner->len
            || !scan_digit(scanner->text[scanner->pos])) {
            return scan_fail(scanner, CP_JSON_SCAN_INVALID);
        }
        while (scanner->pos < scanner->len
               && scan_digit(scanner->text[scanner->pos])) {
            scanner->pos++;
        }
    }
    return CP_JSON_SCAN_OK;
}

static CpJsonScanStatus scan_number_token(CpJsonScanner *scanner,
                                          CpJsonToken *token)
{
    CpJsonScanStatus status = scan_reserve_token(scanner);
    if (status != CP_JSON_SCAN_OK) {
        return status;
    }
    size_t start = scanner->pos;
    status = scan_number_syntax(scanner);
    if (status != CP_JSON_SCAN_OK) {
        return status;
    }
    scan_token_base(token, CP_JSON_TOKEN_NUMBER, start, scanner->pos);
    token->lexeme = scanner->text + start;
    token->lexeme_len = scanner->pos - start;
    scan_after_value(scanner);
    return CP_JSON_SCAN_OK;
}

static bool scan_match_literal(const CpJsonScanner *scanner,
                               const char *literal, size_t length)
{
    if (scanner->len - scanner->pos < length) {
        return false;
    }
    for (size_t i = 0U; i < length; ++i) {
        if (scanner->text[scanner->pos + i] != literal[i]) {
            return false;
        }
    }
    return true;
}

static CpJsonScanStatus scan_literal_token(CpJsonScanner *scanner,
                                           CpJsonToken *token,
                                           const char *literal, size_t length, // NOLINT(bugprone-easily-swappable-parameters)
                                           CpJsonTokenKind kind)
{
    if (!scan_match_literal(scanner, literal, length)) {
        return scan_fail(scanner, CP_JSON_SCAN_INVALID);
    }
    CpJsonScanStatus status = scan_reserve_token(scanner);
    if (status != CP_JSON_SCAN_OK) {
        return status;
    }
    size_t start = scanner->pos;
    scanner->pos += length;
    scan_token_base(token, kind, start, scanner->pos);
    scan_after_value(scanner);
    return CP_JSON_SCAN_OK;
}

static CpJsonScanStatus scan_push_container(CpJsonScanner *scanner,
                                            unsigned char kind)
{
    if (scanner->depth >= scanner->limits.max_depth
        || scanner->depth >= CP_JSON_SCAN_DEPTH_CAP) {
        return scan_fail(scanner, CP_JSON_SCAN_LIMIT_DEPTH);
    }
    scanner->kinds[scanner->depth] = kind;
    scanner->depth++;
    return CP_JSON_SCAN_OK;
}

static CpJsonScanStatus scan_begin_container(CpJsonScanner *scanner,
                                             CpJsonToken *token,
                                             unsigned char kind)
{
    CpJsonScanStatus status = scan_reserve_token(scanner);
    if (status != CP_JSON_SCAN_OK) {
        return status;
    }
    size_t start = scanner->pos;
    scanner->pos++;
    status = scan_push_container(scanner, kind);
    if (status != CP_JSON_SCAN_OK) {
        return status;
    }
    if (kind == (unsigned char)SCAN_KIND_OBJECT) {
        scan_token_base(token, CP_JSON_TOKEN_OBJECT_BEGIN, start,
                        scanner->pos);
        scanner->state = (unsigned char)SCAN_STATE_OBJECT_FIRST;
    } else {
        scan_token_base(token, CP_JSON_TOKEN_ARRAY_BEGIN, start,
                        scanner->pos);
        scanner->state = (unsigned char)SCAN_STATE_ARRAY_FIRST;
    }
    return CP_JSON_SCAN_OK;
}

static CpJsonScanStatus scan_close_container(CpJsonScanner *scanner,
                                             CpJsonToken *token,
                                             unsigned char kind)
{
    if (scanner->depth == 0U
        || scanner->kinds[scanner->depth - 1U] != kind) {
        return scan_fail(scanner, CP_JSON_SCAN_INVALID);
    }
    CpJsonScanStatus status = scan_reserve_token(scanner);
    if (status != CP_JSON_SCAN_OK) {
        return status;
    }
    size_t start = scanner->pos;
    scanner->pos++;
    scanner->depth--;
    if (kind == (unsigned char)SCAN_KIND_OBJECT) {
        scan_token_base(token, CP_JSON_TOKEN_OBJECT_END, start,
                        scanner->pos);
    } else {
        scan_token_base(token, CP_JSON_TOKEN_ARRAY_END, start,
                        scanner->pos);
    }
    scan_after_value(scanner);
    return CP_JSON_SCAN_OK;
}

static CpJsonScanStatus scan_value_token(CpJsonScanner *scanner,
                                         CpJsonToken *token, char *out,
                                         size_t cap)
{
    if (scanner->pos >= scanner->len) {
        return scan_fail(scanner, CP_JSON_SCAN_INVALID);
    }
    char c = scanner->text[scanner->pos];
    if (c == '{') {
        return scan_begin_container(scanner, token,
                                    (unsigned char)SCAN_KIND_OBJECT);
    }
    if (c == '[') {
        return scan_begin_container(scanner, token,
                                    (unsigned char)SCAN_KIND_ARRAY);
    }
    if (c == '"') {
        return scan_string_token(scanner, token, CP_JSON_TOKEN_STRING, out,
                                 cap);
    }
    if (c == '-' || scan_digit(c)) {
        return scan_number_token(scanner, token);
    }
    if (c == 't') {
        return scan_literal_token(scanner, token, "true", 4U,
                                  CP_JSON_TOKEN_TRUE);
    }
    if (c == 'f') {
        return scan_literal_token(scanner, token, "false", 5U,
                                  CP_JSON_TOKEN_FALSE);
    }
    if (c == 'n') {
        return scan_literal_token(scanner, token, "null", 4U,
                                  CP_JSON_TOKEN_NULL);
    }
    return scan_fail(scanner, CP_JSON_SCAN_INVALID);
}

static CpJsonScanStatus scan_key_token(CpJsonScanner *scanner,
                                       CpJsonToken *token, char *out,
                                       size_t cap)
{
    if (scanner->pos >= scanner->len
        || scanner->text[scanner->pos] != '"') {
        return scan_fail(scanner, CP_JSON_SCAN_INVALID);
    }
    return scan_string_token(scanner, token, CP_JSON_TOKEN_KEY, out, cap);
}

static CpJsonScanStatus scan_comma_or_end(CpJsonScanner *scanner,
                                          CpJsonToken *token, bool *retry)
{
    if (scanner->depth == 0U || scanner->pos >= scanner->len) {
        return scan_fail(scanner, CP_JSON_SCAN_INVALID);
    }
    unsigned char kind = scanner->kinds[scanner->depth - 1U];
    char c = scanner->text[scanner->pos];
    if (c == ',') {
        scanner->pos++;
        scanner->state = kind == (unsigned char)SCAN_KIND_OBJECT
            ? (unsigned char)SCAN_STATE_OBJECT_KEY
            : (unsigned char)SCAN_STATE_VALUE;
        *retry = true;
        return CP_JSON_SCAN_OK;
    }
    if (kind == (unsigned char)SCAN_KIND_OBJECT && c == '}') {
        return scan_close_container(scanner, token, kind);
    }
    if (kind == (unsigned char)SCAN_KIND_ARRAY && c == ']') {
        return scan_close_container(scanner, token, kind);
    }
    return scan_fail(scanner, CP_JSON_SCAN_INVALID);
}

static CpJsonScanStatus scan_one_token(CpJsonScanner *scanner,
                                       CpJsonToken *token, char *out,
                                       size_t cap, bool *retry)
{
    *retry = false;
    if (scanner->state == (unsigned char)SCAN_STATE_DONE) {
        if (scanner->pos == scanner->len) {
            return CP_JSON_SCAN_DONE;
        }
        return scan_fail(scanner, CP_JSON_SCAN_INVALID);
    }
    if (scanner->pos >= scanner->len) {
        return scan_fail(scanner, CP_JSON_SCAN_INVALID);
    }
    char c = scanner->text[scanner->pos];
    switch ((int)scanner->state) {
    case SCAN_STATE_VALUE:
        return scan_value_token(scanner, token, out, cap);
    case SCAN_STATE_ARRAY_FIRST:
        if (c == ']') {
            return scan_close_container(scanner, token,
                                        (unsigned char)SCAN_KIND_ARRAY);
        }
        return scan_value_token(scanner, token, out, cap);
    case SCAN_STATE_OBJECT_FIRST:
        if (c == '}') {
            return scan_close_container(scanner, token,
                                        (unsigned char)SCAN_KIND_OBJECT);
        }
        return scan_key_token(scanner, token, out, cap);
    case SCAN_STATE_OBJECT_KEY:
        return scan_key_token(scanner, token, out, cap);
    case SCAN_STATE_COLON:
        if (c != ':') {
            return scan_fail(scanner, CP_JSON_SCAN_INVALID);
        }
        scanner->pos++;
        scanner->state = (unsigned char)SCAN_STATE_VALUE;
        *retry = true;
        return CP_JSON_SCAN_OK;
    case SCAN_STATE_COMMA_OR_END:
        return scan_comma_or_end(scanner, token, retry);
    default:
        return scan_fail(scanner, CP_JSON_SCAN_INVALID);
    }
}

void cp_json_scan_limits_default(CpJsonScanLimits *limits)
{
    if (limits == NULL) {
        return;
    }
    limits->max_depth = CP_JSON_SCAN_DEPTH_CAP;
    limits->max_tokens = CP_JSON_SCAN_TOKEN_CAP;
    limits->max_bytes = CP_JSON_SCAN_BYTE_CAP;
}

CpJsonScanStatus cp_json_scan_init(CpJsonScanner *scanner, const char *text,
                                   size_t len, const CpJsonScanLimits *limits)
{
    if (scanner == NULL || text == NULL) {
        return CP_JSON_SCAN_INVALID_ARGUMENT;
    }
    CpJsonScanLimits resolved;
    cp_json_scan_limits_default(&resolved);
    if (limits != NULL) {
        resolved = *limits;
    }
    if (resolved.max_depth > CP_JSON_SCAN_DEPTH_CAP) {
        return CP_JSON_SCAN_INVALID_ARGUMENT;
    }
    scanner->text = text;
    scanner->len = len;
    scanner->pos = 0U;
    scanner->tokens = 0U;
    scanner->depth = 0U;
    scanner->limits = resolved;
    scanner->fatal = CP_JSON_SCAN_OK;
    scanner->state = (unsigned char)SCAN_STATE_VALUE;
    for (size_t i = 0U; i < CP_JSON_SCAN_DEPTH_CAP; ++i) {
        scanner->kinds[i] = 0U;
    }
    if (len > resolved.max_bytes) {
        return scan_fail(scanner, CP_JSON_SCAN_LIMIT_BYTES);
    }
    return CP_JSON_SCAN_OK;
}

CpJsonScanStatus cp_json_scan_next(CpJsonScanner *scanner, CpJsonToken *token,
                                   char *str_out, size_t str_cap)
{
    if (scanner == NULL || token == NULL) {
        return CP_JSON_SCAN_INVALID_ARGUMENT;
    }
    scan_zero_token(token);
    if (scanner->fatal != CP_JSON_SCAN_OK) {
        return scanner->fatal;
    }
    for (unsigned step = 0U; step < 4U; ++step) {
        scan_skip_ws(scanner);
        bool retry = false;
        CpJsonScanStatus status = scan_one_token(scanner, token, str_out,
                                                 str_cap, &retry);
        if (!retry) {
            return status;
        }
    }
    return scan_fail(scanner, CP_JSON_SCAN_INVALID);
}
