#ifndef _WIN32
#define _XOPEN_SOURCE 700 // NOLINT(bugprone-reserved-identifier,cert-dcl37-c,cert-dcl51-cpp)
#include <unistd.h>
#endif
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "../src/decision.h"
#include "../src/platform/platform.h"
#include "../src/text.h"
#include "../src/tx_run.h"

/* The records and the history of the decisions. The program
 * copperline-decision-fault-tests has the same source with the test faults: it
 * stops the addition of a record at each step. */

#define DIGEST_A "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
#define DIGEST_B "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
#define ROW "REQ-1/nominal/ngspice:dc-load"
/* The fake proof accepts each record with this name. */
#define TRUSTED "Trusted Tester"

enum { TEXT_CAP = CP_DECISION_BYTES + 1, PARTS = 14, LIST = 64 };

static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static unsigned proof_calls; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpDecisionLog history; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpDecision record; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpDecision result; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpError error; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char text[TEXT_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char again[TEXT_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char names[LIST][CP_NAME_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char directory[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

/* The members of a waiver in the order of the writer. */
static const char *const parts[PARTS] = {
    "\"schema\":\"copperline.decision.v1\"", "\"sequence\":2",
    "\"previous\":\"" DIGEST_B "\"", "\"review\":\"amp.review.json\"",
    "\"action\":\"waive\"", "\"stage\":\"schematic\"",
    "\"manifest\":\"" DIGEST_A "\"",
    "\"targets\":[{\"id\":\"" ROW "\",\"digest\":\"" DIGEST_A "\"}]",
    "\"original\":{\"state\":\"fail\",\"reason\":\"above_max\","
        "\"expected\":\"4.75..5.25 V\",\"measured\":\"5.31 V\"}",
    "\"reviewer\":\"R. Example\"", "\"date\":\"2026-12-23\"",
    "\"reason\":\"Only \\\"R1\\\" is hot\"", "\"risk\":\"5 \xC2\xB5" "A more\"",
    "\"expires\":\"2027-06-30\""};

static void check(bool condition, const char *label, const char *detail)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s\n", label, detail) < 0) {
            failures++;
        }
    }
}

/* Records */

static void fill(CpDecision *d, CpDecisionAction action, const char *id)
{
    cp_zero_bytes(d, sizeof *d);
    d->sequence = 1U;
    d->action = action;
    d->target_count = 1U;
    bool good = (bool)(cp_copy(d->review, sizeof d->review, "amp.review.json")
        && cp_copy(d->manifest, sizeof d->manifest, DIGEST_A)
        && cp_copy(d->targets[0].id, sizeof d->targets[0].id, id)
        && cp_copy(d->targets[0].digest, CP_SHA256_CAP, DIGEST_A)
        && cp_copy(d->reviewer, sizeof d->reviewer, "R. Example")
        && cp_copy(d->date, sizeof d->date, "2026-12-23"));
    if (action != CP_DECISION_APPROVE) {
        good = (bool)(good && cp_copy(d->reason, sizeof d->reason, "Because"));
    }
    if (action == CP_DECISION_WAIVE) {
        good = (bool)(good && cp_copy(d->risk, sizeof d->risk, "Hot")
            && cp_copy(d->expires, sizeof d->expires, "revision")
            && cp_copy(d->original.state, sizeof d->original.state,
                       "not_checked"));
    }
    check(good, "fill", id);
}

static bool writes(const CpDecision *d)
{
    size_t length = 0U;
    cp_error_clear(&error);
    return cp_decision_write(d, text, sizeof text, &length, &error);
}

static void test_round_trip(void)
{
    for (unsigned a = 0U; a <= (unsigned)CP_DECISION_REOPEN; ++a) {
        const char *name = cp_decision_action_name((CpDecisionAction)a);
        size_t length = 0U;
        size_t other = 0U;
        fill(&record, (CpDecisionAction)a, "part-u1");
        if (a != (unsigned)CP_DECISION_WAIVE) {
            record.target_count = 2U;
            (void)cp_copy(record.targets[1].id, CP_DECISION_ID_CAP, "schematic");
            (void)cp_copy(record.targets[1].digest, CP_SHA256_CAP, DIGEST_B);
        }
        const bool good = (bool)(cp_decision_write(&record, text, sizeof text,
                                                   &length, &error)
            && cp_decision_parse(text, length, &result, &error)
            && cp_decision_write(&result, again, sizeof again, &other, &error));
        check((bool)(good && length == other && length > 0U
                     && memcmp(text, again, length) == 0
                     && text[length - 1U] == '\n' && result.sequence == 1U
                     && result.action == (CpDecisionAction)a
                     && result.target_count == record.target_count
                     && cp_text_is(result.reviewer, "R. Example")
                     && cp_text_is(result.expires, record.expires)
                     && cp_text_is(result.original.state,
                                   record.original.state)
                     && cp_text_is(result.targets[1].id,
                                   record.targets[1].id)),
              "round trip", name);
        check((bool)(!cp_decision_write(&record, text, length - 1U, &other,
                                        &error)
                     && cp_decision_write(&record, text, length, &other,
                                          &error)), "exact buffer", name);
    }
}

/* Join the members. skip is left out, and twice is there two times. */
static size_t join(size_t skip, size_t twice, const char *extra) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpText out;
    cp_text_init(&out, text, sizeof text);
    cp_text_char(&out, '{');
    for (size_t i = 0U; i < (size_t)PARTS; ++i) {
        for (size_t n = i == skip ? 1U : 0U; n < (i == twice ? 2U : 1U); ++n) {
            cp_text_add(&out, out.len > 1U ? "," : "");
            cp_text_add(&out, parts[i]);
        }
    }
    cp_text_add(&out, extra);
    cp_text_add(&out, "}\n");
    check((bool)!out.failed, "join", extra);
    return out.len;
}

static bool parses(size_t length)
{
    cp_error_clear(&error);
    const bool good = cp_decision_parse(text, length, &result, &error);
    check((bool)(good || (cp_text_is(error.reason, "invalid_decision")
                          && result.target_count == 0U
                          && result.review[0] == '\0')), "refusal", text);
    return good;
}

static void test_members(void)
{
    size_t other = 0U;
    const size_t length = join(PARTS, PARTS, "");
    check((bool)(parses(length) && result.sequence == 2U
                 && result.action == CP_DECISION_WAIVE
                 && cp_text_is(result.reason, "Only \"R1\" is hot")
                 && cp_text_is(result.original.measured, "5.31 V")
                 && cp_decision_write(&result, again, sizeof again, &other,
                                      &error)
                 && other == length && memcmp(text, again, length) == 0),
          "members", "exact bytes");
    for (size_t i = 0U; i < (size_t)PARTS; ++i) {
        check((bool)!parses(join(i, PARTS, "")), "missing member", parts[i]);
        check((bool)!parses(join(PARTS, i, "")), "repeated member", parts[i]);
        /* The order of the members has no meaning. */
        const size_t moved = join(i, PARTS, "");
        CpText out;
        cp_text_init(&out, again, sizeof again);
        cp_text_char(&out, '{');
        cp_text_add(&out, parts[i]);
        cp_text_char(&out, ',');
        for (size_t n = 1U; n < moved; ++n) {
            cp_text_char(&out, text[n]);
        }
        check((bool)(cp_copy(text, sizeof text, again) && parses(out.len)),
              "moved member", parts[i]);
    }
    check((bool)!parses(join(PARTS, PARTS, ",\"state\":\"approved\"")),
          "unknown member", "state");
    check((bool)!parses(join(PARTS, PARTS, ",\"proved\":true")),
          "unknown member", "proved");
}

static void refuse_edit(const char *from, const char *to) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpText out;
    (void)join(PARTS, PARTS, "");
    const char *at = strstr(text, from);
    check((bool)(at != NULL), "edit", from);
    if (at == NULL) {
        return;
    }
    cp_text_init(&out, again, sizeof again);
    for (const char *p = text; p < at; ++p) {
        cp_text_char(&out, *p);
    }
    cp_text_add(&out, to);
    cp_text_add(&out, at + strlen(from));
    check((bool)(!out.failed && cp_copy(text, sizeof text, again)
                 && !parses(out.len)), "edit", to);
}

static void test_edits(void)
{
    static const char *const edits[][2] = {
        {"decision.v1", "decision.v2"}, {"\"schematic\"", "\"production\""},
        {"\"waive\"", "\"approved\""}, {"\"waive\"", "\"approve\""},
        {"\"waive\"", "\"reject\""}, {"\"waive\"", "\"reopen\""},
        {":2,", ":0,"}, {":2,", ":1,"}, {":2,", ":1000,"}, {":2,", ":2.0,"},
        {":2,", ":-2,"}, {":2,", ":\"2\","},
        {"\"previous\":\"b", "\"previous\":\"B"},
        {"\"previous\":\"b", "\"previous\":\""},
        {"\"manifest\":\"a", "\"manifest\":\"g"},
        {"\"manifest\":\"a", "\"manifest\":\"aa"},
        {"\"digest\":\"a", "\"digest\":\""}, {ROW, ""}, {ROW, " "},
        {ROW, "a\\u0000b"}, {ROW, "a\\u000ab"}, {ROW, "a\\u009bb"},
        {"amp.review.json", ".review.json"}, {"amp.review.json", "amp.json"},
        {"amp.review.json", "a/amp.review.json"},
        {"amp.review.json", "../amp.review.json"},
        {"\"id\"", "\"name\""}, {"\"id\":", "\"id\":\"x\",\"id\":"},
        {"{\"id\"", "{\"note\":\"x\",\"id\""},
        {"[{", "[["}, {"}]", "},7]"}, {"\"fail\"", "\"pass\""},
        {"\"fail\"", "\"waived\""}, {"\"fail\"", "\"not_applicable\""},
        {"\"fail\"", "\"\""}, {"\"state\":\"fail\",", ""},
        {",\"measured\":\"5.31 V\"", ""},
        {"\"measured\"", "\"value\""},
        {"\"5.31 V\"", "\"5.31 V\",\"state\":\"fail\""},
        {"\"5.31 V\"", "5.31"}, {"\"5.31 V\"", "null"},
        {"\"R. Example\"", "\"\""}, {"\"R. Example\"", "\"  \""},
        {"\"R. Example\"", "\"\xFF\""}, {"\"R. Example\"", "null"},
        {"2026-12-23", "2026-02-29"}, {"2026-12-23", ""},
        {"Only", "\\u0007"}, {"Only \\\"R1\\\" is hot", ""},
        {"5 \xC2\xB5" "A more", ""}, {"2027-06-30", ""},
        {"2027-06-30", "never"}, {"2027-06-30", "Revision"},
        {"2027-06-30", "2027-06-31"}, {"}\n", "} {}\n"}, {"}\n", "\n"},
        {"{\"schema\"", "[\"schema\""}};
    for (size_t i = 0U; i < sizeof edits / sizeof edits[0]; ++i) {
        refuse_edit(edits[i][0], edits[i][1]);
    }
    const size_t length = join(PARTS, PARTS, "");
    for (size_t i = 0U; i + 1U < length; ++i) {
        check((bool)!parses(i), "cut record", "each length");
    }
}

/* Only a waiver has an original result, also not one with empty texts. */
static void test_original(void)
{
    size_t length = 0U;
    CpText out;
    fill(&record, CP_DECISION_APPROVE, "part-u1");
    check(cp_decision_write(&record, again, sizeof again, &length, &error),
          "original", "write");
    again[length] = '\0';
    const char *at = strstr(again, "null");
    check((bool)(at != NULL), "original", again);
    if (at == NULL) {
        return;
    }
    cp_text_init(&out, text, sizeof text);
    for (const char *p = again; p < at; ++p) {
        cp_text_char(&out, *p);
    }
    cp_text_add(&out, "{\"state\":\"\",\"reason\":\"\",\"expected\":\"\",\"measured\":\"\"}");
    cp_text_add(&out, at + 4);
    check((bool)(!out.failed && !parses(out.len)), "original", text);
}

/* The longest text of each member is accepted, and one more byte is not. */
static void test_lengths(void)
{
    const struct {
        const char *from;
        size_t cap;
    } items[] = {{ROW, CP_DECISION_ID_CAP}, {"above_max", 48U},
        {"4.75..5.25 V", 96U}, {"5.31 V", 96U},
        {"R. Example", CP_DECISION_PERSON_CAP},
        {"Only \\\"R1\\\" is hot", CP_DECISION_TEXT_CAP},
        {"5 \xC2\xB5" "A more", CP_DECISION_TEXT_CAP}};
    static char value[CP_DECISION_TEXT_CAP + 1];
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        CpText out;
        cp_text_init(&out, value, sizeof value);
        for (size_t n = 0U; n < items[i].cap; ++n) {
            cp_text_char(&out, 'x');
        }
        refuse_edit(items[i].from, value);
        (void)join(PARTS, PARTS, "");
        const char *at = strstr(text, items[i].from);
        cp_text_init(&out, again, sizeof again);
        for (const char *p = text; at != NULL && p < at; ++p) {
            cp_text_char(&out, *p);
        }
        cp_text_add(&out, &value[1]);
        cp_text_add(&out, at == NULL ? "" : at + strlen(items[i].from));
        check((bool)(cp_copy(text, sizeof text, again) && parses(out.len)),
              "longest text", items[i].from);
    }
}

/* The writer refuses the same records as the reader. */
static void test_rules(void)
{
    char id[8] = "i00";
    fill(&record, CP_DECISION_APPROVE, "part-u1");
    record.target_count = 0U;
    check((bool)!writes(&record), "rule", "approve without a target");
    record.target_count = (size_t)CP_DECISION_TARGETS;
    for (size_t i = 0U; i < (size_t)CP_DECISION_TARGETS; ++i) {
        id[1] = (char)('0' + (int)(i / 10U));
        id[2] = (char)('0' + (int)(i % 10U));
        (void)cp_copy(record.targets[i].id, CP_DECISION_ID_CAP, id);
        (void)cp_copy(record.targets[i].digest, CP_SHA256_CAP, DIGEST_A);
    }
    size_t length = 0U;
    check((bool)(cp_decision_write(&record, text, sizeof text, &length, &error)
                 && cp_decision_parse(text, length, &result, &error)
                 && result.target_count == (size_t)CP_DECISION_TARGETS),
          "rule", "64 targets");
    record.target_count++;
    check((bool)!writes(&record), "rule", "65 targets");
    record.target_count--;
    (void)cp_copy(record.targets[63].id, CP_DECISION_ID_CAP, "i00");
    check((bool)!writes(&record), "rule", "repeated target");
    fill(&record, CP_DECISION_WAIVE, ROW);
    record.target_count = 2U;
    record.targets[1] = record.targets[0];
    (void)cp_copy(record.targets[1].id, CP_DECISION_ID_CAP, "REQ-2/a/b");
    check((bool)!writes(&record), "rule", "waiver of two rows");
    for (unsigned a = 0U; a <= (unsigned)CP_DECISION_REOPEN; ++a) {
        fill(&record, (CpDecisionAction)a, ROW);
        record.reason[0] = '\0';
        check((bool)(writes(&record) == (a == (unsigned)CP_DECISION_APPROVE)),
              "rule", "no reason");
        fill(&record, (CpDecisionAction)a, ROW);
        for (size_t i = 0U; i < sizeof record.reason; ++i) {
            record.reason[i] = 'x';
        }
        check((bool)!writes(&record), "rule", "text without an end");
        fill(&record, (CpDecisionAction)a, ROW);
        (void)cp_copy(record.expires, sizeof record.expires, "2027-01-01");
        check((bool)(writes(&record) == (a == (unsigned)CP_DECISION_WAIVE)),
              "rule", "end");
        fill(&record, (CpDecisionAction)a, ROW);
        (void)cp_copy(record.original.state, sizeof record.original.state,
                      "fail");
        check((bool)(writes(&record) == (a == (unsigned)CP_DECISION_WAIVE)),
              "rule", "original");
    }
    fill(&record, (CpDecisionAction)4, ROW);
    check((bool)!writes(&record), "rule", "unknown action");
}

/* Dates */

static void test_dates(void)
{
    static const struct {
        const char *date;
        bool good;
    } items[] = {
        {"2026-12-23", true}, {"2024-02-29", true}, {"2000-02-29", true},
        {"1900-02-29", false}, {"2100-02-29", false}, {"2026-02-29", false},
        {"2026-02-28", true}, {"2026-04-30", true}, {"2026-04-31", false},
        {"2026-12-31", true}, {"2026-12-32", false}, {"2026-13-01", false},
        {"2026-00-01", false}, {"2026-01-00", false}, {"0000-01-01", false},
        {"2026-1-01", false}, {"2026-01-1", false}, {"2026-01-011", false},
        {"2026/01/01", false}, {"2026-01-0x", false}, {" 2026-01-01", false},
        {"20260101", false}, {"revision", false}, {"", false}};
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        check((bool)(cp_decision_date_ok(items[i].date) == items[i].good),
              "date", items[i].date);
    }
    check((bool)!cp_decision_date_ok(NULL), "date", "NULL");
}

static bool clock_date(char out[CP_DECISION_DATE_CAP])
{
    const time_t now = time(NULL);
    const struct tm *utc = gmtime(&now); // NOLINT(concurrency-mt-unsafe)
    return (bool)(utc != NULL
                  && strftime(out, CP_DECISION_DATE_CAP, "%Y-%m-%d", utc) > 0U);
}

static void test_today(void)
{
    char today[CP_DECISION_DATE_CAP];
    char before[CP_DECISION_DATE_CAP];
    char after[CP_DECISION_DATE_CAP];
    const bool good = (bool)(clock_date(before) && cp_decision_today(today)
                             && clock_date(after));
    check((bool)(good && (cp_text_is(today, before)
                          || cp_text_is(today, after))), "today", today);
    /* Only a program with the test faults reads this variable. */
    check(cp_platform_env_set("COPPERLINE_TEST_TODAY", "2001-02-03"), "today",
          "variable");
#ifdef COPPERLINE_TEST_FAULTS
    check((bool)(cp_decision_today(today)
                 && cp_text_is(today, "2001-02-03")), "today", today);
    check((bool)(cp_platform_env_set("COPPERLINE_TEST_TODAY", "2001-02-30")
                 && !cp_decision_today(today) && today[0] == '\0'),
          "today", "clock failure");
#else
    check((bool)(cp_decision_today(today) && !cp_text_is(today, "2001-02-03")),
          "today", "no override");
#endif
    check(cp_platform_env_set("COPPERLINE_TEST_TODAY", NULL), "today", "end");
}

static void test_expiry(void)
{
    static const struct {
        const char *expires;
        const char *manifest;
        const char *today;
        bool expired;
    } items[] = {
        {"2027-06-30", DIGEST_A, "2027-06-29", false},
        {"2027-06-30", DIGEST_A, "2027-06-30", false},
        {"2027-06-30", DIGEST_A, "2027-07-01", true},
        {"2027-12-31", DIGEST_A, "2028-01-01", true},
        /* The row digest binds a waiver with a date, not the manifest. */
        {"2027-06-30", DIGEST_B, "2027-06-30", false},
        {"revision", DIGEST_A, "2099-01-01", false},
        {"revision", DIGEST_B, "2026-12-23", true},
        {"revision", "", "2026-12-23", true},
        {"revision", NULL, "2026-12-23", true},
        {"2027-06-30", DIGEST_A, "", true},
        {"2027-06-30", DIGEST_A, NULL, true},
        {"", DIGEST_A, "2026-12-23", true}};
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        fill(&record, CP_DECISION_WAIVE, ROW);
        (void)cp_copy(record.expires, sizeof record.expires, items[i].expires);
        check((bool)(cp_decision_expired(&record, items[i].manifest,
                         items[i].today) == items[i].expired),
              "expiry", items[i].expires);
    }
    check(cp_decision_expired(NULL, DIGEST_A, "2026-12-23"), "expiry", "NULL");
}

/* History */

static void test_directory(void)
{
    char out[CP_PATH_CAP];
    check((bool)(cp_decision_directory("/w/amp.review.json", out)
                 && cp_text_is(out, "/w/amp.decisions")
                 && cp_decision_directory("/w/a.review.json.review.json", out)
                 && cp_text_is(out, "/w/a.review.json.decisions")),
          "directory", out);
    check((bool)(!cp_decision_directory("/w/.review.json", out)
                 && !cp_decision_directory("/w/amp.json", out)
                 && !cp_decision_directory("/w/amp.review.json/", out)
                 && !cp_decision_directory(".review.json", out)
                 && !cp_decision_directory("", out)
                 && !cp_decision_directory(NULL, out)), "directory", "bad");
}

static bool put(const char *name, const char *data, size_t length) // NOLINT(bugprone-easily-swappable-parameters)
{
    char path[CP_PATH_CAP];
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (!cp_path_join(path, directory, name) || !cp_platform_unlink(path)
        || cp_platform_file_create(&file, directory, path) != CP_FILE_OK) {
        return false;
    }
    const bool good = (bool)(cp_platform_file_write(&file, data, length)
                             == CP_FILE_OK);
    return (bool)(cp_platform_file_close(&file) && good);
}

static size_t get(const char *name, char out[TEXT_CAP])
{
    char path[CP_PATH_CAP];
    size_t length = 0U;
    size_t got = 1U;
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (!cp_path_join(path, directory, name)
        || cp_platform_file_open(&file, directory, path) != CP_FILE_OK) {
        return 0U;
    }
    while (got > 0U && length < (size_t)TEXT_CAP - 1U
           && cp_platform_file_read(&file, &out[length],
                  (size_t)TEXT_CAP - 1U - length, &got) == CP_FILE_OK) {
        length += got;
    }
    out[length] = '\0';
    check(cp_platform_file_close(&file), "get", name);
    return length;
}

static bool drop(const char *name)
{
    char path[CP_PATH_CAP];
    return (bool)(cp_path_join(path, directory, name)
        && (cp_platform_entry_kind(path) == CP_ENTRY_DIR
            ? cp_platform_rmdir(path) : cp_platform_unlink(path)));
}

static size_t list(void)
{
    size_t count = 0U;
    return cp_platform_list_names(directory, names, LIST, &count) == CP_SCAN_OK
        ? count : 0U;
}

static void clear(void)
{
    for (size_t left = list(); left > 0U; --left) {
        check(drop(names[left - 1U]), "clear", names[left - 1U]);
    }
    if (cp_platform_entry_kind(directory) != CP_ENTRY_NONE) {
        check(cp_platform_rmdir(directory), "clear", directory);
    }
}

/* A proof that knows one name. It also looks at what it gets. */
static void fake_check(void *context, const char *path, const char *bytes, // NOLINT(bugprone-easily-swappable-parameters)
                       size_t length, CpAuthority *authority)
{
    char expected[CP_PATH_CAP];
    char name[] = "0000.json";
    static CpDecision seen;
    CpError ignored;
    const bool read = cp_decision_parse(bytes, length, &seen, &ignored);
    proof_calls++;
    name[2] = (char)('0' + (int)(seen.sequence / 10U % 10U));
    name[3] = (char)('0' + (int)(seen.sequence % 10U));
    check((bool)(read && context == (void *)&proof_calls
                 && !authority->proved && authority->person[0] == '\0'
                 && cp_path_join(expected, directory, name)
                 && cp_text_is(path, expected)), "proof input", path);
    authority->proved = cp_text_is(seen.reviewer, TRUSTED);
    if (authority->proved) {
        (void)cp_copy(authority->person, sizeof authority->person, TRUSTED);
        (void)cp_copy(authority->key, sizeof authority->key, "test-key");
        return;
    }
    (void)cp_copy(authority->reason, sizeof authority->reason, "unknown_key");
}

static const CpAuthoritySource fake = {fake_check, &proof_calls};

static bool read_log(void)
{
    cp_error_clear(&error);
    return cp_decision_log_read(directory, &fake, &history, &error);
}

static bool add(CpDecisionAction action, const char *id, bool trusted)
{
    char file[CP_PATH_CAP];
    fill(&record, action, id);
    if (trusted) {
        (void)cp_copy(record.reviewer, sizeof record.reviewer, TRUSTED);
    }
    cp_error_clear(&error);
    return cp_decision_log_add(directory, &record, file, &error);
}

/* The history is damaged at this file, and nothing in it has an effect. */
static void damaged(const char *problem, const char *label)
{
    const size_t before = list();
    check((bool)(read_log() && history.damaged
                 && cp_text_is(history.problem, problem)
                 && cp_decision_last(&history, "part-u1") == NULL
                 && cp_decision_last(&history, "x") == NULL),
          "damaged", label);
    check((bool)(!add(CP_DECISION_REOPEN, "x", false)
                 && error.status == CP_STATUS_GATE
                 && cp_text_is(error.reason, "history_damaged")
                 && strstr(error.message, problem) != NULL
                 && list() == before), "add to damaged", label);
}

static void start(void)
{
    clear();
    check((bool)(add(CP_DECISION_APPROVE, "part-u1", true)
                 && add(CP_DECISION_REJECT, "x", false)
                 && add(CP_DECISION_REOPEN, "x", false)), "start", error.reason);
}

static void test_add(void)
{
    char file[CP_PATH_CAP];
    char expected[CP_PATH_CAP];
    clear();
    check((bool)(read_log() && history.count == 0U && !history.damaged
                 && cp_decision_last(&history, "part-u1") == NULL),
          "add", "missing directory");
    fill(&record, CP_DECISION_REJECT, "part-u1");
    record.reason[0] = '\0';
    check((bool)(!cp_decision_log_add(directory, &record, file, &error)
                 && file[0] == '\0'
                 && cp_platform_entry_kind(directory) == CP_ENTRY_NONE),
          "add", "a bad record makes no directory");
    fill(&record, CP_DECISION_REJECT, "part-u1");
    (void)cp_copy(record.review, sizeof record.review, "bmp.review.json");
    check((bool)(!cp_decision_log_add(directory, &record, file, &error)
                 && cp_text_is(error.reason, "other_review")), "add", "other");
    start();
    check((bool)(list() == 3U && cp_text_is(names[0], "0001.json")
                 && cp_text_is(names[2], "0003.json")), "add", "names");
    proof_calls = 0U;
    check((bool)(read_log() && !history.damaged && history.count == 3U
                 && history.problem[0] == '\0' && proof_calls == 3U
                 && history.entries[0].authority.proved
                 && !history.entries[1].authority.proved
                 && cp_text_is(history.entries[1].authority.reason,
                               "unknown_key")), "add", "read");
    for (size_t i = 1U; i < history.count; ++i) {
        check((bool)(history.entries[i].decision.sequence == i + 1U
                     && cp_text_is(history.entries[i].decision.previous,
                                   history.entries[i - 1U].hash)),
              "add", "chain");
    }
    fill(&record, CP_DECISION_REOPEN, "part-u1");
    record.sequence = 77U;
    check((bool)(cp_decision_log_add(directory, &record, file, &error)
                 && record.sequence == 4U
                 && cp_text_is(record.previous, history.entries[2].hash)
                 && cp_path_join(expected, directory, "0004.json")
                 && cp_text_is(file, expected)), "add", "file");
    /* The history is readable without a proof, and then nothing is proved. */
    check((bool)(cp_decision_log_read(directory, NULL, &history, &error)
                 && history.count == 4U
                 && !history.entries[0].authority.proved
                 && cp_text_is(history.entries[0].authority.reason,
                               "no_proof")), "add", "no source");
    check((bool)(!cp_decision_log_read("amp.decisions", NULL, &history, &error)
                 && history.damaged
                 && !cp_decision_log_read("/w/amp.other", NULL, &history,
                                          &error)), "add", "bad directory");
}

static void test_damage(void)
{
    static char other[TEXT_CAP];
    start();
    const size_t length = get("0001.json", text);
    /* Each byte of an older record is under the hash of the next record. */
    for (size_t i = 0U; i < length; ++i) {
        const char kept = text[i];
        text[i] = kept == '1' ? '2' : '1';
        check((bool)(put("0001.json", text, length) && read_log()
                     && history.damaged && history.count <= 1U
                     && cp_decision_last(&history, "part-u1") == NULL),
              "damaged", "byte of record 1");
        text[i] = kept;
    }
    text[length] = ' ';
    check(put("0001.json", text, length + 1U), "damaged", "put");
    damaged("0002.json", "one more byte");
    check((bool)(put("0001.json", text, length) && read_log()
                 && !history.damaged), "damaged", "restored");
    const size_t second = get("0002.json", again);
    const size_t third = get("0003.json", other);
    check(drop("0002.json"), "damaged", "drop");
    damaged("0002.json", "gap");
    check((bool)(put("0002.json", other, third)
                 && put("0003.json", again, second)), "damaged", "put");
    damaged("0002.json", "swapped records");
    check((bool)(put("0002.json", again, second)
                 && put("0003.json", again, second)), "damaged", "put");
    damaged("0003.json", "repeated record");
    check((bool)(put("0003.json", other, third) && drop("0001.json")),
          "damaged", "drop");
    damaged("0001.json", "first record removed");
    /* No hash shows that the newest records are gone. Only a copy at another
     * place, for example version control, can show it. */
    check((bool)(put("0001.json", text, length) && drop("0003.json")
                 && drop("0002.json") && read_log() && !history.damaged
                 && history.count == 1U), "damaged", "newest removed");
    /* A good record with the correct hash, and with another number. */
    size_t wrong = 0U;
    fill(&record, CP_DECISION_REOPEN, "x");
    record.sequence = 3U;
    check((bool)(read_log() && cp_copy(record.previous, CP_SHA256_CAP,
                                       history.entries[0].hash)
                 && cp_decision_write(&record, other, sizeof other, &wrong,
                                      &error)
                 && put("0002.json", other, wrong)), "damaged", "put");
    damaged("0002.json", "wrong number");
    check(put("0002.json", "", 0U), "damaged", "put");
    damaged("0002.json", "empty record");
    for (size_t i = 0U; i < sizeof other - 1U; ++i) {
        other[i] = ' ';
    }
    check((bool)(put("0002.json", other, sizeof other - 1U)), "damaged", "put");
    damaged("0002.json", "large record");
}

static void test_entries(void)
{
    static const char *const bad[] = {"notes.txt", "0000.json", "1.json",
        "00004.json", "0004.jso", "0004.JSON", "0001.jsonx",
#ifndef _WIN32
        /* Windows removes the last point of a name. */
        "0004.json.",
#endif
        "0001.new-", "0001.new-10", "0001.new-a", ".hidden", "0001",
        /* A proof without its record shows that the record is gone. */
        "0004.json.sig"};
    char path[CP_PATH_CAP];
    start();
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check(put(bad[i], "x", 1U), "entry", bad[i]);
        damaged(bad[i], bad[i]);
        check(drop(bad[i]), "entry", bad[i]);
    }
    check((bool)(put("0001.json.sig", "x", 1U)
                 && put("0001.json.sig.old", "x", 1U)
                 && put("0003.json.sig", "x", 1U) && read_log()
                 && !history.damaged && history.count == 3U), "entry", "proof");
    static const char *const kinds[] = {"0004.json", "0002.json.sig",
        "0004.new-0"};
    for (size_t i = 0U; i < sizeof kinds / sizeof kinds[0]; ++i) {
        check((bool)(cp_path_join(path, directory, kinds[i])
                     && cp_platform_mkdir(path) == CP_DIR_OK), "entry", path);
        damaged(kinds[i], "directory");
        check(drop(kinds[i]), "entry", kinds[i]);
    }
    /* The first name is reported. */
    check((bool)(put("a", "x", 1U) && put("0000.json", "x", 1U)
                 && put("b", "x", 1U)), "entry", "put");
    damaged("0000.json", "first name");
    check((bool)(drop("0000.json") && drop("0002.json")), "entry", "drop");
    damaged("0002.json", "first name with a gap");
    /* The history itself is a file. */
    clear();
    char parent[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    CpPlatformFile file = {-1, NULL, false, {0}};
    check((bool)(cp_path_split_parent(parent, name, directory)
                 && cp_platform_file_create(&file, parent, directory)
                    == CP_FILE_OK && cp_platform_file_close(&file)
                 && read_log() && history.damaged
                 && cp_text_is(history.problem, "amp.decisions")
                 && !add(CP_DECISION_REOPEN, "x", false)
                 && cp_platform_unlink(directory)), "entry", "file");
}

/* A link is refused, also to a good record and to a good history. */
static void test_links(void)
{
#ifndef _WIN32
    static const char *const links[] = {"0002.json", "0001.json.sig",
        "0004.new-0"};
    char path[CP_PATH_CAP];
    char moved[CP_PATH_CAP];
    char parent[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    for (size_t i = 0U; i < sizeof links / sizeof links[0]; ++i) {
        start();
        check((bool)(cp_path_split_parent(parent, name, directory)
                     && cp_path_join(path, directory, links[i])
                     && cp_path_join(moved, parent, "moved")
                     && (i > 0U || cp_platform_rename(path, moved))
                     && symlink(i > 0U ? "0001.json" : "../moved", path) == 0),
              "link", links[i]);
        damaged(links[i], "link");
        check((bool)(cp_platform_unlink(moved)), "link", moved);
    }
    start();
    check((bool)(cp_platform_rename(directory, moved)
                 && symlink("moved", directory) == 0 && read_log()
                 && history.damaged && history.count == 0U
                 && !add(CP_DECISION_REOPEN, "x", false)
                 && cp_platform_unlink(directory)
                 && cp_platform_rename(moved, directory)), "link", directory);
#endif
}

/* The history of another review file with the same records is not accepted. */
static void test_other_review(void)
{
    char kept[CP_PATH_CAP];
    char parent[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    start();
    check((bool)(cp_copy(kept, sizeof kept, directory)
                 && cp_path_split_parent(parent, name, directory)
                 && cp_path_join(directory, parent, "bmp.decisions")
                 && cp_platform_rename(kept, directory) && read_log()
                 && history.damaged && history.count == 0U
                 && cp_text_is(history.problem, "0001.json")),
          "other review", history.problem);
    clear();
    check(cp_copy(directory, sizeof directory, kept), "other review", "end");
}

static unsigned last_of(const char *id)
{
    const CpDecisionEntry *entry = cp_decision_last(&history, id);
    return entry == NULL ? 0U : entry->decision.sequence;
}

static void test_effect(void)
{
    clear();
    check((bool)(add(CP_DECISION_APPROVE, "part-u1", false) && read_log()
                 && last_of("part-u1") == 0U && history.count == 1U),
          "effect", "approval without a proof");
    check((bool)(add(CP_DECISION_APPROVE, "part-u1", true)
                 && add(CP_DECISION_APPROVE, "part-u1", false)
                 && add(CP_DECISION_WAIVE, ROW, false) && read_log()
                 && last_of("part-u1") == 2U && last_of(ROW) == 0U),
          "effect", "a claim does not displace a proof");
    check((bool)(add(CP_DECISION_WAIVE, ROW, true)
                 && add(CP_DECISION_WAIVE, ROW, false) && read_log()
                 && last_of(ROW) == 5U && last_of("part-u1") == 2U
                 && last_of("part-u") == 0U && last_of("") == 0U),
          "effect", "waiver");
    check((bool)(add(CP_DECISION_REOPEN, "part-u1", false)
                 && add(CP_DECISION_REJECT, ROW, false) && read_log()
                 && last_of("part-u1") == 7U && last_of(ROW) == 8U),
          "effect", "reopening and rejection");
    check((bool)(add(CP_DECISION_APPROVE, "part-u1", false) && read_log()
                 && last_of("part-u1") == 7U
                 && add(CP_DECISION_APPROVE, "part-u1", true) && read_log()
                 && last_of("part-u1") == 10U), "effect", "new approval");
    check((bool)(cp_decision_last(NULL, "part-u1") == NULL
                 && cp_decision_last(&history, NULL) == NULL), "effect", "NULL");
}

/* What an interrupted command leaves does no harm. */
static void test_unfinished(void)
{
    char name[] = "0004.new-0";
    start();
    const size_t length = get("0003.json", text);
    check((bool)(put("0002.new-7", text, length)
                 && put("0004.new-0", text, length / 2U)
                 && put("0004.new-1", "", 0U) && read_log()
                 && !history.damaged && history.count == 3U),
          "unfinished", "read");
    check((bool)(add(CP_DECISION_REOPEN, "y", false) && list() == 4U
                 && read_log() && history.count == 4U && last_of("y") == 4U),
          "unfinished", "add");
    /* A command that is ahead of this one keeps its file. */
    check((bool)(put("0009.new-0", "x", 1U)
                 && add(CP_DECISION_REOPEN, "y", false) && list() == 6U
                 && drop("0009.new-0") && drop("0005.json")), "unfinished",
          "later number");
    name[3] = '5';
    for (int slot = 0; slot < 10; ++slot) {
        name[sizeof name - 2U] = (char)('0' + slot);
        check(put(name, "x", 1U), "unfinished", name);
    }
    check((bool)(!add(CP_DECISION_REOPEN, "y", false)
                 && cp_text_is(error.reason, "write_failed")
                 && list() == 14U && read_log() && !history.damaged
                 && drop("0005.new-4") && add(CP_DECISION_REOPEN, "y", false)
                 && list() == 5U && read_log() && last_of("y") == 5U),
          "unfinished", "all names in use");
}

/* Another command adds its record while this one reads the history. */
static size_t rival_length; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static bool rival(void *context)
{
    static bool busy;
    (void)context;
    if (!busy && rival_length > 0U) {
        const size_t length = rival_length;
        busy = true;
        rival_length = 0U;
        check(put("0004.json", again, length), "rival", "put");
        busy = false;
    }
    return false;
}

static void test_rival(void)
{
    start();
    check((bool)(add(CP_DECISION_REOPEN, "rival", false)), "rival", "add");
    const size_t length = get("0004.json", again);
    check((bool)(drop("0004.json") && length > 0U), "rival", "drop");
    rival_length = length;
    cp_platform_set_interrupt(rival, NULL);
    const bool added = add(CP_DECISION_REOPEN, "mine", false);
    cp_platform_set_interrupt(NULL, NULL);
    check((bool)(!added && error.status == CP_STATUS_SCOPE
                 && cp_text_is(error.reason, "history_changed")
                 && list() == 4U && get("0004.json", text) == length
                 && memcmp(text, again, length) == 0 && read_log()
                 && last_of("rival") == 4U && last_of("mine") == 0U),
          "rival", error.reason);
}

static bool stop_all(void *context)
{
    (void)context;
    return true;
}

/* A read that fails is an error, not a damaged and not an empty history. */
static void test_unreadable(void)
{
    start();
    cp_platform_set_interrupt(stop_all, NULL);
    const bool good = read_log();
    cp_platform_set_interrupt(NULL, NULL);
    check((bool)(!good && cp_text_is(error.reason, "unreadable_history")
                 && cp_decision_last(&history, "part-u1") == NULL),
          "unreadable", error.reason);
}

static void test_limit(void)
{
    char name[] = "0000.json";
    char previous[CP_SHA256_CAP] = {0};
    bool good = true;
    start();
    clear();
    check((bool)(cp_platform_mkdir(directory) == CP_DIR_OK), "limit", "mkdir");
    for (unsigned n = 1U; n <= (unsigned)CP_DECISION_MAX && good; ++n) {
        CpSha256 hash;
        size_t length = 0U;
        fill(&record, CP_DECISION_REOPEN, "x");
        record.sequence = n;
        name[1] = (char)('0' + (int)(n / 100U));
        name[2] = (char)('0' + (int)(n / 10U % 10U));
        name[3] = (char)('0' + (int)(n % 10U));
        good = (bool)(cp_copy(record.previous, CP_SHA256_CAP, previous)
            && cp_decision_write(&record, text, sizeof text, &length, &error)
            && put(name, text, length));
        cp_sha256_init(&hash);
        cp_sha256_update(&hash, text, length);
        cp_sha256_final(&hash, previous);
    }
    check((bool)(good && cp_decision_log_read(directory, NULL, &history, &error)
                 && !history.damaged && history.count == 999U
                 && last_of("x") == 999U), "limit", "999 records");
    check((bool)(!add(CP_DECISION_REOPEN, "x", false)
                 && cp_text_is(error.reason, "limit_exceeded")), "limit", "add");
    check((bool)(put("1000.json", text, 1U) && !read_log()
                 && cp_text_is(error.reason, "limit_exceeded")
                 && cp_decision_last(&history, "x") == NULL),
          "limit", "1000 records");
    good = drop("1000.json");
    for (unsigned n = 1U; n <= (unsigned)CP_DECISION_MAX; ++n) {
        name[1] = (char)('0' + (int)(n / 100U));
        name[2] = (char)('0' + (int)(n / 10U % 10U));
        name[3] = (char)('0' + (int)(n % 10U));
        good = (bool)(good && drop(name));
    }
    check(good, "limit", "end");
}

/* Random sequences against a separate model */

enum { IDS = 5, ROUNDS = 40, STEPS = 10 };

static uint32_t seed = 20261223U; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static unsigned pick(unsigned count)
{
    seed ^= seed << 13U;
    seed ^= seed >> 17U;
    seed ^= seed << 5U;
    return (unsigned)(seed % count);
}

static const char *const ids[IDS] = {"part-u1", "part-u2", "schematic", ROW,
    "part-u"};

static void random_step(unsigned number, unsigned model[IDS])
{
    char file[CP_PATH_CAP];
    const unsigned action = pick(4U);
    const bool trusted = (bool)(pick(2U) == 1U);
    const unsigned first = pick(IDS);
    const unsigned count = action == 2U ? 1U : pick(3U) + 1U;
    fill(&record, (CpDecisionAction)action, "none");
    if (trusted) {
        (void)cp_copy(record.reviewer, sizeof record.reviewer, TRUSTED);
    }
    record.target_count = count;
    for (unsigned i = 0U; i < count; ++i) {
        const unsigned id = (first + i) % (unsigned)IDS;
        (void)cp_copy(record.targets[i].id, CP_DECISION_ID_CAP, ids[id]);
        (void)cp_copy(record.targets[i].digest, CP_SHA256_CAP,
                      pick(2U) == 0U ? DIGEST_A : DIGEST_B);
        /* 1 is a rejection and 3 is a reopening: they need no proof. */
        if (trusted || action == 1U || action == 3U) {
            model[id] = number;
        }
    }
    check(cp_decision_log_add(directory, &record, file, &error), "random",
          error.reason);
}

static void test_random(void)
{
    for (unsigned round = 0U; round < (unsigned)ROUNDS; ++round) {
        const uint32_t used = seed;
        unsigned model[IDS] = {0U};
        const unsigned steps = pick(STEPS) + 1U;
        char detail[32];
        CpText out;
        cp_text_init(&out, detail, sizeof detail);
        cp_text_uint(&out, used);
        clear();
        for (unsigned n = 1U; n <= steps; ++n) {
            random_step(n, model);
        }
        check((bool)(read_log() && !history.damaged && history.count == steps),
              "random seed", detail);
        for (size_t i = 0U; i < (size_t)IDS; ++i) {
            check((bool)(last_of(ids[i]) == model[i]), "random seed", detail);
        }
        /* The loss of a record that is not the newest stops everything. */
        const unsigned lost = pick(steps) + 1U;
        char name[] = "0000.json";
        name[2] = (char)('0' + (int)(lost / 10U));
        name[3] = (char)('0' + (int)(lost % 10U));
        check((bool)(drop(name) && read_log()
                     && history.damaged == (lost < steps)),
              "random seed", detail);
        for (size_t i = 0U; i < (size_t)IDS && lost < steps; ++i) {
            check((bool)(last_of(ids[i]) == 0U), "random seed", detail);
        }
    }
}

#ifdef COPPERLINE_TEST_FAULTS
/* Stop or fail at each step, with and without an older history. The history
 * stays good, and the next command works. */
static void test_faults(bool stops, bool older)
{
    const char *label = stops ? "stop" : "failure";
    bool reached = true;
    unsigned step = 1U;
    for (; step < 40U && reached; ++step) {
        clear();
        if (older) {
            start();
            check(put("0002.new-3", "x", 1U), label, "put");
        }
        const size_t count = older ? 3U : 0U;
        cp_tx_test_faults(stops ? step : 0U, stops ? 0U : step);
        const bool added = add(CP_DECISION_REOPEN, "y", false);
        reached = (bool)(cp_tx_test_steps() >= step);
        cp_tx_test_faults(0U, 0U);
        const size_t entries = list();
        check((bool)(read_log() && !history.damaged
                     && (history.count == count + 1U
                         || (history.count == count && !added))),
              label, error.reason);
        /* A failure that is not a crash leaves no file of its own. */
        check((bool)(stops || entries == history.count
                     || (older && entries == history.count + 1U)),
              label, "files");
        check((bool)(added || history.count == count
                     || cp_text_is(history.problem, "")), label, "result");
        const size_t before = history.count;
        check((bool)(add(CP_DECISION_REOPEN, "z", false) && read_log()
                     && !history.damaged && history.count == before + 1U
                     && list() == history.count
                     && last_of("z") == (unsigned)history.count),
              label, "next command");
    }
    check((bool)(!reached && step > 5U), label, "all steps");
}
#endif

int main(void)
{
    char root[CP_PATH_CAP];
    char path[CP_PATH_CAP];
#ifdef COPPERLINE_TEST_FAULTS
    static const char *const name = "copperline-decision-faults";
    cp_tx_test_faults(0U, 0U);
#else
    static const char *const name = "copperline-decision-unit";
#endif
    if (!cp_platform_temp_directory(root) || !cp_path_join(path, root, name)
        || (cp_platform_entry_kind(path) == CP_ENTRY_NONE
            && cp_platform_mkdir(path) != CP_DIR_OK)
        || !cp_path_join(directory, path, "amp.decisions")) {
        return 1;
    }
    test_round_trip();
    test_members();
    test_edits();
    test_original();
    test_lengths();
    test_rules();
    test_dates();
    test_today();
    test_expiry();
    test_directory();
    test_add();
    test_damage();
    test_entries();
    test_links();
    test_other_review();
    test_effect();
    test_unfinished();
    test_rival();
    test_unreadable();
    test_limit();
    test_random();
#ifdef COPPERLINE_TEST_FAULTS
    test_faults(true, false);
    test_faults(true, true);
    test_faults(false, false);
    test_faults(false, true);
#endif
    clear();
    check(cp_platform_rmdir(path), "cleanup", path);
    if (failures == 0 && printf("PASS unit_decision\n") < 0) {
        return 1;
    }
    return failures == 0 ? 0 : 1;
}
