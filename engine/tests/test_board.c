/* Unit tests for the KiCad board reader.
 * Usage: copperline-board-tests <boards-directory> <work-directory> */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/board.h"
#include "../src/board_edit.h"
#include "../src/board_lex.h"
#include "../src/board_number.h"
#include "../src/board_workspace.h"
#include "../src/text.h"

enum {
    TEXT_CAP = 65536,
    FORMAT = 20260206,
    TRUNCATE_ALL = 1500,
    TRUNCATE_STEP = 61,
    RANDOM_NUMBERS = 200000
};

static const char track_uuid[] = "11111111-aaaa-4aaa-8aaa-000000000001";

static int failures = 0;
static char scratch[TEXT_CAP];
static CpBoardInfo info;
static CpBoardInfo second;
static CpError error;

static void check(bool ok, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s (reason %s: %s)\n", label, error.reason, error.message);
    }
}

static size_t length(const char *text)
{
    size_t len = 0U;
    while (text[len] != '\0') {
        len++;
    }
    return len;
}

/* Put a supported header before body and close the board. */
static size_t make_board(const char *body)
{
    int written = snprintf(scratch, sizeof scratch,
        "(kicad_pcb\n\t(version %d)\n\t(generator \"pcbnew\")\n"
        "\t(generator_version \"10.0\")\n%s)\n", FORMAT, body);
    return written > 0 && (size_t)written < sizeof scratch ? (size_t)written : 0U;
}

static bool read_body(const char *body)
{
    size_t len = make_board(body);
    return cp_board_read(scratch, len, NULL, &info, &error);
}

static bool failed_with(CpStatus status, const char *reason)
{
    return (bool)(error.status == status && cp_text_is(error.reason, reason));
}

static void expect_length(const char *text, bool valid, int32_t expected)
{
    int32_t nm = -7;
    bool ok = cp_board_length_nm(text, length(text), &nm);
    if (ok != valid || (valid && nm != expected)) {
        failures++;
        printf("FAIL length '%s': valid %d value %ld\n", text, (int)ok, (long)nm);
    }
}

static void test_lengths(void)
{
    expect_length("0", true, 0);
    expect_length("-0.0", true, 0);
    expect_length("0.25", true, 250000);
    expect_length("-10.123456", true, -10123456);
    expect_length("1.0000005", true, 1000001);
    expect_length("-1.0000005", true, -1000001);
    expect_length("0.0000004999999999", true, 0);
    expect_length("0.0000005", true, 1);
    /* 1.0000015 is a little below the half as a binary64 value, but the
     * product with 1e6 rounds to the half. */
    expect_length("1.0000015", true, 1000002);
    expect_length("2147.483637", true, 2147483637);
    expect_length("2147.483638", true, 2147483637);
    expect_length("-99999999", true, -2147483637);
    expect_length("1e2", true, 100000000);
    expect_length("25E-2", true, 250000);
    expect_length("1e-300", true, 0);
    expect_length("1e300", true, 2147483637);
    expect_length("1e400", false, 0);
    expect_length("1e-400", false, 0);
    expect_length("1e999999999999", false, 0);
    expect_length("0e999999999999", true, 0);
    expect_length("+1", false, 0);
    expect_length("", false, 0);
    expect_length("0.1234567890123456789012345678901234567890123456789", true, 123457);
    expect_length("1000000000000000000000000000000000000000000000000", true, 2147483637);
    expect_length("0.00000000000000000000000000000000000000000000000001", true, 0);
    check(!cp_board_length_nm(NULL, 1U, &(int32_t){0}), "length without text");
}

static uint32_t next_random(uint32_t *state)
{
    *state ^= *state << 13U;
    *state ^= *state >> 17U;
    *state ^= *state << 5U;
    return *state;
}

/* Compare with the floating-point calculation that KiCad makes. */
static void test_random_lengths(void)
{
    uint32_t state = 2463534242U;
    int wrong = 0;
    for (int i = 0; i < RANDOM_NUMBERS; ++i) {
        char text[48];
        char digits[24];
        int32_t nm = 0;
        unsigned decimals = next_random(&state) % 16U;
        unsigned whole = next_random(&state) % (i % 2 == 0 ? 3U : 3000U);
        for (unsigned d = 0U; d < decimals; ++d) {
            digits[d] = (char)('0' + (char)(next_random(&state) % 10U));
        }
        /* Many values are close to a half nanometre. */
        if (decimals > 7U && i % 3 == 0) {
            digits[6] = i % 2 == 0 ? '5' : '4';
            for (unsigned d = 7U; d < decimals; ++d) {
                digits[d] = i % 2 == 0 ? '0' : '9';
            }
        }
        digits[decimals] = '\0';
        int written = snprintf(text, sizeof text, "%s%u.%s", i % 5 == 0 ? "-" : "",
                               whole, digits);
        double value = strtod(text, NULL) * 1e6;
        value = fmin(fmax(value, -2147483637.0), 2147483637.0);
        if (written <= 0 || !cp_board_length_nm(text, (size_t)written, &nm)
            || (long long)nm != llround(value)) {
            wrong++;
            if (wrong < 10) {
                printf("  %s gives %ld, expected %lld\n", text, (long)nm, llround(value));
            }
        }
    }
    check(wrong == 0, "random lengths equal the KiCad calculation");
}

static void expect_width(const char *text, bool valid, int32_t expected)
{
    int32_t nm = 0;
    bool ok = cp_board_width_parse(text, &nm, &error);
    if (ok != valid || (valid && nm != expected)) {
        failures++;
        printf("FAIL width '%s': valid %d value %ld\n", text, (int)ok, (long)nm);
    }
}

static void test_widths(void)
{
    char out[CP_BOARD_LENGTH_CAP];
    expect_width("0.25", true, 250000);
    expect_width("2", true, 2000000);
    expect_width("10", true, 10000000);
    expect_width("0.000001", true, 1);
    expect_width("2147.483637", true, 2147483637);
    expect_width("2147.483638", false, 0);
    expect_width("0", false, 0);
    expect_width("-0.25", false, 0);
    expect_width("+0.25", false, 0);
    expect_width(".25", false, 0);
    expect_width("0.250", false, 0);
    expect_width("00.25", false, 0);
    expect_width("2.", false, 0);
    expect_width("0.2500001", false, 0);
    expect_width("25e-2", false, 0);
    expect_width("", false, 0);
    expect_width("0.25)", false, 0);
    expect_width("0.25 ", false, 0);
    expect_width("1..2", false, 0);
    expect_width("0.12345678901234567890", false, 0);
    check(!cp_board_length_format(out, 0) && !cp_board_length_format(NULL, 1),
          "a length must be positive to be written");
}

static void expect_tokens(const char *text, const char *kinds, const char *problem)
{
    CpBoardLexer lexer;
    CpBoardToken token = {CP_BOARD_END, 0U, 0U, 0U, 0U};
    size_t count = 0U;
    cp_board_lex_init(&lexer, text, length(text));
    for (size_t i = 0U; i <= length(text) + 1U; ++i) {
        cp_board_lex_next(&lexer, &token);
        if ((char)('0' + (int)token.kind) != kinds[count]) {
            break;
        }
        count++;
        if (token.kind == CP_BOARD_END || token.kind == CP_BOARD_BAD) {
            break;
        }
    }
    bool same = (bool)(kinds[count] == '\0'
        && (problem == NULL ? lexer.problem == NULL
            : (lexer.problem != NULL && cp_text_is(lexer.problem, problem))));
    if (!same) {
        failures++;
        printf("FAIL tokens of '%s': token %zu is %d\n", text, count, (int)token.kind);
    }
}

/* The digits are the CpBoardTokenKind values. */
static void test_lexer(void)
{
    static const char open_string[] = "A string has no closing quote on its line.";
    expect_tokens("(a 1 \"b\" |c|)", "1453646" "20", NULL);
    expect_tokens("# comment ( \"\n(a)", "1420", NULL);
    expect_tokens("  \t# comment\r\n(a)\r\n", "1420", NULL);
    expect_tokens("(a #b)", "14420", NULL);
    expect_tokens("(a\n#b)\n)", "1420", NULL);
    expect_tokens("(a# \"x\\\"y\\\\\")", "14320", NULL);
    expect_tokens("(a \"\\n\\t\\x41\\101\")", "14320", NULL);
    expect_tokens("(a \"b\nc\")", "147", open_string);
    expect_tokens("(a \"b", "147", open_string);
    expect_tokens("(a \"b\\\"", "147", open_string);
    expect_tokens("-1 +1 .5 1. 1e5 1e+5 -.5E-3", "55555550", NULL);
    expect_tokens("- + . 1e 1e+ 0x10 1.2.3 1-2 e5", "4444444440", NULL);
    expect_tokens("(\xC3\xA9 \"\xCE\xA9\")", "14320", NULL);
    expect_tokens("(a \xFF)", "147", "A word is not valid UTF-8.");
    expect_tokens("(a \"\xFF\")", "147", "A string is not valid UTF-8.");
    expect_tokens("#\xFF\n(a)", "7", "A comment is not valid UTF-8.");
}

static void test_nul_bytes(void)
{
    static const char in_text[] = "(kicad_pcb\0)";
    static const char in_string[] = "(kicad_pcb (version \"a\0b\"))";
    static const char in_comment[] = "#a\0b\n(kicad_pcb)";
    check(!cp_board_read(in_text, sizeof in_text - 1U, NULL, &info, &error)
          && failed_with(CP_STATUS_INPUT, "malformed_board"), "NUL byte in the file");
    check(!cp_board_read(in_string, sizeof in_string - 1U, NULL, &info, &error)
          && failed_with(CP_STATUS_INPUT, "malformed_board"), "NUL byte in a string");
    check(!cp_board_read(in_comment, sizeof in_comment - 1U, NULL, &info, &error)
          && error.status == CP_STATUS_INPUT, "NUL byte in a comment");
}

static void expect_header(const char *text, CpStatus status, const char *reason)
{
    bool ok = cp_board_read(text, length(text), NULL, &info, &error);
    if (ok || !failed_with(status, reason)) {
        failures++;
        printf("FAIL header '%s': %s\n", text, error.reason);
    }
}

static void test_header(void)
{
    expect_header("", CP_STATUS_INPUT, "not_a_board");
    expect_header("(", CP_STATUS_INPUT, "not_a_board");
    expect_header("kicad_pcb", CP_STATUS_INPUT, "not_a_board");
    expect_header("(kicad_sch (version 1))", CP_STATUS_INPUT, "not_a_board");
    expect_header("(kicad_pcbx (version 1))", CP_STATUS_INPUT, "not_a_board");
    expect_header("PCBNEW-BOARD Version 1", CP_STATUS_INPUT, "not_a_board");
    expect_header("(kicad_pcb (version))", CP_STATUS_INPUT, "malformed_board");
    expect_header("(kicad_pcb (version x))", CP_STATUS_INPUT, "malformed_board");
    expect_header("(kicad_pcb (version -1))", CP_STATUS_INPUT, "malformed_board");
    expect_header("(kicad_pcb (version 9999999999))", CP_STATUS_INPUT, "malformed_board");
    expect_header("(kicad_pcb (version 1 2))", CP_STATUS_INPUT, "malformed_board");
    expect_header("(kicad_pcb (generator))", CP_STATUS_INPUT, "malformed_board");
    expect_header("(kicad_pcb \"", CP_STATUS_INPUT, "malformed_board");
    expect_header("(kicad_pcb)", CP_STATUS_SCOPE, "board_format_older");
    check(info.format == NULL && !info.has_number, "a board without a format number");
    expect_header("(kicad_pcb (version 3) (host pcbnew \"(2013)-x\"))", CP_STATUS_SCOPE,
                  "board_format_older");
    check(cp_text_is(info.generator, "pcbnew") && cp_text_is(info.generator_version, "(2013)-x"),
          "host names the program and version");
    expect_header("(kicad_pcb (version 3) (host pcbnew))", CP_STATUS_SCOPE,
                  "board_format_older");
    expect_header("(kicad_pcb (version 99999999) (generator \"a\") (generator_version \"99.1\") (new_item))",
                  CP_STATUS_SCOPE, "board_format_newer");
    check(info.number == 99999999U && strstr(error.message, "a 99.1") != NULL,
          "a newer format names its generator version");
    check(!cp_board_read(NULL, 0U, NULL, &info, &error), "a board without text");
}

static void test_writer(void)
{
    const CpBoardFormat *format = cp_board_format_find((uint32_t)FORMAT);
    check(format != NULL && cp_board_format_count() >= 1U
          && cp_board_format_at(cp_board_format_count()) == NULL
          && cp_board_format_find(1U) == NULL, "the format table");
    check(cp_board_format_upgrade(0U)->writer_count > 0U
          && cp_board_format_upgrade(UINT32_MAX) == cp_board_format_newest(),
          "the format to convert an older board to");
    check(cp_board_format_writer(format, "pcbnew", "10.0"), "the tested generator");
    check(!cp_board_format_writer(format, "pcbnew", "10.99")
          && !cp_board_format_writer(format, "other", "10.0")
          && !cp_board_format_writer(NULL, "pcbnew", "10.0"), "other generators");
    check(read_body("") && !info.read_only, "a board from the tested generator");
    int written = snprintf(scratch, sizeof scratch,
        "(kicad_pcb (version %d) (generator \"tool\") (generator_version \"1\"))", FORMAT);
    check(written > 0 && cp_board_read(scratch, (size_t)written, NULL, &info, &error)
          && info.read_only, "another generator makes the board read-only");
}

static void test_unknown_items(void)
{
    check(!read_body("(footprint \"a\" (pad \"1\" smd rect (foo 1) (foo 2)) (pad \"2\" smd rect (foo (bar))))\n")
          && failed_with(CP_STATUS_SCOPE, "unknown_board_items"), "an unknown list");
    check(info.unknown.listed == 1U && info.unknown.total == 3U && info.unknown.items[0].count == 3U
          && cp_text_is(info.unknown.items[0].path, "kicad_pcb/footprint/pad/foo")
          && info.unknown.items[0].line == 5U && info.unknown.items[0].column == 35U
          && info.line == 5U, "the place and count of an unknown list");
    check(!read_body("(segment (locked maybe))") && info.unknown.items[0].kind == CP_BOARD_UNKNOWN_WORD
          && cp_text_is(info.unknown.items[0].path, "kicad_pcb/segment/locked/maybe"), "an unknown word");
    check(!read_body("(segment \"x\")") && info.unknown.items[0].kind == CP_BOARD_UNKNOWN_VALUE,
          "an unknown value");
    check(!read_body("(segment (start 1 2 3))") && info.unknown.items[0].kind == CP_BOARD_UNKNOWN_VALUE,
          "one value too many");
    check(!read_body("(*word 1)") && info.unknown.total == 1U, "a rule name is not a word");
    check(!read_body("(segment (width 1e999))")
          && failed_with(CP_STATUS_INPUT, "malformed_board"), "a length outside the range");
    char body[TEXT_CAP / 2];
    size_t used = 0U;
    for (int i = 0; i < CP_BOARD_MAX_UNKNOWN + 8; ++i) {
        int written = snprintf(body + used, sizeof body - used, "(new_%d)", i);
        used += written > 0 ? (size_t)written : 0U;
    }
    check(!read_body(body) && info.unknown.truncated
          && info.unknown.listed == (size_t)CP_BOARD_MAX_UNKNOWN
          && info.unknown.total == (size_t)CP_BOARD_MAX_UNKNOWN + 8U, "a bounded list with a total");
}

/* KiCad writes an empty group in jumper_pad_groups. The format data allows a
 * list without a name there, and in no other list of the KiCad 10 format. */
static void test_nameless_lists(void)
{
    static const char *const valid[] = {
        "()", "() (\"1\" \"2\")", "(\"1\" \"2\") ()", "() () ()",
        "( )", "(\n)", "(\"1\") () (\"2\") () (\"3\")"
    };
    static const char *const invalid[] = {
        "((\"1\"))", "(())", "() \"1\"", "(1)", "(|)", "() (a)"
    };
    char body[256];
    for (size_t i = 0U; i < sizeof valid / sizeof valid[0]; ++i) {
        check(snprintf(body, sizeof body, "(footprint \"f\" (jumper_pad_groups %s))", valid[i]) > 0
              && read_body(body) && info.unknown.total == 0U && info.counts[0] == 1U, valid[i]);
    }
    for (size_t i = 0U; i < sizeof invalid / sizeof invalid[0]; ++i) {
        check(snprintf(body, sizeof body, "(footprint \"f\" (jumper_pad_groups %s))", invalid[i]) > 0
              && !read_body(body) && failed_with(CP_STATUS_SCOPE, "unknown_board_items"), invalid[i]);
    }
    check(!read_body("(footprint \"f\" (net_tie_pad_groups () ()))") && info.unknown.listed == 1U
          && info.unknown.items[0].kind == CP_BOARD_UNKNOWN_LIST && info.unknown.items[0].count == 2U
          && cp_text_is(info.unknown.items[0].path, "kicad_pcb/footprint/net_tie_pad_groups/*none"),
          "the path of a list without a name");
    check(!read_body("(") && failed_with(CP_STATUS_INPUT, "malformed_board"),
          "the file ends in place of a name");
}

static bool starts_with(const char *text, size_t len, const char *start)
{
    size_t size = length(start);
    return (bool)(len >= size && memcmp(text, start, size) == 0);
}

/* Add "()" as the first content of every list that KiCad wrote on more than one
 * line. Only jumper_pad_groups can contain it. The name of each list comes from
 * the text, not from the reader. */
static void test_nameless_places(const CpBoardWorkspace *board, CpBoardWorkspace *work)
{
    size_t start = 0U;
    size_t accepted = 0U;
    size_t refused = 0U;
    size_t wrong = 0U;
    for (size_t end = 0U; end + 1U < board->len; ++end) {
        if (board->data[end] != '\n') {
            continue;
        }
        while (start < end && board->data[start] == '\t') {
            start++;
        }
        const char *line = board->data + start;
        size_t len = end - start;
        start = end + 1U;
        if (len < 2U || line[0] != '(' || line[len - 1U] == ')') {
            continue;
        }
        bool allowed = starts_with(line, len, "(jumper_pad_groups");
        memcpy(work->data, board->data, end);
        memcpy(work->data + end, "()", 2U);
        memcpy(work->data + end + 2U, board->data + end, board->len - end);
        bool read = cp_board_read(work->data, board->len + 2U, NULL, &info, &error);
        wrong += read == allowed && (read || error.status != CP_STATUS_OK) ? 0U : 1U;
        accepted += read ? 1U : 0U;
        refused += read ? 0U : 1U;
    }
    check(wrong == 0U && accepted == 1U && refused > 500U,
          "an empty list is valid only as a jumper pad group");
}

/* KiCad skips a list that only a legacy rule for every name accepts. The reader
 * accepts it and names it, so a new KiCad item there is visible. */
static void test_skipped_items(void)
{
    static const char *const places[] = {
        "(general (new_item 1) (new_item (deeper 2)))",
        "(setup (stackup (new_item 1) (new_item (deeper 2))))",
        "(setup (stackup (layer \"F.Cu\" (new_item 1) (new_item (deeper 2)))))",
        "(setup (pcbplotparams (new_item 1) (new_item (deeper 2))))",
        "(footprint \"f\" (units (new_item 1) (new_item (deeper 2))))",
        "(footprint \"f\" (units (unit (new_item 1) (new_item (deeper 2)))))"
    };
    static const char *const paths[] = {
        "kicad_pcb/general/new_item", "kicad_pcb/setup/stackup/new_item",
        "kicad_pcb/setup/stackup/layer/new_item", "kicad_pcb/setup/pcbplotparams/new_item",
        "kicad_pcb/footprint/units/new_item", "kicad_pcb/footprint/units/unit/new_item"
    };
    for (size_t i = 0U; i < sizeof places / sizeof places[0]; ++i) {
        check(read_body(places[i]) && info.skipped.total == 2U && info.skipped.listed == 1U
              && info.skipped.items[0].count == 2U
              && cp_text_is(info.skipped.items[0].path, paths[i]), places[i]);
    }
    check(read_body("(general (thickness 1.6)) (generated (type a) (own_name 1))")
          && info.skipped.total == 0U, "a defined item is not a skipped item");
}

static bool read_nested(size_t lists, char *text)
{
    size_t used = 0U;
    for (size_t i = 0U; i < lists; ++i) {
        text[used++] = '(';
        text[used++] = 'x';
    }
    for (size_t i = 0U; i < lists; ++i) {
        text[used++] = ')';
    }
    text[used] = '\0';
    return read_body(text);
}

static void test_structure(void)
{
    static char deep[8192];
    check(!read_nested((size_t)CP_BOARD_MAX_DEPTH - 1U, deep)
          && failed_with(CP_STATUS_SCOPE, "unknown_board_items")
          && info.depth == (size_t)CP_BOARD_MAX_DEPTH, "the largest depth");
    check(!read_nested((size_t)CP_BOARD_MAX_DEPTH, deep)
          && failed_with(CP_STATUS_INPUT, "limit_exceeded"), "one list too deep");
    check(!read_nested(2000U, deep) && failed_with(CP_STATUS_INPUT, "limit_exceeded"),
          "much too deep");
    check(!read_body("(net 1 \"a\"") && failed_with(CP_STATUS_INPUT, "malformed_board"),
          "an open list at the end");
    check(!read_body(") (segment") && failed_with(CP_STATUS_INPUT, "malformed_board")
          && info.line == 5U, "text after the board");
    check(!read_body("()") && failed_with(CP_STATUS_SCOPE, "unknown_board_items"), "an empty list");
    check(!read_body("((a))") && failed_with(CP_STATUS_SCOPE, "unknown_board_items")
          && info.unknown.total == 1U, "a list in the place of a name");
    check(!read_body("(net \"a") && failed_with(CP_STATUS_INPUT, "malformed_board"),
          "an open string");
    check(!read_body("(\"a") && failed_with(CP_STATUS_INPUT, "malformed_board"),
          "an open string as a list name");
}

/* Each shorter file must fail. The board is complete only at its last ')'. */
static void test_truncation(const CpBoardWorkspace *board)
{
    size_t complete = board->len;
    size_t accepted = 0U;
    size_t tested = 0U;
    size_t limited = 0U;
    while (complete > 0U && board->data[complete - 1U] != ')') {
        complete--;
    }
    for (size_t len = 0U; len < complete;
         len += len < (size_t)TRUNCATE_ALL || len + (size_t)TRUNCATE_ALL > complete
             ? 1U : (size_t)TRUNCATE_STEP) {
        tested++;
        accepted += cp_board_read(board->data, len, NULL, &info, &error) ? 1U : 0U;
        limited += error.status == CP_STATUS_OK ? 1U : 0U;
    }
    check(accepted == 0U && limited == 0U && tested > 3000U, "every truncated board fails");
    check(cp_board_read(board->data, complete, NULL, &info, &error)
          && cp_board_read(board->data, board->len, NULL, &info, &error),
          "the complete board");
}

static bool find_track(const CpBoardWorkspace *board, const char *uuid,
                       CpBoardTrack *track)
{
    CpBoardQuery query = {uuid, NULL, 0U};
    return (bool)(cp_board_read(board->data, board->len, &query, &info, &error)
                  && cp_board_track_read(board->data, &info, track, &error));
}

static void test_tracks(const CpBoardWorkspace *board)
{
    CpBoardTrack track;
    check(find_track(board, track_uuid, &track) && track.width == 250000
          && track.end_x == 10123456 && track.end_y == 170000000
          && cp_text_is(info.object.type, "segment"), "read a segment");
    check(find_track(board, "11111111-AAAA-4AAA-8AAA-000000000002", &track)
          && cp_text_is(info.object.type, "arc"), "read an arc with an uppercase UUID");
    check(!find_track(board, "11111111-aaaa-4aaa-8aaa-000000000003", &track)
          && failed_with(CP_STATUS_INPUT, "object_not_a_track"), "a group is not a track");
    check(!find_track(board, "11111111-aaaa-4aaa-8aaa-00000000000", &track)
          && failed_with(CP_STATUS_INPUT, "object_not_found"), "a part of a UUID");
    check(!find_track(board, "11111111-aaaa-4aaa-8aaa-0000000000011", &track)
          && failed_with(CP_STATUS_INPUT, "object_not_found"), "a longer UUID");
}

static bool track_in_body(const char *body, const char *uuid, CpBoardTrack *track)
{
    CpBoardWorkspace board = {scratch, sizeof scratch, make_board(body), 0U, NULL, 0U};
    return find_track(&board, uuid, track);
}

static void test_track_faults(void)
{
    CpBoardTrack track;
    check(track_in_body("(segment (start 1 2) (end 3 4) (width 5) (uuid a))", "a", &track)
          && track.start_x == 1000000 && track.start_y == 2000000
          && track.end_x == 3000000 && track.end_y == 4000000
          && scratch[track.width_start] == '5'
          && track.width_end == track.width_start + 1U, "an unquoted UUID");
    check(!track_in_body("(segment (start 1 2) (end 3 4) (width 5) (uuid a))"
                         "(segment (start 1 2) (end 3 4) (width 5) (uuid a))", "a", &track)
          && failed_with(CP_STATUS_INPUT, "object_ambiguous"), "a duplicate UUID");
    check(!track_in_body("(segment (start 1 2) (end 3 4) (width 5) (uuid a))"
                         "(footprint \"f\" (pad \"1\" smd rect (uuid \"A\")))", "a", &track)
          && failed_with(CP_STATUS_INPUT, "object_ambiguous"), "a pad with the same UUID");
    check(!track_in_body("(segment (start 1 2) (end 3 4) (width 5) (uuid a))"
                         "(arc (width 5) (uuid a)) (via (uuid a))", "a", &track)
          && failed_with(CP_STATUS_INPUT, "object_ambiguous") && info.object.matches == 3U,
          "three objects with one UUID");
    check(track_in_body("(segment (start 1 2) (end 3 4) (width 5) (uuid a))"
                        "(group \"\" (uuid b) (members a))", "a", &track),
          "a group member is not another object");
    check(!track_in_body("(segment (start 1 2) (end 3 4) (uuid a))", "a", &track)
          && failed_with(CP_STATUS_INPUT, "object_incomplete"), "a track without a width");
    check(!track_in_body("(segment (start 1 2) (end 3 4) (width 5) (width 6) (uuid a))", "a", &track)
          && failed_with(CP_STATUS_INPUT, "object_incomplete"), "a track with two widths");
    check(!track_in_body("(segment (start 1) (end 3 4) (width 5) (uuid a))", "a", &track)
          && failed_with(CP_STATUS_INPUT, "object_incomplete"), "a track with half a point");
}

static void copy_text(const CpBoardWorkspace *from, CpBoardWorkspace *to)
{
    for (size_t i = 0U; i < from->len; ++i) {
        to->data[i] = from->data[i];
    }
    to->len = from->len;
}

typedef struct {
    const char *text;
    size_t before;
    size_t after;
    bool valid;
    const char *label;
} EditCase;

/* Compare the complete edited board with the original: the bytes before the
 * edit, the new text and all bytes after the edit. */
static bool exact_result(const CpBoardWorkspace *board, const CpBoardWorkspace *work,
                         const CpBoardEdit *edit)
{
    size_t added = length(edit->text);
    size_t tail = board->len - edit->end;
    if (work->len != edit->start + added + tail) {
        return false;
    }
    return (bool)(memcmp(work->data, board->data, edit->start) == 0
        && memcmp(work->data + edit->start, edit->text, added) == 0
        && memcmp(work->data + edit->start + added, board->data + edit->end, tail) == 0);
}

/* Apply one text to the width of the track, or to a larger range. */
static void run_edit(const CpBoardWorkspace *board, CpBoardWorkspace *work,
                     const EditCase *test)
{
    CpBoardTrack track;
    CpBoardQuery query = {track_uuid, NULL, 0U};
    copy_text(board, work);
    bool found = find_track(work, track_uuid, &track);
    CpBoardInfo first = info;
    CpBoardEdit edit = {track.width_start - test->before, track.width_end + test->after,
                        test->text};
    bool ok = cp_board_edit_apply(work, &edit, &query, &first, &second, &error);
    check((bool)(found && ok == test->valid
                 && (ok ? exact_result(board, work, &edit)
                     : failed_with(CP_STATUS_SCOPE, "edit_refused"))), test->label);
}

static void test_edits(const CpBoardWorkspace *board, CpBoardWorkspace *work)
{
    static const char long_text[] =
        "0.25                                                                "
        "                                                                    ";
    static const EditCase cases[] = {
        {"2", 0U, 0U, true, "a much shorter width"},
        {"0.3", 0U, 0U, true, "a shorter width"},
        {"0.35", 0U, 0U, true, "a width of the same length"},
        {"1.234", 0U, 0U, true, "a longer width"},
        {"1000.123456", 0U, 0U, true, "a much longer width"},
        {"0.2) (foo 1", 0U, 0U, false, "an undefined list"},
        {"0.2 thick", 0U, 0U, false, "an undefined word"},
        {"0.2) (locked maybe", 0U, 0U, false, "an undefined value of a list"},
        {"0.2)) (segment (width 1", 0U, 0U, false, "a second object"},
        {"0.2)", 0U, 0U, false, "one closing parenthesis too many"},
        {"(", 0U, 0U, false, "one opening parenthesis too many"},
        {"\"", 0U, 0U, false, "an open string"},
        {"0.25", 200U, 0U, false, "a range that starts before the object"},
        {"0.25", 0U, 2000U, false, "a range that ends after the object"},
        {long_text, 0U, 0U, false, "a text that is too long"}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        run_edit(board, work, &cases[i]);
    }
    /* The same number of objects is not enough: the object must keep its place. */
    CpBoardTrack track;
    CpBoardQuery query = {track_uuid, NULL, 0U};
    copy_text(board, work);
    check(find_track(work, track_uuid, &track), "find the track again");
    CpBoardEdit edit = {track.width_start, track.width_end, "0.3"};
    CpBoardInfo missing = info;
    missing.object.matches = 0U;
    check(!cp_board_edit_apply(work, &edit, &query, &missing, &second, &error)
          && failed_with(CP_STATUS_SCOPE, "edit_refused"), "an edit without an object");
}

static void test_workspace(const char *work)
{
    CpBoardWorkspace board;
    char path[CP_PATH_CAP];
    check(!cp_board_workspace_open(&board, work, &error) && board.data == NULL
          && failed_with(CP_STATUS_INPUT, "unreadable_board"), "a directory is not a board");
    check(snprintf(path, sizeof path, "%s/no-board.kicad_pcb", work) > 0
          && !cp_board_workspace_open(&board, path, &error)
          && failed_with(CP_STATUS_INPUT, "missing_board"), "a missing file");
    check(snprintf(path, sizeof path, "%s/large.kicad_pcb", work) > 0, "the large path");
    FILE *file = fopen(path, "wb");
    bool written = (bool)(file != NULL && fseek(file, (long)CP_BOARD_MAX_BYTES, SEEK_SET) == 0
                          && fputc('x', file) != EOF);
    written = (bool)(file != NULL && fclose(file) == 0 && written);
    check(written && !cp_board_workspace_open(&board, path, &error)
          && failed_with(CP_STATUS_INPUT, "limit_exceeded"), "a file above the size limit");
    check(remove(path) == 0, "remove the large file");
    cp_board_workspace_release(&board);
    cp_board_workspace_release(NULL);
}

int main(int argc, char **argv)
{
    CpBoardWorkspace board;
    CpBoardWorkspace work;
    char path[CP_PATH_CAP];
    cp_error_clear(&error);
    if (argc != 3 || snprintf(path, sizeof path, "%s/kicad-10/current/all-objects.kicad_pcb",
                              argv[1]) <= 0) {
        return 2;
    }
    test_lengths();
    test_random_lengths();
    test_widths();
    test_lexer();
    test_nul_bytes();
    test_header();
    test_writer();
    test_unknown_items();
    test_nameless_lists();
    test_skipped_items();
    test_structure();
    test_track_faults();
    test_workspace(argv[2]);
    if (cp_board_workspace_open(&board, path, &error)
        && cp_board_workspace_open(&work, path, &error)) {
        test_truncation(&board);
        test_tracks(&board);
        test_nameless_places(&board, &work);
        test_edits(&board, &work);
        cp_board_workspace_release(&work);
        cp_board_workspace_release(&board);
    } else {
        check(false, "open the board fixture");
    }
    if (failures != 0) {
        return 1;
    }
    return puts("PASS unit_board") == EOF ? 1 : 0;
}
