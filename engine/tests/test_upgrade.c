#include <stdio.h>
#include <string.h>
#include "../src/command_text.h"
#include "../src/kicad_adapter.h"
#include "../src/platform/platform.h"
#include "../src/text.h"
#include "../src/upgrade.h"

/* The order of the versions, the paths and the record of an upgrade. */
static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpUpgrade upgrade; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, const char *detail)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s\n", label, detail) < 0) {
            failures++;
        }
    }
}

static void test_versions(void)
{
    static const struct {
        const char *left;
        const char *right;
        int order;
    } items[] = {
        {"10.0.9", "10.0.10", -1}, {"10.0.10", "10.0.9", 1},
        {"10.0.8", "10.0.8", 0}, {"9.0.12", "10.0.0", -1},
        {"11.0.0", "10.9.99", 1}, {"10.1.0", "10.0.99", 1},
        {"10.0.08", "10.0.8", 0}, {"10.0", "10.0.1", -1},
        {"10.0.18446744073709551617", "10.0.2", 1}};
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        check((bool)(cp_adapter_version_compare(items[i].left, items[i].right)
                     == items[i].order), "version", items[i].left);
    }
}

static void test_relative(void)
{
    static const struct {
        const char *from;
        const char *to;
        const char *path;
    } items[] = {
        {"/w/amp-kicad-10.0.9", "/w/amp", "../amp"},
        {"/w/new/amp", "/w/old/amp", "../../old/amp"},
        {"/amp2", "/amp", "../amp"}, {"/w/a", "/", NULL},
        {"/w/a/b", "/w/a", "../../a"}, {"/w/a", "/w/a/b", "../a/b"},
        {"/w/ab/c", "/w/a/c", "../../a/c"}, {"x", "y", NULL}};
    char out[CP_PATH_CAP];
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        const bool good = cp_upgrade_relative(items[i].from, items[i].to, out);
        check((bool)(good == (items[i].path != NULL)
                     && (!good || cp_text_is(out, items[i].path))),
              "relative", items[i].from);
    }
    static const char *const bad[] = {"", "amp", "/amp", "..", "../", "../.",
        "../..", "../a/..", "../a/../b", "../a//b", "../a/", "../a/./b",
        "./../a", "../a\\b", "../a/."};
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check((bool)!cp_upgrade_relative_ok(bad[i]), "relative", bad[i]);
    }
    check((bool)(cp_upgrade_relative_ok("../../a b/.c")
                 && cp_upgrade_relative_ok("../..a")), "relative", "good");
}

static void test_argument(void)
{
    char out[64];
    CpText text;
    cp_text_init(&text, out, sizeof out);
    cp_command_argument(&text, "/w/amp-1.0_b");
    cp_command_option(&text, "--to", NULL);
    check(cp_text_is(out, " /w/amp-1.0_b"), "argument", out);
    cp_text_init(&text, out, sizeof out);
    cp_command_option(&text, "--to", "my amp");
    check(cp_text_is(out, " --to \"my amp\""), "argument", out);
    cp_text_init(&text, out, sizeof out);
    cp_command_argument(&text, "my amp's $x");
    check(cp_text_is(out, " 'my amp'\\''s $x'"), "argument", out);
}

static void set_tool(CpPreviewTool *tool, const char *version)
{
    (void)cp_copy(tool->version, sizeof tool->version, version);
    (void)cp_copy(tool->commit, sizeof tool->commit, "0123456789abcdef");
    (void)cp_copy(tool->symbols, sizeof tool->symbols, "fnv1a64:1");
    (void)cp_copy(tool->footprints, sizeof tool->footprints, "fnv1a64:2");
}

static void fill(CpUpgradeRecord *record, char digest[CP_SHA256_CAP])
{
    for (size_t i = 0U; i + 1U < (size_t)CP_SHA256_CAP; ++i) {
        digest[i] = 'a';
    }
    digest[CP_SHA256_CAP - 1] = '\0';
    (void)cp_copy(record->project, sizeof record->project, "amp");
    (void)cp_copy(record->source_directory, sizeof record->source_directory,
                  "../amp");
    (void)cp_copy(record->preview, sizeof record->preview, digest);
    (void)cp_copy(record->source_digest, sizeof record->source_digest, digest);
    (void)cp_copy(record->target_digest, sizeof record->target_digest, digest);
    set_tool(&record->source_tool, "10.0.8");
    set_tool(&record->target_tool, "10.0.9");
}

static bool store(const char *directory, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                  const char *text,
                  size_t length)
{
    cp_error_clear(&upgrade.error);
    (void)cp_platform_unlink(path);
    return cp_upgrade_write_file(&upgrade, directory, CP_UPGRADE_RECORD, text,
                                 length);
}

/* Replace one text of the record. Then the record is not valid. */
static void refuse_edit(const char *directory, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *text, const char *from,
                        const char *to)
{
    char edited[4096];
    CpText out;
    const char *at = strstr(text, from);
    check((bool)(at != NULL), "record", from);
    if (at == NULL) {
        return;
    }
    cp_text_init(&out, edited, sizeof edited);
    for (const char *p = text; p < at; ++p) {
        cp_text_char(&out, *p);
    }
    cp_text_add(&out, to);
    cp_text_add(&out, at + strlen(from));
    check((bool)(store(directory, path, edited, out.len)
                 && !cp_upgrade_record_read(&upgrade, directory)
                 && cp_text_is(upgrade.error.reason, "invalid_record")),
          "record", to);
}

static void test_record(const char *directory)
{
    char path[CP_PATH_CAP];
    char text[4096] = {0};
    char digest[CP_SHA256_CAP];
    size_t length = 0U;
    fill(&upgrade.record, digest);
    const CpUpgradeRecord before = upgrade.record;
    check((bool)(cp_path_join(path, directory, CP_UPGRADE_RECORD)
                 && !cp_upgrade_record_read(&upgrade, directory)
                 && cp_text_is(upgrade.error.reason, "not_upgraded")),
          "record", "missing");
    cp_error_clear(&upgrade.error);
    upgrade.record = before;
    check((bool)(cp_upgrade_record_write(&upgrade, directory)
                 && cp_project_read_bounded(directory, path, text,
                        sizeof text - 1U, &length) == CP_READ_OK
                 && cp_upgrade_record_read(&upgrade, directory)
                 && cp_text_is(upgrade.record.source_directory, "../amp")
                 && cp_text_is(upgrade.record.project, "amp")
                 && cp_preview_tool_equal(&upgrade.record.target_tool,
                                          &before.target_tool)
                 && !cp_upgrade_record_write(&upgrade, directory)),
          "record", "write and read");
    static const char *const edits[][2] = {
        {"upgrade-record.v1", "upgrade-record.v2"},
        {"\"approvals_carried_over\":false", "\"approvals_carried_over\":true"},
        {",\"approvals_carried_over\":false", ""},
        {"\"project\"", "\"other\""}, {"\"project\":\"amp\"", "\"project\":7"},
        {"\"project\":\"amp\"", "\"project\":\"amp\",\"project\":\"amp\""},
        {"\"../amp\"", "\"/amp\""}, {"\"../amp\"", "\"../a/../../amp\""},
        {"\"preview\":\"a", "\"preview\":\"g"},
        {"\"version\":\"10.0.8\",", ""},
        {"\"10.0.9\"", "\"\""}, {"false}", "false} x"}, {"{\"schema\"", "["}};
    for (size_t i = 0U; i < sizeof edits / sizeof edits[0]; ++i) {
        refuse_edit(directory, path, text, edits[i][0], edits[i][1]);
    }
    (void)cp_platform_unlink(path);
}

/* The digest of the request covers the reviews, and the report lists them after
 * the four fixed kinds. */
static void test_reviews(void)
{
    static char text[65536];
    static CpCheck work;
    static const CpUpgradeRequest request = {CP_UPGRADE_PREVIEW, "amp", NULL,
        NULL, NULL, NULL, NULL, NULL, false, NULL};
    CpPreviewTool tool;
    CpSink sink;
    char first[CP_SHA256_CAP];
    char second[CP_SHA256_CAP];
    cp_zero_bytes(&tool, sizeof tool);
    set_tool(&tool, "10.0.9");
    cp_upgrade_request_digest(&tool, CP_EVIDENCE_NONE, "a", first);
    cp_upgrade_request_digest(&tool, CP_EVIDENCE_NONE, "b", second);
    check((bool)!cp_text_is(first, second), "reviews", "digest");
    cp_upgrade_request_digest(&tool, CP_EVIDENCE_NONE, "a", second);
    check(cp_text_is(first, second), "reviews", "same digest");
    cp_zero_bytes(&upgrade, sizeof upgrade);
    upgrade.request = &request;
    upgrade.check = &work;
    (void)cp_copy(upgrade.state, sizeof upgrade.state, "adopted");
    upgrade.affected.review_count = 1U;
    (void)cp_copy(upgrade.affected.reviews[0].problem,
                  sizeof upgrade.affected.reviews[0].problem,
                  "history_damaged");
    /* A check that examined other objects in the new build. */
    check(cp_copy(upgrade.board_name, sizeof upgrade.board_name, "a.kicad_pcb"),
          "reviews", "board");
    upgrade.checked = true;
    upgrade.board.item_count = 1U;
    upgrade.board.items[0].kind = "check_state";
    upgrade.board.items[0].change = "changed";
    upgrade.board.items[0].state_before = "examined";
    upgrade.board.items[0].state_after = "no_objects";
    cp_sink_buffer(&sink, text, sizeof text - 1U);
    check(cp_upgrade_report_write(&upgrade, false, &sink), "reviews",
          "write");
    text[sink.len] = '\0';
    const char *human = strstr(text, "\"kind\":\"human_approval\"");
    check((bool)(human != NULL && strstr(human, "\"kind\":\"review\",\"result\":\"not_known\"") != NULL
                 && strstr(human, "\"problem\":\"history_damaged\"") != NULL),
          "reviews", text);
    check(strstr(text, "\"state_before\":\"examined\",\"state_after\":\"no_objects\"") != NULL,
          "check state", text);
}

typedef struct {
    size_t fill;
    bool recorded;
    bool untested;
    unsigned long long decisions;
    bool unknown;
} LongSummary;

/* The longest texts of a preview: the summary of the check has fill bytes after
 * its first sentence, and each version has the full length. */
static void make_long(CpCheck *work, const LongSummary *item)
{
    static const char version[] = "99999999.99999999.9999999999999";
    static const char first[] = "The comparison is not complete, so the upgrade stays blocked. ";
    static CpUpgradeRequest request;
    CpText text;
    request.project = "amp";
    upgrade.request = &request;
    upgrade.check = work;
    upgrade.checked = true;
    (void)cp_copy(upgrade.state, sizeof upgrade.state, "blocked");
    set_tool(&upgrade.source_tool, version);
    set_tool(&upgrade.target_tool, "10.0.888888888888888888888888888");
    upgrade.recorded.present = item->recorded;
    work->basis = CP_SOURCE_NONE;
    work->complete = true;
    cp_text_init(&text, work->summary, sizeof work->summary);
    cp_text_add(&text, first);
    for (size_t i = 0U; i < item->fill; ++i) {
        cp_text_char(&text, 'x');
    }
    upgrade.tools.candidate_count = item->untested ? 1U : 0U;
    upgrade.untested_index = item->untested ? 0U : 1U;
    (void)cp_copy(upgrade.tools.candidates[0].version,
                  sizeof upgrade.tools.candidates[0].version, version);
    upgrade.affected.review_count = 1U;
    upgrade.affected.reviews[0].decisions[CP_EFFECT_OBSOLETE] =
        (size_t)item->decisions;
    upgrade.affected.reviews[0].decisions[CP_EFFECT_CURRENT_AGAIN] =
        (size_t)item->decisions;
    (void)cp_copy(upgrade.affected.reviews[0].problem,
                  sizeof upgrade.affected.reviews[0].problem,
                  item->unknown ? "history_damaged" : "");
}

/* The sentences about reviews are always in the summary. The part about the
 * check becomes shorter first. */
static void test_long_summary(void)
{
    static CpCheck work;
    const size_t fill_step = ((size_t)CP_SUMMARY_CAP - 64U) / 7U;
    size_t shortened = 0U;
    /* The two objects are large. make_long sets each member that changes. */
    cp_zero_bytes(&upgrade, sizeof upgrade);
    cp_zero_bytes(&work, sizeof work);
    for (size_t i = 0U; i < (size_t)128U; ++i) {
        const LongSummary item = {(i / 16U) * fill_step,
            (i & 1U) != 0U, (i & 2U) != 0U,
            (i & 4U) != 0U ? 9999999999ULL : 3ULL, (i & 8U) != 0U};
        make_long(&work, &item);
        cp_upgrade_describe(&upgrade);
        const char *text = upgrade.summary;
        check((bool)(strstr(text, " become obsolete: ") != NULL
                     && strstr(text, " apply again: ") != NULL
                     && (!item.unknown || strstr(text, " must examine") != NULL)),
              "long summary: reviews", text);
        check((bool)(strstr(text, "KiCad 99999999.") == text
                     && strstr(text, "The comparison is not complete") != NULL),
              "long summary: check", text);
        shortened += strlen(work.summary) > 64U
            && strstr(text, work.summary) == NULL ? 1U : 0U;
    }
    check(shortened > 0U, "long summary", "nothing was shortened");
}

static void set_names(CpUpgradeBoardNames *list, char name, size_t length)
{
    for (size_t i = 0U; i < (size_t)CP_UPGRADE_BOARD_NAMES; ++i) {
        for (size_t k = 0U; k < length; ++k) {
            list->names[i][k] = name;
        }
        list->names[i][length] = '\0';
    }
    list->count = 99U;
}

/* The longest result of a board. The first name of each difference stays, and the
 * sentences about reviews too. */
static void test_long_board(void)
{
    static CpCheck work;
    const LongSummary item = {0U, true, false, 9999999999ULL, false};
    CpUpgradeBoard *b = &upgrade.board;
    /* upgrade has the values of test_long_summary. make_long sets each of them. */
    make_long(&work, &item);
    work.basis = CP_SOURCE_RECORDED;
    check(cp_copy(upgrade.board_name, sizeof upgrade.board_name, "a.kicad_pcb"),
          "long board", "name");
    for (size_t length = 8U; length <= 72U; length += 8U) {
        b->before = "fail";
        b->after = "fail";
        b->compared = true;
        b->rules_wrong = true;
        b->added = 499U;
        b->resolved = 499U;
        b->changed = 499U;
        b->unknown = 499U;
        b->same = 499U;
        b->ignored_count = 99U;
        set_names(&b->found, 'f', length);
        set_names(&b->states, 's', length);
        set_names(&b->libraries, 'l', length);
        set_names(&b->reasons, 'r', length);
        set_names(&b->gaps_here, 'h', length);
        set_names(&b->gaps_usual, 'u', length);
        set_names(&b->ignored_names, 'i', length);
        cp_upgrade_describe(&upgrade);
        const char *text = upgrade.summary;
        check((bool)(strstr(text, "different results. Findings: 499 new") != NULL
                     && strstr(text, " Checks with another state: 99") != NULL
                     && strstr(text, " does not find: 99") != NULL
                     && strstr(text, " only one build: 99") != NULL
                     && strstr(text, " so no KiCad did them: 99") != NULL
                     && strstr(text, " become obsolete: ") != NULL),
              "long board", text);
        /* The names stay if there is room, for example without the last lists. */
        b->ignored_names.count = 0U;
        b->gaps_here.count = 0U;
        b->gaps_usual.count = 0U;
        b->reasons.count = 0U;
        b->libraries.count = 0U;
        b->rules_wrong = false;
        cp_upgrade_describe(&upgrade);
        check((bool)((strstr(text, "(ssssssss") != NULL) == (length <= 64U)
                     && (strstr(text, "(99 with long names)") != NULL) == (length > 64U)),
              "long board: names", text);
    }
}

/* All other sentences of a preview have their longest form. The statement about
 * the board is never left out. */
static void test_longest_board(void)
{
    static CpCheck work;
    CpUpgradeBoard *b = &upgrade.board;
    static const CpUpgradeBoard empty = {0};
    size_t least = 0U;
    /* upgrade is large, so each case sets only what changes. */
    check(cp_copy(upgrade.board_name, sizeof upgrade.board_name, "a.kicad_pcb"),
          "longest board", "name");
    for (unsigned i = 0U; i < 256U; ++i) {
        const LongSummary item = {(i & 1U) != 0U ? (size_t)CP_SUMMARY_CAP - 64U : 0U,
            (i & 2U) != 0U, (i & 4U) != 0U, 9999999999ULL, (i & 8U) != 0U};
        const bool compared = (i & 16U) != 0U;
        const bool differs = (i & 32U) != 0U;
        *b = empty;
        make_long(&work, &item);
        work.basis = (i & 64U) != 0U ? CP_SOURCE_RECORDED : CP_SOURCE_NONE;
        upgrade.conversion = (i & 128U) != 0U;
        for (size_t k = 0U; k + 1U < sizeof b->error.message; ++k) {
            b->error.message[k] = 'e';
        }
        b->after = compared ? "fail" : NULL;
        b->compared = compared;
        b->rules_wrong = true;
        b->same = 499U;
        set_names(&b->gaps_here, 'h', 64U);
        set_names(&b->gaps_usual, 'u', 64U);
        set_names(&b->ignored_names, 'i', 64U);
        if (differs) {
            b->added = b->resolved = b->changed = b->unknown = 499U;
            set_names(&b->found, 'f', 64U);
            set_names(&b->states, 's', 64U);
            set_names(&b->libraries, 'l', 64U);
            set_names(&b->reasons, 'r', 64U);
        }
        cp_upgrade_describe(&upgrade);
        const char *text = upgrade.summary;
        check(strstr(text, !compared ? " the new KiCad did not examine the board: "
                         : differs ? " Board: the two KiCad builds give different results."
                                   : " Board: no difference found.") != NULL,
              "longest board: statement", text);
        check((bool)(strstr(text, " become obsolete: ") != NULL
                     && strstr(text, " apply again: ") != NULL
                     && (!item.unknown || strstr(text, " must examine") != NULL)),
              "longest board: reviews", text);
        check((bool)(!compared || strstr(text, " not complete") != NULL),
              "longest board: complete", text);
        least += compared && differs && strstr(text, "499 new") == NULL ? 1U : 0U;
    }
    check(least > 0U, "longest board", "the shortest text was not used");
}

int main(void)
{
    test_argument();
    char root[CP_PATH_CAP];
    char path[CP_PATH_CAP];
    if (!cp_platform_temp_directory(root)
        || !cp_path_join(path, root, "copperline-upgrade-unit")) {
        return 1;
    }
    (void)cp_platform_rmdir(path);
    if (cp_platform_mkdir(path) != CP_DIR_OK) {
        return 1;
    }
    test_versions();
    test_relative();
    test_record(path);
    test_reviews();
    test_long_summary();
    test_long_board();
    test_longest_board();
    check(cp_platform_rmdir(path), "cleanup", path);
    if (failures == 0 && printf("PASS unit_upgrade\n") < 0) {
        return 1;
    }
    return failures == 0 ? 0 : 1;
}
