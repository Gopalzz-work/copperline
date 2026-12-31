#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/json_scan.h"

typedef struct {
    int failures;
} TestState;

static void check_cond(TestState *state, int condition, const char *label)
{
    if (condition == 0) {
        state->failures++;
        if (fputs("FAIL ", stderr) == EOF || fputs(label, stderr) == EOF
            || fputc('\n', stderr) == EOF) {
            state->failures++;
        }
    }
}

static CpJsonScanStatus scan_init(CpJsonScanner *scanner, const char *text,
                                  const CpJsonScanLimits *limits)
{
    return cp_json_scan_init(scanner, text, strlen(text), limits);
}

static CpJsonScanStatus scan_next(CpJsonScanner *scanner, CpJsonToken *token,
                                  char *out, size_t cap)
{
    return cp_json_scan_next(scanner, token, out, cap);
}

static void test_scalar_tokens(TestState *state)
{
    const char *text = "{\"a\":1,\"b\":\"x\",\"c\":true,\"d\":false,"
                       "\"e\":null}";
    CpJsonScanner scanner;
    CpJsonToken token;
    char out[32] = {0};
    check_cond(state, scan_init(&scanner, text, NULL) == CP_JSON_SCAN_OK ? 1 : 0,
               "scanner init accepts default limits");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_OBJECT_BEGIN
               && token.offset == 0U && token.length == 1U ? 1 : 0,
               "object begin token");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_KEY
               && strcmp(out, "a") == 0 && token.decoded_len == 1U ? 1 : 0,
               "key a token");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_NUMBER
               && token.lexeme != NULL && token.lexeme_len == 1U
               && token.lexeme[0] == '1' ? 1 : 0,
               "number lexeme 1");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_KEY
               && strcmp(out, "b") == 0 ? 1 : 0, "key b token");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_STRING
               && strcmp(out, "x") == 0 ? 1 : 0, "string x token");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_KEY
               && strcmp(out, "c") == 0 ? 1 : 0, "key c token");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_TRUE ? 1 : 0,
               "true token");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_KEY
               && strcmp(out, "d") == 0 ? 1 : 0, "key d token");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_FALSE ? 1 : 0,
               "false token");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_KEY
               && strcmp(out, "e") == 0 ? 1 : 0, "key e token");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_NULL ? 1 : 0,
               "null token");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK
               && token.kind == CP_JSON_TOKEN_OBJECT_END ? 1 : 0,
               "scalar object end token");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_DONE ? 1 : 0, "scalar object done");
}

static void test_array_container(TestState *state)
{
    const char *text = "{\"f\":[1,2]}";
    CpJsonScanner scanner;
    CpJsonToken token;
    char out[32] = {0};
    check_cond(state, scan_init(&scanner, text, NULL) == CP_JSON_SCAN_OK ? 1 : 0,
               "array container init");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK
               && token.kind == CP_JSON_TOKEN_OBJECT_BEGIN ? 1 : 0,
               "array container object begin");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_KEY
               && strcmp(out, "f") == 0 ? 1 : 0, "array container key");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK
               && token.kind == CP_JSON_TOKEN_ARRAY_BEGIN ? 1 : 0,
               "array begin token");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_NUMBER
               && token.lexeme[0] == '1' ? 1 : 0,
               "array first number");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_NUMBER
               && token.lexeme[0] == '2' ? 1 : 0,
               "array second number");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_ARRAY_END ? 1 : 0,
               "array end token");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK
               && token.kind == CP_JSON_TOKEN_OBJECT_END ? 1 : 0,
               "array container object end");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_DONE ? 1 : 0, "array container done");
}

static void test_empty_containers_and_whitespace(TestState *state)
{
    const char *text = " \t\r\n{ \"a\" : [ ] , \"b\" : { } } \n";
    CpJsonScanner scanner;
    CpJsonToken token;
    char out[8] = {0};
    check_cond(state, scan_init(&scanner, text, NULL) == CP_JSON_SCAN_OK ? 1 : 0,
               "empty containers init");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_OBJECT_BEGIN ? 1 : 0,
               "empty containers object begin");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_KEY
               && strcmp(out, "a") == 0 ? 1 : 0,
               "empty containers key a");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_ARRAY_BEGIN ? 1 : 0,
               "empty containers array begin");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_ARRAY_END ? 1 : 0,
               "empty containers array end");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_KEY
               && strcmp(out, "b") == 0 ? 1 : 0,
               "empty containers key b");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_OBJECT_BEGIN ? 1 : 0,
               "empty containers nested object begin");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_OBJECT_END ? 1 : 0,
               "empty containers nested object end");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_OBJECT_END ? 1 : 0,
               "empty containers outer object end");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_DONE ? 1 : 0,
               "empty containers done");
}

static void test_string_escaping_and_unicode(TestState *state)
{
    const char *text =
        "\"\\uD83D\\uDE00\\u00e9\\b\\f\\n\\r\\t\\\\\\/\\\"\\u0041\"";
    CpJsonScanner scanner;
    CpJsonToken token;
    char out[64] = {0};
    static const unsigned char expected[] = {
        0xF0U, 0x9FU, 0x98U, 0x80U, 0xC3U, 0xA9U, 0x08U, 0x0CU,
        0x0AU, 0x0DU, 0x09U, 0x5CU, 0x2FU, 0x22U, 0x41U
    };
    check_cond(state, scan_init(&scanner, text, NULL) == CP_JSON_SCAN_OK ? 1 : 0,
               "unicode init");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_STRING
               && token.decoded_len == sizeof expected
               && !token.truncated && !token.has_nul
               && memcmp(out, expected, sizeof expected) == 0
               && out[sizeof expected] == '\0' ? 1 : 0,
               "surrogate pair and escapes decode");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_DONE ? 1 : 0,
               "unicode done");
}

static void test_raw_utf8_and_embedded_nul(TestState *state)
{
    const char *text = "\"caf\xC3\xA9\"";
    CpJsonScanner scanner;
    CpJsonToken token;
    char out[16] = {0};
    check_cond(state, scan_init(&scanner, text, NULL) == CP_JSON_SCAN_OK
               && scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_STRING
               && strcmp(out, "caf\xC3\xA9") == 0
               && token.decoded_len == 5U ? 1 : 0,
               "raw utf8 string passes");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_DONE ? 1 : 0, "raw utf8 done");
    const char *nul_text = "\"a\\u0000b\"";
    check_cond(state, scan_init(&scanner, nul_text, NULL) == CP_JSON_SCAN_OK
               ? 1 : 0, "embedded nul init");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK && token.decoded_len == 3U
               && token.has_nul && !token.truncated
               && out[0] == 'a' && out[1] == '\0' && out[2] == 'b'
               && out[3] == '\0' ? 1 : 0,
               "embedded nul is reported and kept in length");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_DONE ? 1 : 0, "embedded nul done");
}

static CpJsonScanStatus scan_until_error(CpJsonScanner *scanner)
{
    CpJsonToken token;
    char out[32] = {0};
    for (size_t step = 0U; step < 64U; ++step) {
        CpJsonScanStatus status = scan_next(scanner, &token, out, sizeof out);
        if (status != CP_JSON_SCAN_OK) {
            return status;
        }
    }
    return CP_JSON_SCAN_OK;
}

static void expect_scan_error(TestState *state, const char *text,
                              CpJsonScanStatus expected, const char *label)
{
    CpJsonScanner scanner;
    CpJsonScanStatus status = scan_init(&scanner, text, NULL);
    if (status == CP_JSON_SCAN_OK) {
        status = scan_until_error(&scanner);
    }
    check_cond(state, status == expected ? 1 : 0, label);
}

static void test_unicode_errors(TestState *state)
{
    expect_scan_error(state, "\"\\uD800\"", CP_JSON_SCAN_INVALID_SURROGATE,
                      "lone high surrogate rejected");
    expect_scan_error(state, "\"\\uDC00\"", CP_JSON_SCAN_INVALID_SURROGATE,
                      "lone low surrogate rejected");
    expect_scan_error(state, "\"\\uD800\\u0041\"", CP_JSON_SCAN_INVALID_SURROGATE,
                      "high surrogate followed by non-low rejected");
    expect_scan_error(state, "\"\\uD800\\uD800\"", CP_JSON_SCAN_INVALID_SURROGATE,
                      "two high surrogates rejected");
    expect_scan_error(state, "\"\\uDE00\\uD83D\"", CP_JSON_SCAN_INVALID_SURROGATE,
                      "reversed surrogate pair rejected");
    expect_scan_error(state, "\"\\uZZZZ\"", CP_JSON_SCAN_INVALID,
                      "bad hex escape rejected");
    expect_scan_error(state, "\"\\u123\"", CP_JSON_SCAN_INVALID,
                      "short unicode escape rejected");
    expect_scan_error(state, "\"\\x\"", CP_JSON_SCAN_INVALID,
                      "unknown escape rejected");
    expect_scan_error(state, "\"a\nb\"", CP_JSON_SCAN_INVALID,
                      "unescaped control rejected");
    expect_scan_error(state, "\"\xFF\"", CP_JSON_SCAN_INVALID_UTF8,
                      "invalid utf8 rejected");
    expect_scan_error(state, "\"\xC0\xAF\"", CP_JSON_SCAN_INVALID_UTF8,
                      "overlong utf8 rejected");
    expect_scan_error(state, "\"\xED\xA0\x80\"", CP_JSON_SCAN_INVALID_UTF8,
                      "raw utf8 surrogate rejected");
    expect_scan_error(state, "\"abc", CP_JSON_SCAN_INVALID,
                      "unterminated string rejected");
}

static void test_number_lexemes(TestState *state)
{
    static const char *const numbers[] = {
        "0", "-0", "4.7500000", "-2.5e+10", "1E-6", "12345678901234567890"
    };
    CpJsonScanner scanner;
    CpJsonToken token;
    char out[8] = {0};
    for (size_t i = 0U; i < sizeof numbers / sizeof numbers[0]; ++i) {
        size_t len = strlen(numbers[i]);
        check_cond(state, scan_init(&scanner, numbers[i], NULL)
                   == CP_JSON_SCAN_OK ? 1 : 0, "number init");
        check_cond(state, scan_next(&scanner, &token, out, sizeof out)
                   == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_NUMBER
                   && token.lexeme == numbers[i] && token.lexeme_len == len
                   && token.length == len ? 1 : 0,
                   "number lexeme preserved exactly");
        check_cond(state, scan_next(&scanner, &token, out, sizeof out)
                   == CP_JSON_SCAN_DONE ? 1 : 0, "number done");
    }
}

static void test_number_and_syntax_errors(TestState *state)
{
    expect_scan_error(state, "", CP_JSON_SCAN_INVALID, "empty document rejected");
    expect_scan_error(state, " \t\r\n", CP_JSON_SCAN_INVALID,
                      "whitespace-only document rejected");
    expect_scan_error(state, "01", CP_JSON_SCAN_INVALID,
                      "leading zero number rejected");
    expect_scan_error(state, "-01", CP_JSON_SCAN_INVALID,
                      "negative leading zero rejected");
    expect_scan_error(state, "+1", CP_JSON_SCAN_INVALID,
                      "leading plus rejected");
    expect_scan_error(state, ".5", CP_JSON_SCAN_INVALID,
                      "missing integer digit rejected");
    expect_scan_error(state, "1.", CP_JSON_SCAN_INVALID,
                      "trailing decimal point rejected");
    expect_scan_error(state, "1e", CP_JSON_SCAN_INVALID,
                      "missing exponent rejected");
    expect_scan_error(state, "1e+", CP_JSON_SCAN_INVALID,
                      "empty signed exponent rejected");
    expect_scan_error(state, "-", CP_JSON_SCAN_INVALID,
                      "bare minus rejected");
    expect_scan_error(state, "NaN", CP_JSON_SCAN_INVALID,
                      "NaN rejected");
    expect_scan_error(state, "true false", CP_JSON_SCAN_INVALID,
                      "multiple root values rejected");
    expect_scan_error(state, "{}x", CP_JSON_SCAN_INVALID,
                      "trailing data rejected");
    expect_scan_error(state, "{\"a\":1,}", CP_JSON_SCAN_INVALID,
                      "object trailing comma rejected");
    expect_scan_error(state, "[1,]", CP_JSON_SCAN_INVALID,
                      "array trailing comma rejected");
    expect_scan_error(state, "{\"a\" 1}", CP_JSON_SCAN_INVALID,
                      "missing colon rejected");
    expect_scan_error(state, "{\"a\":1 \"b\":2}", CP_JSON_SCAN_INVALID,
                      "missing object comma rejected");
    expect_scan_error(state, "[1 2]", CP_JSON_SCAN_INVALID,
                      "missing array comma rejected");
    expect_scan_error(state, "{\"a\":}", CP_JSON_SCAN_INVALID,
                      "missing object value rejected");
    expect_scan_error(state, "{,}", CP_JSON_SCAN_INVALID,
                      "leading object comma rejected");
    expect_scan_error(state, "[,]", CP_JSON_SCAN_INVALID,
                      "leading array comma rejected");
}

static CpJsonScanStatus scan_all_status(CpJsonScanner *scanner)
{
    CpJsonToken token;
    char out[4] = {0};
    CpJsonScanStatus status = CP_JSON_SCAN_OK;
    for (size_t step = 0U; step < 100U && status == CP_JSON_SCAN_OK; ++step) {
        status = scan_next(scanner, &token, out, sizeof out);
    }
    return status;
}

static void test_default_depth_limit(TestState *state)
{
    char ok_text[80] = {0};
    char bad_text[80] = {0};
    for (size_t i = 0U; i < 32U; ++i) {
        ok_text[i] = '[';
        ok_text[64U - i] = ']';
    }
    ok_text[32] = '0';
    ok_text[65] = '\0';
    for (size_t i = 0U; i < 33U; ++i) {
        bad_text[i] = '[';
        bad_text[66U - i] = ']';
    }
    bad_text[33] = '0';
    bad_text[67] = '\0';
    CpJsonScanner scanner;
    check_cond(state, scan_init(&scanner, ok_text, NULL) == CP_JSON_SCAN_OK
               && scan_all_status(&scanner) == CP_JSON_SCAN_DONE ? 1 : 0,
               "depth 32 accepted at default limit");
    check_cond(state, scan_init(&scanner, bad_text, NULL) == CP_JSON_SCAN_OK
               && scan_all_status(&scanner) == CP_JSON_SCAN_LIMIT_DEPTH ? 1 : 0,
               "depth 33 rejected at default limit");
}

static void test_configured_depth_limit(TestState *state)
{
    CpJsonScanner scanner;
    CpJsonToken token;
    char out[4] = {0};
    CpJsonScanLimits limits = {2U, 64U, 64U};
    check_cond(state, scan_init(&scanner, "[[1]]", &limits) == CP_JSON_SCAN_OK
               && scan_all_status(&scanner) == CP_JSON_SCAN_DONE ? 1 : 0,
               "configured depth 2 boundary accepted");
    check_cond(state, scan_init(&scanner, "[[[1]]]", &limits)
               == CP_JSON_SCAN_OK
               && scan_all_status(&scanner) == CP_JSON_SCAN_LIMIT_DEPTH ? 1 : 0,
               "configured depth 3 rejected");
    limits.max_depth = 0U;
    check_cond(state, scan_init(&scanner, "1", &limits) == CP_JSON_SCAN_OK
               && scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_OK
               && scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_DONE ? 1 : 0,
               "depth zero accepts scalar only");
    limits.max_depth = 33U;
    check_cond(state, scan_init(&scanner, "1", &limits)
               == CP_JSON_SCAN_INVALID_ARGUMENT ? 1 : 0,
               "depth above scanner stack rejected");
}

static void test_token_byte_and_string_limits(TestState *state)
{
    CpJsonScanner scanner;
    CpJsonToken token;
    char out[8] = {0};
    CpJsonScanLimits limits = {8U, 4U, 64U};
    check_cond(state, scan_init(&scanner, "[1,2]", &limits) == CP_JSON_SCAN_OK
               ? 1 : 0, "token limit init");
    CpJsonScanStatus status = CP_JSON_SCAN_OK;
    size_t count = 0U;
    for (size_t i = 0U; i < 10U && status == CP_JSON_SCAN_OK; ++i) {
        status = scan_next(&scanner, &token, out, sizeof out);
        if (status == CP_JSON_SCAN_OK) {
            count++;
        }
    }
    check_cond(state, status == CP_JSON_SCAN_DONE && count == 4U ? 1 : 0,
               "token limit exact boundary accepted");
    limits.max_tokens = 3U;
    check_cond(state, scan_init(&scanner, "[1,2]", &limits) == CP_JSON_SCAN_OK
               ? 1 : 0, "token limit 3 init");
    status = CP_JSON_SCAN_OK;
    for (size_t i = 0U; i < 10U && status == CP_JSON_SCAN_OK; ++i) {
        status = scan_next(&scanner, &token, out, sizeof out);
    }
    check_cond(state, status == CP_JSON_SCAN_LIMIT_TOKENS ? 1 : 0,
               "token above limit rejected");
    limits.max_tokens = 4U;
    limits.max_bytes = 5U;
    check_cond(state, scan_init(&scanner, "[1,2]", &limits) == CP_JSON_SCAN_OK
               ? 1 : 0, "byte limit exact boundary accepted");
    limits.max_bytes = 4U;
    check_cond(state, scan_init(&scanner, "[1,2]", &limits)
               == CP_JSON_SCAN_LIMIT_BYTES ? 1 : 0,
               "byte limit above rejected");
    check_cond(state, scan_init(&scanner, "\"abcdef\"", NULL)
               == CP_JSON_SCAN_OK ? 1 : 0, "string truncation init");
    char small[4] = {0};
    check_cond(state, scan_next(&scanner, &token, small, sizeof small)
               == CP_JSON_SCAN_OK && token.decoded_len == 6U
               && token.truncated && strcmp(small, "abc") == 0 ? 1 : 0,
               "string truncation reports full length");
    check_cond(state, scan_next(&scanner, &token, small, sizeof small)
               == CP_JSON_SCAN_DONE ? 1 : 0, "string truncation done");
    char exact[7] = {0};
    check_cond(state, scan_init(&scanner, "\"abcdef\"", NULL)
               == CP_JSON_SCAN_OK
               && scan_next(&scanner, &token, exact, sizeof exact)
               == CP_JSON_SCAN_OK && !token.truncated
               && token.decoded_len == 6U
               && strcmp(exact, "abcdef") == 0 ? 1 : 0,
               "string exact capacity accepted");
    check_cond(state, scan_init(&scanner, "\"abcdef\"", NULL)
               == CP_JSON_SCAN_OK
               && scan_next(&scanner, &token, NULL, 0U)
               == CP_JSON_SCAN_OK && token.decoded_len == 6U
               && token.truncated ? 1 : 0,
               "string count-only decode reports truncation");
}

static void test_arguments_and_sticky_error(TestState *state)
{
    CpJsonScanner scanner;
    CpJsonToken token;
    char out[8] = {0};
    check_cond(state, cp_json_scan_init(NULL, "1", 1U, NULL)
               == CP_JSON_SCAN_INVALID_ARGUMENT ? 1 : 0,
               "null scanner rejected");
    check_cond(state, cp_json_scan_init(&scanner, NULL, 0U, NULL)
               == CP_JSON_SCAN_INVALID_ARGUMENT ? 1 : 0,
               "null text rejected");
    check_cond(state, cp_json_scan_init(&scanner, NULL, 1U, NULL)
               == CP_JSON_SCAN_INVALID_ARGUMENT ? 1 : 0,
               "null text with length rejected");
    check_cond(state, cp_json_scan_init(&scanner, "1", 1U, NULL)
               == CP_JSON_SCAN_OK ? 1 : 0, "arg init ok");
    check_cond(state, cp_json_scan_next(NULL, &token, out, sizeof out)
               == CP_JSON_SCAN_INVALID_ARGUMENT ? 1 : 0,
               "null scanner next rejected");
    check_cond(state, cp_json_scan_next(&scanner, NULL, out, sizeof out)
               == CP_JSON_SCAN_INVALID_ARGUMENT ? 1 : 0,
               "null token next rejected");
    check_cond(state, scan_init(&scanner, "[1,]", NULL) == CP_JSON_SCAN_OK
               ? 1 : 0, "sticky error init");
    CpJsonScanStatus status = CP_JSON_SCAN_OK;
    for (size_t i = 0U; i < 8U && status == CP_JSON_SCAN_OK; ++i) {
        status = scan_next(&scanner, &token, out, sizeof out);
    }
    check_cond(state, status == CP_JSON_SCAN_INVALID ? 1 : 0,
               "sticky error first failure");
    check_cond(state, scan_next(&scanner, &token, out, sizeof out)
               == CP_JSON_SCAN_INVALID ? 1 : 0,
               "sticky error remains");
}

static void test_escaped_key_equivalence(TestState *state)
{
    const char *text = "{\"id\":1,\"\\u0069d\":2}";
    CpJsonScanner scanner;
    CpJsonToken token;
    char first[16] = {0};
    char second[16] = {0};
    check_cond(state, scan_init(&scanner, text, NULL) == CP_JSON_SCAN_OK
               ? 1 : 0, "escaped key init");
    CpJsonScanStatus status = scan_next(&scanner, &token, first, sizeof first);
    check_cond(state, status == CP_JSON_SCAN_OK
               && token.kind == CP_JSON_TOKEN_OBJECT_BEGIN ? 1 : 0,
               "escaped key object begin");
    check_cond(state, scan_next(&scanner, &token, first, sizeof first)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_KEY
               && strcmp(first, "id") == 0 ? 1 : 0,
               "escaped key first id");
    check_cond(state, scan_next(&scanner, &token, first, sizeof first)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_NUMBER ? 1 : 0,
               "escaped key first number");
    check_cond(state, scan_next(&scanner, &token, second, sizeof second)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_KEY
               && strcmp(second, "id") == 0 ? 1 : 0,
               "escaped key second decodes equal");
    check_cond(state, scan_next(&scanner, &token, second, sizeof second)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_NUMBER ? 1 : 0,
               "escaped key second number");
    check_cond(state, scan_next(&scanner, &token, second, sizeof second)
               == CP_JSON_SCAN_OK && token.kind == CP_JSON_TOKEN_OBJECT_END ? 1 : 0,
               "escaped key object end");
    check_cond(state, scan_next(&scanner, &token, second, sizeof second)
               == CP_JSON_SCAN_DONE ? 1 : 0,
               "escaped key done");
}

int main(void)
{
    TestState state = {0};
    test_scalar_tokens(&state);
    test_array_container(&state);
    test_empty_containers_and_whitespace(&state);
    test_string_escaping_and_unicode(&state);
    test_raw_utf8_and_embedded_nul(&state);
    test_unicode_errors(&state);
    test_number_lexemes(&state);
    test_number_and_syntax_errors(&state);
    test_default_depth_limit(&state);
    test_configured_depth_limit(&state);
    test_token_byte_and_string_limits(&state);
    test_arguments_and_sticky_error(&state);
    test_escaped_key_equivalence(&state);
    if (state.failures != 0) {
        return 1;
    }
    if (puts("PASS json_scan") == EOF) {
        return 1;
    }
    return 0;
}
