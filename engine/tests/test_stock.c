/* Stock files, UTC time, match and verdict tests. The working directory is the
 * repository root. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/stock.h"
#include "../src/stock_cli.h"
#include "../src/stock_live.h"
#include "../src/stock_report.h"

enum { TEXT_CAP = CP_STOCK_MAX_BYTES + 2, REPORT_CAP = 262144 };

static char g_text[TEXT_CAP];
static char g_other[TEXT_CAP];
static char g_report[REPORT_CAP];
static CpJsonTree g_tree;
static CpStockCheck g_check;
static CpStockWork g_work;
static CpStockLoadError g_error;

typedef struct {
    int failures;
    int checks;
} TestState;

static void check_cond(TestState *state, bool condition, const char *label)
{
    state->checks++;
    if (!condition) {
        state->failures++;
        (void)fprintf(stderr, "FAIL %s\n", label);
    }
}

/* UTC time */

static void test_time_values(TestState *state)
{
    static const struct {
        const char *text;
        int64_t seconds;
    } good[] = {{"1970-01-01T00:00:00Z", 0},
                {"1970-01-01T00:00:59Z", 59},
                {"1999-12-31T23:59:59Z", INT64_C(946684799)},
                {"2000-02-29T00:00:00Z", INT64_C(951782400)},
                {"2000-03-01T00:00:00Z", INT64_C(951868800)},
                {"2024-02-29T12:34:56Z", INT64_C(1709210096)},
                {"2038-01-19T03:14:08Z", INT64_C(2147483648)},
                {"2100-03-01T00:00:00Z", INT64_C(4107542400)},
                {"9999-12-31T23:59:59Z", INT64_C(253402300799)}};
    for (size_t i = 0U; i < sizeof good / sizeof good[0]; ++i) {
        int64_t seconds = -1;
        char text[CP_STOCK_TIME_CAP] = {0};
        check_cond(state, cp_stock_time_parse(good[i].text, &seconds)
                       && seconds == good[i].seconds, good[i].text);
        check_cond(state, cp_stock_time_format(good[i].seconds, text)
                       && strcmp(text, good[i].text) == 0, good[i].text);
    }
    static const char *const bad[] = {"", "2026", "1969-12-31T23:59:59Z",
        "2026-00-10T00:00:00Z", "2026-13-10T00:00:00Z", "2026-01-00T00:00:00Z",
        "2026-01-32T00:00:00Z", "2026-04-31T00:00:00Z", "2026-02-29T00:00:00Z",
        "2100-02-29T00:00:00Z", "2024-02-30T00:00:00Z", "2026-01-01T24:00:00Z",
        "2026-01-01T00:60:00Z", "2026-06-30T23:59:60Z", "2026-01-01T00:00:00",
        "2026-01-01T00:00:00z", "2026-01-01 00:00:00Z",
        "2026-01-01T00:00:00+00:00", "2026-01-01T00:00:00.0Z",
        "2026-01-01T00:00:00Z ", " 2026-01-01T00:00:00Z",
        "2026-1-01T00:00:00Z", "+026-01-01T00:00:00Z", "2026/01/01T00:00:00Z",
        "10000-01-01T00:00:00Z", "0000-01-01T00:00:00Z"};
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        int64_t seconds = -1;
        check_cond(state, !cp_stock_time_parse(bad[i], &seconds)
                       && seconds == 0, bad[i]);
    }
    char text[CP_STOCK_TIME_CAP] = {0};
    int64_t seconds = 1;
    check_cond(state, !cp_stock_time_parse(NULL, &seconds), "null time");
    check_cond(state, !cp_stock_time_parse("2026-01-01T00:00:00Z", NULL),
               "null result");
    check_cond(state, !cp_stock_time_format(-1, text) && text[0] == '\0',
               "negative time");
    check_cond(state, !cp_stock_time_format(INT64_C(253402300800), text),
               "time after 9999");
    check_cond(state, !cp_stock_time_format(0, NULL), "null text");
}

/* A counter gives each day of 1970 to 2430 in order. It is the oracle for both
 * conversions. */
static void test_time_calendar(TestState *state)
{
    static const int lengths[] = {31, 28, 31, 30, 31, 30,
                                  31, 31, 30, 31, 30, 31};
    int64_t day = 0;
    bool same = true;
    for (int year = 1970; year <= 2430; ++year) {
        bool leap = (bool)(year % 400 == 0
                           || (year % 4 == 0 && year % 100 != 0));
        for (int month = 1; month <= 12; ++month) {
            int length = lengths[month - 1] + (leap && month == 2 ? 1 : 0);
            for (int date = 1; date <= length; ++date) {
                char expected[64];
                char text[CP_STOCK_TIME_CAP] = {0};
                int64_t seconds = -1;
                (void)snprintf(expected, sizeof expected,
                               "%04d-%02d-%02dT23:00:01Z", year, month, date);
                same = (bool)(same && cp_stock_time_parse(expected, &seconds)
                              && seconds == day * 86400 + 82801
                              && cp_stock_time_format(seconds, text)
                              && strcmp(text, expected) == 0);
                day++;
            }
        }
    }
    check_cond(state, same && day == 168377, "each day of 1970 to 2430");
}

static void test_clock(TestState *state)
{
    CpStockClock at = cp_stock_clock_from(-1, false);
    int64_t age = -1;
    check_cond(state, !at.known && !at.from_argument, "failed clock");
    check_cond(state, cp_stock_freshness(&at, 0, 24U, &age)
                   == CP_STOCK_TIME_UNKNOWN && age == 0,
               "a failed clock is never fresh");
    check_cond(state, !cp_stock_clock_from(INT64_C(253402300800), true).known,
               "clock after 9999");
    at = cp_stock_clock_now();
    check_cond(state, at.known && !at.from_argument
                   && at.seconds > INT64_C(1767225600),
               "system clock after 2026-01-01");
    static const struct {
        int64_t age;
        unsigned hours;
        CpStockFreshness expected;
        int64_t reported;
    } cases[] = {{0, 24U, CP_STOCK_TIME_FRESH, 0},
                 {86400, 24U, CP_STOCK_TIME_FRESH, 86400},
                 {86401, 24U, CP_STOCK_TIME_STALE, 86401},
                 {3600, 1U, CP_STOCK_TIME_FRESH, 3600},
                 {3601, 1U, CP_STOCK_TIME_STALE, 3601},
                 {604800, 168U, CP_STOCK_TIME_FRESH, 604800},
                 {604801, 168U, CP_STOCK_TIME_STALE, 604801},
                 {-300, 24U, CP_STOCK_TIME_FRESH, 0},
                 {-301, 24U, CP_STOCK_TIME_FUTURE, 0},
                 {0, 0U, CP_STOCK_TIME_UNKNOWN, 0},
                 {0, 169U, CP_STOCK_TIME_UNKNOWN, 0}};
    const int64_t observed = 1000000;
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        at = cp_stock_clock_from(observed + cases[i].age, true);
        check_cond(state, cp_stock_freshness(&at, observed, cases[i].hours,
                                             &age) == cases[i].expected
                       && age == cases[i].reported, "age limit");
    }
    check_cond(state, cp_stock_freshness(&at, -1, 24U, &age)
                   == CP_STOCK_TIME_UNKNOWN, "observation before 1970");
    check_cond(state, cp_stock_freshness(NULL, 0, 24U, &age)
                   == CP_STOCK_TIME_UNKNOWN, "null clock");
    check_cond(state, cp_stock_freshness(&at, 0, 24U, NULL)
                   == CP_STOCK_TIME_UNKNOWN, "null age");
}

/* Files */

#define ITEM "{\"manufacturer\":\"M\",\"orderable_id\":\"P\",\"package\":\"K\",\"quantity_per_board\":2}"
#define ITEM_WITH(more) "{\"manufacturer\":\"M\",\"orderable_id\":\"P\",\"package\":\"K\",\"quantity_per_board\":2," more "}"
#define REQUEST(build, items) "{\"schema\":\"copperline.stock-request.v1\",\"build_quantity\":" build ",\"items\":[" items "]}"
#define OTHER_WITH(quantity, references) "{\"manufacturer\":\"M\",\"orderable_id\":\"P2\",\"package\":\"K\",\"quantity_per_board\":" quantity ",\"references\":" references "}"
#define QUERY "\"query\":{\"manufacturer\":\"M\",\"orderable_id\":\"P\",\"package\":\"K\"}"
#define PART(more) "{\"provider_part_id\":\"C\",\"manufacturer\":\"M\",\"orderable_id\":\"P\",\"package\":\"K\"," more "}"
#define PARTS(parts) "{" QUERY ",\"status\":\"ok\",\"parts\":[" parts "]}"
#define RESPONSE_AT(time, results) "{\"schema\":\"copperline.stock-response.v1\",\"provider\":\"jlcpcb\",\"origin\":\"synthetic\",\"observed_at\":\"" time "\",\"results\":[" results "]}"
#define RESPONSE(results) RESPONSE_AT("2026-12-01T12:00:00Z", results)
#define BREAKS(breaks) RESPONSE(PARTS(PART("\"stock\":1,\"price_breaks\":[" breaks "]")))
#define PRICE(price) BREAKS("{\"min_quantity\":1,\"unit_price\":" price "}")

static bool load_request(const char *text)
{
    return cp_stock_request_load(text, strlen(text), &g_tree, &g_check.request,
                                 &g_error);
}

static bool load_response(const char *text)
{
    return cp_stock_response_load(text, strlen(text), &g_tree,
                                  &g_check.response, &g_error);
}

typedef struct {
    const char *text;
    const char *reason;
    const char *path;
} BadFile;

static void expect_bad(TestState *state, const BadFile *file, bool loaded,
                       bool empty)
{
    bool ok = (bool)(!loaded && empty
                     && strcmp(g_error.reason, file->reason) == 0
                     && strcmp(g_error.path, file->path) == 0);
    check_cond(state, ok, file->text);
    if (!ok) {
        (void)fprintf(stderr, "  got %s at %s\n", g_error.reason, g_error.path);
    }
}

static void test_bad_requests(TestState *state)
{
    static const BadFile files[] = {
        {"", "invalid_json", "document"},
        {"{", "invalid_json", "document"},
        {"[]", "malformed_field", "document"},
        {"{}", "missing_field", "schema"},
        {"{\"schema\":7}", "malformed_field", "schema"},
        {"{\"schema\":\"copperline.stock-response.v1\"}", "unsupported_schema",
         "schema"},
        {"{\"schema\":\"copperline.stock-request.v1\",\"x\":1}",
         "unsupported_field", "x"},
        {"{\"schema\":\"copperline.stock-request.v1\",\"schema\":\"a\"}",
         "duplicate_field", "schema"},
        {"{\"schema\":\"copperline.stock-request.v1\"}", "missing_field",
         "build_quantity"},
        {"{\"schema\":\"copperline.stock-request.v1\",\"build_quantity\":1}",
         "missing_field", "items"},
        {"{\"schema\":\"copperline.stock-request.v1\",\"build_quantity\":1,\"items\":{}}",
         "malformed_field", "items"},
        {REQUEST("1", ""), "empty_list", "items"},
        {REQUEST("0", ITEM), "invalid_value", "build_quantity"},
        {REQUEST("-1", ITEM), "invalid_value", "build_quantity"},
        {REQUEST("1.0", ITEM), "invalid_value", "build_quantity"},
        {REQUEST("1e2", ITEM), "invalid_value", "build_quantity"},
        {REQUEST("\"1\"", ITEM), "malformed_field", "build_quantity"},
        {REQUEST("null", ITEM), "malformed_field", "build_quantity"},
        {REQUEST("9007199254740992", ITEM), "limit_exceeded",
         "build_quantity"},
        {REQUEST("99999999999999999999999999", ITEM), "limit_exceeded",
         "build_quantity"},
        {REQUEST("9007199254740991", ITEM), "quantity_overflow", "items[0]"},
        {REQUEST("4503599627370496", ITEM), "quantity_overflow", "items[0]"},
        {REQUEST("1", "7"), "malformed_field", "items[0]"},
        {REQUEST("1", ITEM_WITH("\"stock\":1")), "unsupported_field",
         "items[0].stock"},
        {REQUEST("1", "{\"manufacturer\":\"M\",\"orderable_id\":\"P\",\"quantity_per_board\":2}"),
         "missing_field", "items[0].package"},
        {REQUEST("1", "{\"manufacturer\":\"\",\"orderable_id\":\"P\",\"package\":\"K\",\"quantity_per_board\":2}"),
         "invalid_value", "items[0].manufacturer"},
        {REQUEST("1", "{\"manufacturer\":\"M\",\"orderable_id\":\"P\\n\",\"package\":\"K\",\"quantity_per_board\":2}"),
         "invalid_value", "items[0].orderable_id"},
        {REQUEST("1", "{\"manufacturer\":\"M\",\"orderable_id\":\"P\",\"package\":\"K\\u007f\",\"quantity_per_board\":2}"),
         "invalid_value", "items[0].package"},
        {REQUEST("1", "{\"manufacturer\":\"M\",\"orderable_id\":\"P\",\"package\":\"K\"}"),
         "missing_field", "items[0].quantity_per_board"},
        {REQUEST("1", "{\"manufacturer\":\"M\",\"orderable_id\":\"P\",\"package\":\"K\",\"quantity_per_board\":0}"),
         "invalid_value", "items[0].quantity_per_board"},
        {REQUEST("1", ITEM_WITH("\"provider_part_id\":null")),
         "malformed_field", "items[0].provider_part_id"},
        {REQUEST("1", ITEM_WITH("\"provider_part_id\":\"\"")),
         "invalid_value", "items[0].provider_part_id"},
        {REQUEST("1", ITEM_WITH("\"references\":\"R1\"")), "malformed_field",
         "items[0].references"},
        {REQUEST("1", ITEM_WITH("\"references\":[\"R1\",2]")),
         "malformed_field", "items[0].references[1]"},
        {REQUEST("1", ITEM_WITH("\"references\":[\"R12345678901234567890123456789012\"]")),
         "limit_exceeded", "items[0].references[0]"},
        {REQUEST("1", ITEM_WITH("\"references\":[]")),
         "reference_count_mismatch", "items[0].references"},
        {REQUEST("1", ITEM_WITH("\"references\":[\"R1\"]")),
         "reference_count_mismatch", "items[0].references"},
        {REQUEST("1", ITEM_WITH("\"references\":[\"R1\",\"R2\",\"R3\"]")),
         "reference_count_mismatch", "items[0].references"},
        {REQUEST("1", ITEM_WITH("\"references\":[\"R1\",\"R1\"]")),
         "duplicate_reference", "items[0].references[1]"},
        {REQUEST("1", ITEM_WITH("\"references\":[\"R1\",\"R2\"]") "," OTHER_WITH("1", "[\"R2\"]")),
         "duplicate_reference", "items[1].references[0]"},
        {REQUEST("1", ITEM "," ITEM), "duplicate_item", "items[1]"},
        {REQUEST("1", ITEM "," ITEM_WITH("\"provider_part_id\":\"C\"")),
         "duplicate_item", "items[1]"},
        {REQUEST("1", ITEM_WITH("\"provider_part_id\":\"C\"") ",{\"manufacturer\":\"M\",\"orderable_id\":\"P2\",\"package\":\"K\",\"quantity_per_board\":2,\"provider_part_id\":\"C\"}"),
         "duplicate_provider_part_id", "items[1]"}};
    for (size_t i = 0U; i < sizeof files / sizeof files[0]; ++i) {
        bool loaded = load_request(files[i].text);
        expect_bad(state, &files[i], loaded,
                   (bool)(g_check.request.item_count == 0U
                          && g_check.request.hash[0] == '\0'));
    }
}

/* If an item has references, their number is the quantity for each board, and
 * the request has each reference one time. Without references there is no
 * number to compare. */
static void test_references(TestState *state)
{
    bool same = true;
    for (unsigned at = 0U; at < 5U * 5U * 5U * 2U; ++at) {
        unsigned quantity = at % 5U + 1U;
        unsigned first = at / 5U % 5U;
        unsigned second = at / 25U % 5U;
        bool repeat = at >= 125U;
        char names[2][64] = {{0}};
        const unsigned lengths[2] = {first, second};
        for (unsigned i = 0U; i < 2U; ++i) {
            for (unsigned k = 0U; k < lengths[i]; ++k) {
                size_t used = strlen(names[i]);
                (void)snprintf(&names[i][used], sizeof names[i] - used,
                               "%s\"%c%u\"", k == 0U ? "" : ",",
                               i == 0U || repeat ? 'R' : 'C', k + 1U);
            }
        }
        (void)snprintf(g_other, sizeof g_other,
            REQUEST("1", OTHER_WITH("%u", "[%s]") "," "{\"manufacturer\":\"M\",\"orderable_id\":\"P\",\"package\":\"K\",\"quantity_per_board\":2,\"references\":[%s]}"),
            quantity, names[0], names[1]);
        bool expected = (bool)(first == quantity && second == 2U && !repeat);
        same = (bool)(same && load_request(g_other) == expected);
    }
    check_cond(state, same, "references agree with the quantity");
    check_cond(state, load_request(REQUEST("1", ITEM_WITH("\"references\":[\"R1\",\"r1\"]"))),
               "references with a different letter case");
    check_cond(state, load_request(REQUEST("1", ITEM))
                   && g_check.request.items[0].reference_count == 0U,
               "an item without references");
}

/* The rule for one character, from its number and not from its bytes. */
static bool shown(unsigned long code)
{
    bool control = (bool)(code < 0x20UL || (code >= 0x7FUL && code <= 0x9FUL));
    bool hidden = (bool)(code == 0xADUL || code == 0x61CUL || code == 0xFEFFUL
                         || (code >= 0x200BUL && code <= 0x200FUL)
                         || (code >= 0x2028UL && code <= 0x202EUL)
                         || (code >= 0x2060UL && code <= 0x206FUL));
    return (bool)(!control && !hidden);
}

/* Write one character as UTF-8. */
static void encode(char out[4], unsigned long code)
{
    memset(out, 0, 4U);
    if (code < 0x80UL) {
        out[0] = (char)code;
    } else if (code < 0x800UL) {
        out[0] = (char)(0xC0UL | code >> 6U);
        out[1] = (char)(0x80UL | (code & 0x3FUL));
    } else {
        out[0] = (char)(0xE0UL | code >> 12U);
        out[1] = (char)(0x80UL | (code >> 6U & 0x3FUL));
        out[2] = (char)(0x80UL | (code & 0x3FUL));
    }
}

static bool refused_text(bool loaded, const char *path)
{
    return (bool)(!loaded && strcmp(g_error.reason, "invalid_value") == 0
                  && strcmp(g_error.path, path) == 0);
}

/* Each character of U+0001 to U+2100 as an escape, and in the three positions
 * of a text. The next test changes the field. */
static void test_characters(TestState *state)
{
    bool same = true;
    for (unsigned long code = 1UL; code <= 0x2100UL; ++code) {
        char value[16];
        switch (code % 3UL) {
        case 0UL:
            (void)snprintf(value, sizeof value, "\\u%04lxP", code);
            break;
        case 1UL:
            (void)snprintf(value, sizeof value, "P\\u%04lxP", code);
            break;
        default:
            (void)snprintf(value, sizeof value, "P\\u%04lx", code);
            break;
        }
        (void)snprintf(g_other, sizeof g_other,
            REQUEST("1", "{\"manufacturer\":\"M\",\"orderable_id\":\"%s\",\"package\":\"K\",\"quantity_per_board\":1}"),
            value);
        bool loaded = load_request(g_other);
        if (loaded != shown(code)
            || (!loaded && !refused_text(loaded, "items[0].orderable_id"))) {
            same = false;
            (void)fprintf(stderr, "  character U+%04lX\n", code);
        }
    }
    check_cond(state, same, "each character of U+0001 to U+2100");
}

/* The edges of each range, as bytes, in each text of both files. */
static void test_text_fields(TestState *state)
{
    static const unsigned long codes[] = {0x7EUL, 0x7FUL, 0x80UL, 0x85UL,
        0x9FUL, 0xA0UL, 0xACUL, 0xADUL, 0xAEUL, 0xB5UL, 0x61BUL, 0x61CUL,
        0x61DUL, 0x200AUL, 0x200BUL, 0x200DUL, 0x200EUL,
        0x200FUL, 0x2010UL, 0x2027UL, 0x2028UL, 0x2029UL, 0x202AUL, 0x202EUL,
        0x202FUL, 0x205FUL, 0x2060UL, 0x2066UL, 0x206FUL, 0x2070UL, 0x20ACUL,
        0x3BCUL, 0xFEBFUL, 0xFEFEUL, 0xFEFFUL, 0xFF21UL};
    static const char request[] = REQUEST("1", "{\"manufacturer\":\"M%s\",\"orderable_id\":\"P%s\",\"package\":\"K%s\",\"quantity_per_board\":1,\"provider_part_id\":\"C%s\",\"references\":[\"R%s\"]}");
    static const char response[] = RESPONSE("{\"query\":{\"manufacturer\":\"M%s\",\"orderable_id\":\"P%s\",\"package\":\"K%s\"},\"status\":\"ok\",\"parts\":[{\"provider_part_id\":\"C%s\",\"manufacturer\":\"M%s\",\"orderable_id\":\"P%s\",\"package\":\"K%s\",\"stock\":1,\"assembly_type\":\"b%s\"}]}");
    static const char *const request_paths[] = {"items[0].manufacturer",
        "items[0].orderable_id", "items[0].package",
        "items[0].provider_part_id", "items[0].references[0]"};
    static const char *const response_paths[] = {
        "results[0].query.manufacturer", "results[0].query.orderable_id",
        "results[0].query.package", "results[0].parts[0].provider_part_id",
        "results[0].parts[0].manufacturer", "results[0].parts[0].orderable_id",
        "results[0].parts[0].package", "results[0].parts[0].assembly_type"};
    for (size_t i = 0U; i < sizeof codes / sizeof codes[0]; ++i) {
        char text[4];
        encode(text, codes[i]);
        bool same = true;
        for (size_t at = 0U; at < 5U; ++at) {
            const char *f[5] = {"", "", "", "", ""};
            f[at] = text;
            (void)snprintf(g_other, sizeof g_other, request, f[0], f[1], f[2],
                           f[3], f[4]);
            bool loaded = load_request(g_other);
            same = (bool)(same && (shown(codes[i]) ? loaded
                              : refused_text(loaded, request_paths[at])));
        }
        for (size_t at = 0U; at < 8U; ++at) {
            const char *f[8] = {"", "", "", "", "", "", "", ""};
            f[at] = text;
            (void)snprintf(g_other, sizeof g_other, response, f[0], f[1], f[2],
                           f[3], f[4], f[5], f[6], f[7]);
            bool loaded = load_response(g_other);
            same = (bool)(same && (shown(codes[i]) ? loaded
                              : refused_text(loaded, response_paths[at])));
        }
        char label[48];
        (void)snprintf(label, sizeof label, "U+%04lX in each text", codes[i]);
        check_cond(state, same, label);
    }
}

static void test_bad_responses(TestState *state)
{
    static const BadFile files[] = {
        {"nul", "invalid_json", "document"},
        {REQUEST("1", ITEM), "unsupported_schema", "schema"},
        {"{\"schema\":\"copperline.stock-response.v1\"}", "missing_field",
         "provider"},
        {"{\"schema\":\"copperline.stock-response.v1\",\"provider\":\"other\"}",
         "invalid_value", "provider"},
        {"{\"schema\":\"copperline.stock-response.v1\",\"provider\":\"jlcpcb\"}",
         "missing_field", "origin"},
        {"{\"schema\":\"copperline.stock-response.v1\",\"provider\":\"jlcpcb\",\"origin\":\"\"}",
         "invalid_value", "origin"},
        {"{\"schema\":\"copperline.stock-response.v1\",\"provider\":\"jlcpcb\",\"origin\":\"guess\"}",
         "invalid_value", "origin"},
        {"{\"schema\":\"copperline.stock-response.v1\",\"provider\":\"jlcpcb\",\"origin\":\"synthetic\"}",
         "missing_field", "observed_at"},
        {RESPONSE_AT("2026-02-29T00:00:00Z", ""), "invalid_value",
         "observed_at"},
        {RESPONSE_AT("2026-12-01T12:00:00+01:00", ""), "invalid_value",
         "observed_at"},
        {"{\"schema\":\"copperline.stock-response.v1\",\"provider\":\"jlcpcb\",\"origin\":\"synthetic\",\"observed_at\":\"2026-12-01T12:00:00Z\"}",
         "missing_field", "results"},
        {RESPONSE("{\"status\":\"ok\"}"), "missing_field", "results[0].query"},
        {RESPONSE("{\"query\":[],\"status\":\"ok\"}"), "malformed_field",
         "results[0].query"},
        {RESPONSE("{\"query\":{\"manufacturer\":\"M\"},\"status\":\"ok\"}"),
         "missing_field", "results[0].query.orderable_id"},
        {RESPONSE("{" QUERY "}"), "missing_field", "results[0].status"},
        {RESPONSE("{" QUERY ",\"status\":\"OK\"}"), "invalid_value",
         "results[0].status"},
        {RESPONSE("{" QUERY ",\"status\":\"ok\"}"), "missing_field",
         "results[0].parts"},
        {RESPONSE("{" QUERY ",\"status\":\"timeout\",\"parts\":[]}"),
         "unsupported_field", "results[0].parts"},
        {RESPONSE("{" QUERY ",\"status\":\"ok\",\"parts\":[],\"retry_after_s\":1}"),
         "unsupported_field", "results[0].retry_after_s"},
        {RESPONSE("{" QUERY ",\"status\":\"rate_limited\",\"retry_after_s\":604801}"),
         "limit_exceeded", "results[0].retry_after_s"},
        {RESPONSE("{" QUERY ",\"status\":\"timeout\",\"code\":1}"),
         "unsupported_field", "results[0].code"},
        {RESPONSE(PARTS("{\"stock\":1}")), "missing_field",
         "results[0].parts[0].provider_part_id"},
        {RESPONSE(PARTS(PART("\"currency\":\"USD\""))), "missing_field",
         "results[0].parts[0].stock"},
        {RESPONSE(PARTS(PART("\"stock\":-1"))), "invalid_value",
         "results[0].parts[0].stock"},
        {RESPONSE(PARTS(PART("\"stock\":0.5"))), "invalid_value",
         "results[0].parts[0].stock"},
        {RESPONSE(PARTS(PART("\"stock\":\"1\""))), "malformed_field",
         "results[0].parts[0].stock"},
        {RESPONSE(PARTS(PART("\"stock\":9007199254740992"))), "limit_exceeded",
         "results[0].parts[0].stock"},
        {RESPONSE(PARTS(PART("\"stock\":1,\"stock\":2"))), "duplicate_field",
         "results[0].parts[0].stock"},
        {RESPONSE(PARTS(PART("\"stock\":1,\"lifecycle\":\"a\""))),
         "unsupported_field", "results[0].parts[0].lifecycle"},
        {RESPONSE(PARTS(PART("\"stock\":1,\"currency\":\"usd\""))),
         "invalid_value", "results[0].parts[0].currency"},
        {RESPONSE(PARTS(PART("\"stock\":1,\"currency\":\"US\""))),
         "invalid_value", "results[0].parts[0].currency"},
        {RESPONSE(PARTS(PART("\"stock\":1,\"currency\":\"USDT\""))),
         "invalid_value", "results[0].parts[0].currency"},
        {RESPONSE(PARTS(PART("\"stock\":1,\"assembly_type\":\"\""))),
         "invalid_value", "results[0].parts[0].assembly_type"},
        {BREAKS(""), "empty_list", "results[0].parts[0].price_breaks"},
        {BREAKS("{\"unit_price\":\"1\"}"), "missing_field",
         "results[0].parts[0].price_breaks[0].min_quantity"},
        {BREAKS("{\"min_quantity\":1}"), "missing_field",
         "results[0].parts[0].price_breaks[0].unit_price"},
        {BREAKS("{\"min_quantity\":0,\"unit_price\":\"1\"}"), "invalid_value",
         "results[0].parts[0].price_breaks[0].min_quantity"},
        {BREAKS("{\"min_quantity\":5,\"unit_price\":\"1\"},{\"min_quantity\":5,\"unit_price\":\"1\"}"),
         "invalid_order", "results[0].parts[0].price_breaks[1]"},
        {BREAKS("{\"min_quantity\":5,\"unit_price\":\"1\"},{\"min_quantity\":4,\"unit_price\":\"1\"}"),
         "invalid_order", "results[0].parts[0].price_breaks[1]"}};
    for (size_t i = 0U; i < sizeof files / sizeof files[0]; ++i) {
        bool loaded = load_response(files[i].text);
        expect_bad(state, &files[i], loaded,
                   (bool)(g_check.response.result_count == 0U
                          && g_check.response.hash[0] == '\0'));
    }
}

static void test_prices(TestState *state)
{
    static const char *const good[] = {PRICE("\"0\""), PRICE("\"0.0021\""),
        PRICE("\"1.10\""), PRICE("\"999999999999.12345678\"")};
    static const char *const values[] = {"0", "0.0021", "1.10",
                                         "999999999999.12345678"};
    for (size_t i = 0U; i < sizeof good / sizeof good[0]; ++i) {
        check_cond(state, load_response(good[i])
                       && strcmp(g_check.response.prices[0].unit_price,
                                 values[i]) == 0, "price text is kept");
    }
    static const char *const bad[] = {PRICE("0.5"), PRICE("\"\""),
        PRICE("\"-1\""), PRICE("\"+1\""), PRICE("\"01\""), PRICE("\"1.\""),
        PRICE("\".5\""), PRICE("\"1,5\""), PRICE("\"1e3\""), PRICE("\"1.2.3\""),
        PRICE("\"1.123456789\""), PRICE("\"1234567890123\""),
        PRICE("\"1 \""), PRICE("null")};
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check_cond(state, !load_response(bad[i])
                       && strcmp(g_error.path,
                              "results[0].parts[0].price_breaks[0].unit_price")
                           == 0, bad[i]);
    }
}

/* Limits */

typedef struct {
    size_t used;
    bool failed;
} Buffer;

static void add(Buffer *b, const char *format, unsigned value)
{
    char text[256];
    int size = snprintf(text, sizeof text, "%s%u", format, value);
    if (size < 0 || b->used + (size_t)size >= sizeof g_text) {
        b->failed = true;
        return;
    }
    for (size_t i = 0U; i <= (size_t)size; ++i) {
        g_text[b->used + i] = text[i];
    }
    b->used += (size_t)size;
}

/* Append text without a number. */
static void say(Buffer *b, const char *text)
{
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        if (b->used + 1U >= sizeof g_text) {
            b->failed = true;
            return;
        }
        g_text[b->used] = text[i];
        b->used++;
    }
    g_text[b->used] = '\0';
}

static bool request_with(unsigned items, unsigned references)
{
    Buffer b = {0U, false};
    say(&b, "{\"schema\":\"copperline.stock-request.v1\",\"build_quantity\":1,\"items\":[");
    for (unsigned i = 0U; i < items; ++i) {
        say(&b, i == 0U ? "" : ",");
        add(&b, "{\"manufacturer\":\"M\",\"package\":\"K\",\"orderable_id\":\"P", i);
        add(&b, "\",\"quantity_per_board\":",
            i == 0U && references > 0U ? references : 1U);
        for (unsigned k = 0U; i == 0U && k < references; ++k) {
            add(&b, k == 0U ? ",\"references\":[\"R" : ",\"R", k);
            say(&b, k + 1U == references ? "\"]" : "\"");
        }
        say(&b, "}");
    }
    say(&b, "]}");
    return (bool)(!b.failed && load_request(g_text));
}

static bool response_with(unsigned results, unsigned parts, unsigned prices)
{
    Buffer b = {0U, false};
    say(&b, "{\"schema\":\"copperline.stock-response.v1\",\"provider\":\"jlcpcb\",\"origin\":\"synthetic\",\"observed_at\":\"2026-12-01T12:00:00Z\",\"results\":[");
    for (unsigned i = 0U; i < results; ++i) {
        say(&b, i == 0U ? "" : ",");
        say(&b, "{" QUERY ",\"status\":\"ok\",\"parts\":[");
        for (unsigned k = 0U; i == 0U && k < parts; ++k) {
            say(&b, k == 0U ? "" : ",");
            say(&b, PART("\"stock\":1"));
            for (unsigned n = 0U; k == 0U && n < prices; ++n) {
                /* Reopen the first part and add the price breaks to it. */
                b.used -= n == 0U ? 1U : 2U;
                say(&b, n == 0U ? ",\"price_breaks\":[" : ",");
                add(&b, "{\"min_quantity\":", n + 1U);
                say(&b, ",\"unit_price\":\"1\"}]}");
            }
        }
        say(&b, "]}");
    }
    say(&b, "]}");
    return (bool)(!b.failed && load_response(g_text));
}

static void test_limits(TestState *state)
{
    check_cond(state, request_with(CP_STOCK_MAX_ITEMS, 0U)
                   && g_check.request.item_count == CP_STOCK_MAX_ITEMS,
               "128 items");
    check_cond(state, !request_with(CP_STOCK_MAX_ITEMS + 1U, 0U)
                   && strcmp(g_error.reason, "limit_exceeded") == 0
                   && strcmp(g_error.path, "items[128]") == 0, "129 items");
    check_cond(state, request_with(1U, CP_STOCK_MAX_REFERENCES)
                   && g_check.request.items[0].reference_count
                       == CP_STOCK_MAX_REFERENCES, "2048 references");
    check_cond(state, !request_with(1U, CP_STOCK_MAX_REFERENCES + 1U)
                   && strcmp(g_error.path, "items[0].references[2048]") == 0,
               "2049 references");
    check_cond(state, response_with(CP_STOCK_MAX_RESULTS, 0U, 0U),
               "256 results");
    check_cond(state, !response_with(CP_STOCK_MAX_RESULTS + 1U, 0U, 0U)
                   && strcmp(g_error.path, "results[256]") == 0,
               "257 results");
    check_cond(state, response_with(1U, CP_STOCK_MAX_PARTS, 0U), "512 parts");
    check_cond(state, !response_with(1U, CP_STOCK_MAX_PARTS + 1U, 0U)
                   && strcmp(g_error.path, "results[0].parts[512]") == 0,
               "513 parts");
    check_cond(state, response_with(1U, 1U, CP_STOCK_MAX_PRICES)
                   && g_check.response.parts[0].price_count
                       == CP_STOCK_MAX_PRICES, "4096 price breaks");
    check_cond(state, !response_with(1U, 1U, CP_STOCK_MAX_PRICES + 1U)
                   && strcmp(g_error.path,
                             "results[0].parts[0].price_breaks[4096]") == 0,
               "4097 price breaks");
    char id[CP_STOCK_TEXT_CAP + 1];
    for (size_t length = CP_STOCK_TEXT_CAP - 1; length <= CP_STOCK_TEXT_CAP;
         ++length) {
        for (size_t i = 0U; i < sizeof id; ++i) {
            id[i] = i < length ? 'a' : '\0';
        }
        (void)snprintf(g_text, sizeof g_text,
            REQUEST("1", "{\"manufacturer\":\"M\",\"orderable_id\":\"%s\",\"package\":\"K\",\"quantity_per_board\":1}"),
            id);
        check_cond(state, load_request(g_text)
                       == (length < (size_t)CP_STOCK_TEXT_CAP),
                   "127 and 128 bytes of text");
    }
    check_cond(state, load_request(REQUEST("4503599627370495", ITEM))
                   && g_check.request.items[0].requested
                       == UINT64_C(9007199254740990), "largest even quantity");
}

/* Verdicts */

#define ENTRY_START "{\"provider_part_id\":\"C\",\"manufacturer\":\"M\",\"orderable_id\":\"P\",\"package\":\"K\",\"stock\":"
#define ENTRY_START_Q "{\"provider_part_id\":\"E\",\"manufacturer\":\"M\",\"orderable_id\":\"Q\",\"package\":\"K\",\"stock\":"
#define PARTS_START "{" QUERY ",\"status\":\"ok\",\"parts\":["
#define PARTS_OF_Q(parts) "{\"query\":{\"manufacturer\":\"M\",\"orderable_id\":\"Q\",\"package\":\"K\"},\"status\":\"ok\",\"parts\":[" parts "]}"
#define RESPONSE_START "{\"schema\":\"copperline.stock-response.v1\",\"provider\":\"jlcpcb\",\"origin\":\"synthetic\",\"observed_at\":\"2026-12-01T12:00:00Z\",\"results\":["

/* 2026-12-01T12:00:00Z */
#define OBSERVED_AT INT64_C(1796126400)

/* Evaluate one item that needs build * 2 parts, age seconds later. */
static const CpStockFinding *evaluate(const char *request, const char *response,
                                      int64_t age)
{
    memset(&g_check, 0, sizeof g_check);
    if (!load_request(request)) {
        return NULL;
    }
    if (response != NULL) {
        g_check.has_response = load_response(response);
        if (!g_check.has_response) {
            return NULL;
        }
    }
    g_check.clock = cp_stock_clock_from(OBSERVED_AT + age, true);
    g_check.max_age_hours = 24U;
    cp_stock_evaluate(&g_check);
    return &g_check.findings[0];
}

typedef struct {
    const char *label;
    const char *request;
    const char *response;
    int64_t age;
    CpStockVerdict verdict;
    CpStockReason reason;
} VerdictCase;

#define NEED REQUEST("50", ITEM)
#define NEED_C REQUEST("50", ITEM_WITH("\"provider_part_id\":\"C\""))
#define HAVE(stock) RESPONSE(PARTS(PART("\"stock\":" stock)))
#define NEAR(id, m, p, k) "{\"provider_part_id\":\"" id "\",\"manufacturer\":\"" m "\",\"orderable_id\":\"" p "\",\"package\":\"" k "\",\"stock\":900}"
#define STATUS(status) RESPONSE("{" QUERY ",\"status\":\"" status "\"}")

static const VerdictCase verdict_cases[] = {
    {"equal", NEED, HAVE("100"), 60, CP_STOCK_SUFFICIENT, CP_STOCK_REASON_NONE},
    {"one more", NEED, HAVE("101"), 60, CP_STOCK_SUFFICIENT,
     CP_STOCK_REASON_NONE},
    {"one less", NEED, HAVE("99"), 60, CP_STOCK_INSUFFICIENT,
     CP_STOCK_REASON_NONE},
    {"one", NEED, HAVE("1"), 60, CP_STOCK_INSUFFICIENT, CP_STOCK_REASON_NONE},
    {"zero", NEED, HAVE("0"), 60, CP_STOCK_ZERO, CP_STOCK_REASON_NONE},
    {"null", NEED, HAVE("null"), 60, CP_STOCK_UNKNOWN,
     CP_STOCK_REASON_STOCK_NOT_REPORTED},
    {"age at the limit", NEED, HAVE("100"), 86400, CP_STOCK_SUFFICIENT,
     CP_STOCK_REASON_NONE},
    {"age over the limit", NEED, HAVE("100"), 86401, CP_STOCK_UNKNOWN,
     CP_STOCK_REASON_STALE},
    {"stale zero", NEED, HAVE("0"), 86401, CP_STOCK_UNKNOWN,
     CP_STOCK_REASON_STALE},
    {"inside the future tolerance", NEED, HAVE("100"), -300,
     CP_STOCK_SUFFICIENT, CP_STOCK_REASON_NONE},
    {"future", NEED, HAVE("100"), -301, CP_STOCK_UNKNOWN,
     CP_STOCK_REASON_OBSERVED_IN_FUTURE},
    {"no clock", NEED, HAVE("100"), -OBSERVED_AT - 1, CP_STOCK_UNKNOWN,
     CP_STOCK_REASON_CLOCK_UNAVAILABLE},
    {"no response", NEED, NULL, 60, CP_STOCK_UNKNOWN,
     CP_STOCK_REASON_LIVE_LOOKUP_DISABLED},
    {"no result", NEED, RESPONSE(""), 60, CP_STOCK_UNKNOWN,
     CP_STOCK_REASON_NOT_IN_RESPONSE},
    {"no parts", NEED, RESPONSE(PARTS("")), 60, CP_STOCK_UNKNOWN,
     CP_STOCK_REASON_NOT_LISTED},
    {"not found", NEED, STATUS("not_found"), 60, CP_STOCK_UNKNOWN,
     CP_STOCK_REASON_NOT_LISTED},
    {"rate limited", NEED, STATUS("rate_limited"), 60, CP_STOCK_UNKNOWN,
     CP_STOCK_REASON_RATE_LIMITED},
    {"timeout", NEED, STATUS("timeout"), 60, CP_STOCK_UNKNOWN,
     CP_STOCK_REASON_TIMEOUT},
    {"stale timeout", NEED, STATUS("timeout"), 86401, CP_STOCK_UNKNOWN,
     CP_STOCK_REASON_TIMEOUT},
    {"unavailable", NEED, STATUS("unavailable"), 60, CP_STOCK_UNKNOWN,
     CP_STOCK_REASON_UNAVAILABLE},
    {"unauthorized", NEED, STATUS("unauthorized"), 60, CP_STOCK_UNKNOWN,
     CP_STOCK_REASON_UNAUTHORIZED},
    {"letter case", NEED, RESPONSE(PARTS(NEAR("C", "M", "p", "K"))), 60,
     CP_STOCK_UNKNOWN, CP_STOCK_REASON_NO_EXACT_MATCH},
    {"longer part", NEED, RESPONSE(PARTS(NEAR("C", "M", "PX", "K"))), 60,
     CP_STOCK_UNKNOWN, CP_STOCK_REASON_NO_EXACT_MATCH},
    {"other package", NEED, RESPONSE(PARTS(NEAR("C", "M", "P", "K1"))), 60,
     CP_STOCK_UNKNOWN, CP_STOCK_REASON_NO_EXACT_MATCH},
    {"other maker", NEED, RESPONSE(PARTS(NEAR("C", "M ", "P", "K"))), 60,
     CP_STOCK_UNKNOWN, CP_STOCK_REASON_NO_EXACT_MATCH},
    {"other provider part", NEED_C, RESPONSE(PARTS(NEAR("D", "M", "P", "K"))),
     60, CP_STOCK_UNKNOWN, CP_STOCK_REASON_NO_EXACT_MATCH},
    {"two exact parts", NEED,
     RESPONSE(PARTS(NEAR("C", "M", "P", "K") "," NEAR("D", "M", "P", "K"))), 60,
     CP_STOCK_UNKNOWN, CP_STOCK_REASON_AMBIGUOUS_MATCH},
    {"provider part selects one", NEED_C,
     RESPONSE(PARTS(NEAR("C", "M", "P", "K") "," NEAR("D", "M", "P", "K"))), 60,
     CP_STOCK_SUFFICIENT, CP_STOCK_REASON_NONE},
    {"provider part repeated", NEED_C,
     RESPONSE(PARTS(NEAR("C", "M", "P", "K") "," NEAR("C", "M", "P", "K"))), 60,
     CP_STOCK_UNKNOWN, CP_STOCK_REASON_AMBIGUOUS_MATCH},
    {"two results", NEED,
     RESPONSE(PARTS(PART("\"stock\":100")) "," PARTS("")), 60,
     CP_STOCK_UNKNOWN, CP_STOCK_REASON_AMBIGUOUS_MATCH}};

static void test_verdicts(TestState *state)
{
    for (size_t i = 0U; i < sizeof verdict_cases / sizeof verdict_cases[0];
         ++i) {
        const VerdictCase *c = &verdict_cases[i];
        const CpStockFinding *f = evaluate(c->request, c->response, c->age);
        check_cond(state, f != NULL && f->verdict == c->verdict
                       && f->reason == c->reason
                       && g_check.counts[c->verdict] == 1U
                       && cp_stock_passed(&g_check)
                           == (c->verdict == CP_STOCK_SUFFICIENT), c->label);
    }
    const CpStockFinding *stale = evaluate(NEED, HAVE("100"), 86401);
    check_cond(state, stale != NULL && stale->part != NULL
                   && stale->part->stock == 100U,
               "a stale observation keeps the observed stock");
    check_cond(state, !cp_stock_passed(NULL), "null check");
    memset(&g_check, 0, sizeof g_check);
    check_cond(state, !cp_stock_passed(&g_check), "a check that did not run");
    cp_stock_evaluate(&g_check);
    check_cond(state, !cp_stock_passed(&g_check), "a check without items");
    cp_stock_evaluate(NULL);
}

/* No status, age, number or number of parts gives a pass without one fresh,
 * exact and sufficient number. The rule here does not use the engine. */
static void test_no_false_pass(TestState *state)
{
    static const char *const statuses[] = {"ok", "not_found", "rate_limited",
        "timeout", "unavailable", "unauthorized"};
    static const int64_t ages[] = {-90000, -301, -300, 0, 86400, 86401, 900000};
    static const char *const stocks[] = {"null", "0", "99", "100", "5000"};
    size_t passes = 0U;
    size_t count = 0U;
    bool same = true;
    for (size_t at = 0U; at < 6U * 7U * 5U * 3U; ++at) {
        size_t status = at % 6U;
        size_t age = at / 6U % 7U;
        size_t stock = at / 42U % 5U;
        size_t copies = at / 210U;
        char parts[512] = {0};
        for (size_t i = 0U; status == 0U && i < copies; ++i) {
            size_t used = strlen(parts);
            (void)snprintf(&parts[used], sizeof parts - used, "%s%s%s%s",
                i == 0U ? "" : ",",
                "{\"provider_part_id\":\"C\",\"manufacturer\":\"M\",\"orderable_id\":\"P\",\"package\":\"K\",\"stock\":",
                stocks[stock], "}");
        }
        (void)snprintf(g_other, sizeof g_other, "%s%s%s%s%s%s",
            "{\"schema\":\"copperline.stock-response.v1\",\"provider\":\"jlcpcb\",\"origin\":\"synthetic\",\"observed_at\":\"2026-12-01T12:00:00Z\",\"results\":[{"
            QUERY ",\"status\":\"", statuses[status],
            status == 0U ? "\",\"parts\":[" : "\"", parts,
            status == 0U ? "]" : "", "}]}");
        const CpStockFinding *f = evaluate(NEED, g_other, ages[age]);
        bool expected = (bool)(status == 0U && copies == 1U && stock >= 3U
                               && age >= 2U && age <= 4U);
        same = (bool)(same && f != NULL
                      && cp_stock_passed(&g_check) == expected
                      && (f->verdict == CP_STOCK_SUFFICIENT) == expected);
        passes += cp_stock_passed(&g_check) ? 1U : 0U;
        count++;
    }
    check_cond(state, same && count == 630U && passes == 6U,
               "only fresh, exact and sufficient stock passes");
}

#define SECOND "{\"manufacturer\":\"M\",\"orderable_id\":\"Q\",\"package\":\"K\",\"quantity_per_board\":1}"
#define SECOND_RESULT(id) "{\"query\":{\"manufacturer\":\"M\",\"orderable_id\":\"Q\",\"package\":\"K\"},\"status\":\"ok\",\"parts\":[" NEAR(id, "M", "Q", "K") "]}"

static void test_two_items(TestState *state)
{
    const CpStockFinding *f = evaluate(REQUEST("50", ITEM "," SECOND),
        RESPONSE(PARTS(PART("\"stock\":100")) "," SECOND_RESULT("D")), 60);
    check_cond(state, f != NULL && cp_stock_passed(&g_check)
                   && g_check.counts[CP_STOCK_SUFFICIENT] == 2U,
               "two sufficient items");
    f = evaluate(REQUEST("50", ITEM "," SECOND),
        RESPONSE(PARTS(PART("\"stock\":100")) "," SECOND_RESULT("C")), 60);
    check_cond(state, f != NULL && !cp_stock_passed(&g_check)
                   && f[0].reason == CP_STOCK_REASON_SHARED_PROVIDER_PART
                   && f[1].reason == CP_STOCK_REASON_SHARED_PROVIDER_PART,
               "one provider part does not count for two items");
    f = evaluate(REQUEST("50", ITEM "," SECOND),
                 RESPONSE(PARTS(PART("\"stock\":100"))), 60);
    check_cond(state, f != NULL && !cp_stock_passed(&g_check)
                   && f[0].verdict == CP_STOCK_SUFFICIENT
                   && f[1].reason == CP_STOCK_REASON_NOT_IN_RESPONSE,
               "one unknown item blocks the pass");
    f = evaluate(NEED, RESPONSE(PARTS(PART("\"stock\":100")) ","
                                SECOND_RESULT("D")), 60);
    check_cond(state, f != NULL && cp_stock_passed(&g_check)
                   && g_check.results_not_requested == 1U,
               "a result that was not requested is counted");
}

static bool report_has(const char *text)
{
    return (bool)(strstr(g_report, text) != NULL);
}

static bool write_report(void)
{
    CpSink sink;
    cp_sink_buffer(&sink, g_report, sizeof g_report - 1U);
    bool ok = cp_stock_report_write_sink(&g_check, &sink);
    if (!ok || cp_sink_overflowed(&sink)) {
        return false;
    }
    g_report[sink.len] = '\0';
    return true;
}

/* A second entry in the response. at is its place: 0 the result of the item, 1 a
 * result that was not requested, 2 the result of the other item. */
#define ENTRY(id, p, k, stock) "{\"provider_part_id\":\"" id "\",\"manufacturer\":\"M\",\"orderable_id\":\"" p "\",\"package\":\"" k "\",\"stock\":" stock "}"

static const CpStockFinding *with_second_entry(const char *entry, size_t at,
                                               bool first, bool stated)
{
    const char *main_entry = ENTRY("C", "P", "K", "5000");
    bool swap = (bool)(first && at == 0U);
    char own[512] = {0};
    char extra[512] = {0};
    char other[512] = {0};
    (void)snprintf(own, sizeof own, "{" QUERY ",\"status\":\"ok\",\"parts\":[%s%s%s]}",
                   swap ? entry : main_entry, at == 0U ? "," : "",
                   swap ? main_entry : (at == 0U ? entry : ""));
    (void)snprintf(extra, sizeof extra, "{\"query\":{\"manufacturer\":\"M\",\"orderable_id\":\"P-T\",\"package\":\"K\"},\"status\":\"ok\",\"parts\":[%s]}",
                   at == 1U ? entry : "");
    (void)snprintf(other, sizeof other, "{\"query\":{\"manufacturer\":\"M\",\"orderable_id\":\"Q\",\"package\":\"K\"},\"status\":\"ok\",\"parts\":[%s%s" ENTRY("E", "Q", "K", "9000") "]}",
                   at == 2U ? entry : "", at == 2U ? "," : "");
    (void)snprintf(g_other, sizeof g_other, RESPONSE("%s,%s,%s"),
                   first ? extra : own, first ? other : extra,
                   first ? own : other);
    return evaluate(stated ? REQUEST("50", ITEM_WITH("\"provider_part_id\":\"C\"") "," SECOND)
                           : REQUEST("50", ITEM "," SECOND), g_other, 60);
}

/* A response that contradicts itself about the matched part never passes. Vary
 * the place and the order of the second entry, what differs, and whether the
 * request states the provider part. */
static void test_conflicting_parts(TestState *state)
{
    static const char conflict[] = "conflicting_parts";
    static const char ambiguous[] = "ambiguous_match";
    /* The reason in the same result, then in another one. The last two columns
     * are for a request with provider_part_id. */
    static const struct {
        const char *label;
        const char *entry;
        const char *reasons[4];
    } cases[] = {
        {"other stock", ENTRY("C", "P", "K", "0"),
         {ambiguous, conflict, ambiguous, conflict}},
        {"one more in stock", ENTRY("C", "P", "K", "5001"),
         {ambiguous, conflict, ambiguous, conflict}},
        {"null stock", ENTRY("C", "P", "K", "null"),
         {ambiguous, conflict, ambiguous, conflict}},
        {"other package", ENTRY("C", "P", "K1", "0"),
         {conflict, conflict, conflict, conflict}},
        {"other package, same stock", ENTRY("C", "P", "K1", "5000"),
         {conflict, conflict, conflict, conflict}},
        {"other orderable ID", ENTRY("C", "P-T", "K", "5000"),
         {conflict, conflict, conflict, conflict}},
        {"second provider part", ENTRY("D", "P", "K", "5000"),
         {ambiguous, conflict, "", ""}},
        {"second provider part without stock", ENTRY("D", "P", "K", "0"),
         {ambiguous, conflict, "", ""}},
        {"the same entry again", ENTRY("C", "P", "K", "5000"),
         {ambiguous, "", ambiguous, ""}},
        {"another part", ENTRY("D", "P-T", "K", "0"), {"", "", "", ""}}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        for (size_t at = 0U; at < 12U; ++at) {
            size_t place = at % 3U;
            bool first = (bool)(at / 3U % 2U == 1U);
            bool stated = at >= 6U;
            const char *reason = cases[i].reasons[(stated ? 2U : 0U)
                                                  + (place == 0U ? 0U : 1U)];
            const CpStockFinding *f = with_second_entry(cases[i].entry, place,
                                                        first, stated);
            bool pass = (bool)(reason[0] == '\0');
            char label[96];
            (void)snprintf(label, sizeof label, "%s, place %u%s%s",
                           cases[i].label, (unsigned)place,
                           first ? ", first" : "", stated ? ", stated" : "");
            check_cond(state, f != NULL
                           && strcmp(cp_stock_reason_name(f[0].reason), reason)
                               == 0
                           && f[0].verdict == (pass ? CP_STOCK_SUFFICIENT
                                                    : CP_STOCK_UNKNOWN)
                           && f[1].verdict == CP_STOCK_SUFFICIENT
                           && cp_stock_passed(&g_check) == pass, label);
        }
    }
    const CpStockFinding *f = evaluate(NEED,
        RESPONSE(PARTS(ENTRY("C", "P", "K", "null") ","
                       ENTRY("C", "P", "K1", "null"))), 86401);
    check_cond(state, f != NULL
                   && strcmp(cp_stock_reason_name(f->reason), conflict) == 0,
               "a conflict comes before the stock and the time");
    static const char *const unstated[] = {
        RESPONSE(PARTS(ENTRY("C", "P", "K", "null")) ","
                 PARTS_OF_Q(ENTRY("C", "P", "K", "0"))),
        RESPONSE(PARTS(ENTRY("C", "P", "K", "0")) ","
                 PARTS_OF_Q(ENTRY("C", "P", "K", "null")))};
    for (size_t i = 0U; i < 2U; ++i) {
        f = evaluate(NEED, unstated[i], 60);
        check_cond(state, f != NULL
                       && strcmp(cp_stock_reason_name(f->reason), conflict)
                           == 0, "no number and zero are different");
    }
    f = evaluate(NEED,
        RESPONSE(PARTS(ENTRY("C", "P", "K", "null")) ","
                 PARTS_OF_Q(ENTRY("C", "P", "K", "null"))), 60);
    check_cond(state, f != NULL
                   && f->reason == CP_STOCK_REASON_STOCK_NOT_REPORTED,
               "two equal entries without a number do not conflict");
}

/* A known shortage stays the outcome if another item is unknown. */
static void test_shortage_with_unknown(TestState *state)
{
    static const char *const stocks[] = {"0", "49"};
    static const char *const statuses[] = {"timeout", "rate_limited",
        "unavailable", "unauthorized", "not_found"};
    for (size_t at = 0U; at < 2U * 5U * 2U; ++at) {
        const char *stock = stocks[at % 2U];
        bool last = at >= 10U;
        (void)snprintf(g_other, sizeof g_other,
            RESPONSE("{" QUERY ",\"status\":\"%s\"%s%s%s},{\"query\":{\"manufacturer\":\"M\",\"orderable_id\":\"Q\",\"package\":\"K\"},\"status\":\"%s\"%s%s%s}"),
            last ? statuses[at / 2U % 5U] : "ok",
            last ? "" : ",\"parts\":[" ENTRY_START, last ? "" : stock,
            last ? "" : "}]",
            last ? "ok" : statuses[at / 2U % 5U],
            last ? ",\"parts\":[" ENTRY_START_Q : "", last ? stock : "",
            last ? "}]" : "");
        const CpStockFinding *f = evaluate(REQUEST("50", ITEM "," SECOND),
                                           g_other, 60);
        CpStockVerdict known = at % 2U == 0U ? CP_STOCK_ZERO
                                             : CP_STOCK_INSUFFICIENT;
        check_cond(state, f != NULL && f[last ? 1 : 0].verdict == known
                       && f[last ? 0 : 1].verdict == CP_STOCK_UNKNOWN
                       && !cp_stock_passed(&g_check) && write_report()
                       && report_has("\"outcome\":\"insufficient\"")
                       && report_has("\"ok\":false")
                       && report_has("\"complete\":false")
                       && report_has("less stock than requested"),
                   "a shortage with an unknown item");
    }
}

static void test_price_breaks(TestState *state)
{
    static const char response[] = BREAKS("{\"min_quantity\":10,\"unit_price\":\"3\"},{\"min_quantity\":100,\"unit_price\":\"2\"},{\"min_quantity\":102,\"unit_price\":\"1\"}");
    static const struct {
        const char *request;
        const char *price;
    } cases[] = {{REQUEST("4", ITEM), NULL}, {REQUEST("5", ITEM), "3"},
                 {REQUEST("49", ITEM), "3"}, {REQUEST("50", ITEM), "2"},
                 {REQUEST("51", ITEM), "1"}, {REQUEST("5000", ITEM), "1"}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const CpStockFinding *f = evaluate(cases[i].request, response, 60);
        bool same = false;
        if (f != NULL && f->price != NULL && cases[i].price != NULL) {
            same = (bool)(strcmp(f->price->unit_price, cases[i].price) == 0);
        } else if (f != NULL) {
            same = (bool)(f->price == NULL && cases[i].price == NULL);
        }
        check_cond(state, same, "price break of the requested quantity");
    }
}

/* Report and run */

static void test_report(TestState *state)
{
    (void)evaluate(NEED, HAVE("100"), 60);
    check_cond(state, write_report() && report_has("\"available_stock\":100")
                   && !report_has("currency") && !report_has("price_break")
                   && !report_has("assembly_type")
                   && !report_has("retry_after_s"),
               "absent values are not in the report");
    (void)evaluate(NEED, HAVE("100"), -OBSERVED_AT - 1);
    check_cond(state, write_report() && report_has("\"as_of\":null")
                   && report_has("\"reason\":\"clock_unavailable\"")
                   && report_has("\"age_s\":null") && report_has("\"ok\":false"),
               "a failed clock is in the report");
    check_cond(state, !cp_stock_report_write_sink(NULL, NULL), "null report");
    check_cond(state, strcmp(cp_stock_verdict_name((CpStockVerdict)99),
                             "unknown") == 0
                   && strcmp(cp_stock_freshness_name((CpStockFreshness)99),
                             "unknown") == 0
                   && cp_stock_reason_name((CpStockReason)99)[0] == '\0'
                   && cp_stock_origin_name((CpStockOrigin)99)[0] == '\0',
               "names out of range");
}

static bool summary_has(const char *text)
{
    const char *start = strstr(g_report, "\"summary\":\"");
    const char *end = start == NULL ? NULL : strchr(&start[11], '"');
    const char *found = start == NULL ? NULL : strstr(start, text);
    return (bool)(end != NULL && found != NULL && found < end);
}

/* The one line of the summary says so if the time or the data is not current
 * provider data, for each outcome. The outcome does not change. */
static void test_summary(TestState *state)
{
    static const char *const outcomes[] = {"sufficient stock",
        "less stock", "less stock", "is unknown"};
    static const char *const stocks[] = {"100", "99", "0", "null"};
    static const CpStockOrigin origins[] = {CP_STOCK_ORIGIN_PROVIDER_API,
        CP_STOCK_ORIGIN_MANUAL_ENTRY, CP_STOCK_ORIGIN_SYNTHETIC};
    for (size_t at = 0U; at < 4U * 3U * 2U; ++at) {
        size_t stock = at % 4U;
        size_t origin = at / 4U % 3U;
        bool stated = at >= 12U;
        (void)snprintf(g_other, sizeof g_other, "%s%s%s",
            RESPONSE_START PARTS_START ENTRY_START, stocks[stock], "}]}]}");
        const CpStockFinding *f = evaluate(NEED, g_other, 60);
        g_check.response.origin = origins[origin];
        g_check.clock.from_argument = stated;
        check_cond(state, f != NULL && write_report()
                       && cp_stock_passed(&g_check) == (stock == 0U)
                       && summary_has(outcomes[stock])
                       && summary_has("synthetic") == (origin == 2U)
                       && summary_has("manual entry") == (origin == 1U)
                       && summary_has("--as-of") == stated,
                   "the summary names the source of the data and the time");
    }
    (void)evaluate(NEED, NULL, 60);
    check_cond(state, write_report() && summary_has("--as-of")
                   && !summary_has("synthetic") && !summary_has("manual"),
               "summary without a response");
    memset(&g_check, 0, sizeof g_check);
    check_cond(state, write_report()
                   && report_has("\"summary\":\"The stock check did not run.\""),
               "summary without a check");
}

static void test_run(TestState *state)
{
    CpStockCheckRequest request = {"fixtures/stock/request.json",
        "fixtures/stock/sufficient.json", 24U,
        cp_stock_clock_from(OBSERVED_AT + 60, true)};
    check_cond(state, cp_stock_check_run(&request, &g_work, &g_check)
                   == CP_STATUS_OK && cp_stock_passed(&g_check),
               "sufficient fixture");
    request.response_path = NULL;
    check_cond(state, cp_stock_check_run(&request, &g_work, &g_check)
                   == CP_STATUS_GATE && !g_check.has_response
                   && g_check.counts[CP_STOCK_UNKNOWN] == 2U,
               "disabled live lookup");
    request.request_path = "fixtures/stock";
    check_cond(state, cp_stock_check_run(&request, &g_work, &g_check)
                   == CP_STATUS_INPUT && !cp_stock_passed(&g_check),
               "directory as request");
    request.request_path = NULL;
    check_cond(state, cp_stock_check_run(&request, &g_work, &g_check)
                   == CP_STATUS_INTERNAL, "no request path");
    check_cond(state, cp_stock_check_run(NULL, &g_work, &g_check)
                   == CP_STATUS_INTERNAL, "no request");
    CpStockLiveState live = cp_stock_live_state();
    g_check.response.result_count = 1U;
    check_cond(state, !live.enabled && !live.contract_verified
                   && !cp_stock_live_lookup(&g_check.request,
                                            &g_check.response)
                   && g_check.response.result_count == 0U
                   && !cp_stock_live_lookup(NULL, NULL),
               "the live adapter gives no answer");
    check_cond(state, !cp_stock_request_load(NULL, 0U, &g_tree,
                                             &g_check.request, &g_error)
                   && !cp_stock_response_load("{}", 2U, NULL,
                                              &g_check.response, &g_error),
               "null loader arguments");
}

/* A stream that refuses each write gives exit status 1, also when the check
 * passes. */
static void test_output_failure(TestState *state)
{
    static const char path[] = "fixtures/stock/request.json";
    static char words[8][40] = {"copperline", "check", "stock",
        "fixtures/stock/request.json", "--response",
        "fixtures/stock/sufficient.json", "--as-of", "2026-12-01T13:00:00Z"};
    static char help[] = "--help";
    char *full[8] = {NULL};
    for (size_t i = 0U; i < 8U; ++i) {
        full[i] = words[i];
    }
    char *help_words[4] = {words[0], words[1], words[2], help};
    static const int counts[] = {8, 4, 3};
    for (size_t i = 0U; i < 3U; ++i) {
        FILE *out = fopen(path, "rb");
        int status = out == NULL ? -1
            : cp_stock_cli_run(counts[i], i == 1U ? help_words : full, out);
        check_cond(state, status == (int)CP_STATUS_INTERNAL,
                   "a refused write is an internal error");
        if (out != NULL) {
            (void)fclose(out);
        }
    }
    check_cond(state, cp_stock_cli_run(8, NULL, stdout) == 1
                   && cp_stock_cli_run(8, full, NULL) == 1,
               "null command arguments");
}

int main(void)
{
    TestState state = {0, 0};
    test_time_values(&state);
    test_time_calendar(&state);
    test_clock(&state);
    test_bad_requests(&state);
    test_references(&state);
    test_characters(&state);
    test_text_fields(&state);
    test_bad_responses(&state);
    test_prices(&state);
    test_limits(&state);
    test_verdicts(&state);
    test_no_false_pass(&state);
    test_two_items(&state);
    test_conflicting_parts(&state);
    test_shortage_with_unknown(&state);
    test_price_breaks(&state);
    test_report(&state);
    test_summary(&state);
    test_run(&state);
    test_output_failure(&state);
    if (state.failures != 0) {
        (void)fprintf(stderr, "%d of %d checks failed\n", state.failures,
                      state.checks);
        return 1;
    }
    (void)printf("PASS stock (%d checks)\n", state.checks);
    return 0;
}
