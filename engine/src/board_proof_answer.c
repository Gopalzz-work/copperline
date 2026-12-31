#include "board_proof_answer.h"
#include <string.h>
#include "json_scan.h"
#include "text.h"

#define COMPLETE "a complete file that KiCad can open"
#define SAME_FILES "the same files from the start to the end"
#define KICAD_ANSWER "one complete report of this KiCad about this board"
#define TESTED "one installation of a tested KiCad version"
#define DOCUMENTED "the limits in docs/requirements.md"
#define SEARCH "the limits of the search in docs/inspect-cli.md"

/* A rule with a part of the message is before the general rule for its reason. */
static const CpRefusalRule rules[] = {
    {"usage", "--from needs", "arguments", CP_REFUSAL_ARGUMENT, NULL, "a whole number"},
    {"usage", "--limit needs", "arguments", CP_REFUSAL_ARGUMENT, NULL,
     "a whole number from 1"},
    {"usage", "--report needs", "arguments", CP_REFUSAL_ARGUMENT, NULL, "short or full"},
    {"usage", "--baseline needs", "arguments", CP_REFUSAL_ARGUMENT, NULL,
     "the path of a .kicad_pcb file"},
    {"usage", NULL, "arguments", CP_REFUSAL_ARGUMENT, NULL,
     "the options of the usage line, each one time with a value of 1 to 1023 bytes"},
    /* The board and its project. */
    {"path_escape", NULL, "path", CP_REFUSAL_FILE, "a file outside the permitted directory",
     "files in the project directory"},
    {"invalid_board_path", NULL, "path", CP_REFUSAL_FILE, "a name that cannot be used",
     "a name that ends with .kicad_pcb"},
    {"linked_board", NULL, "path", CP_REFUSAL_FILE, "a link or another spelling",
     "the path of the file itself"},
    {"linked_project", NULL, "project_file", CP_REFUSAL_FILE, "a link or another spelling",
     "a project file with the name of the board"},
    {"missing_project", NULL, "project_file", CP_REFUSAL_FILE, "no project file",
     "a project file with the name of the board"},
    {"invalid_project_path", NULL, "path", CP_REFUSAL_FILE, "a path that cannot be used",
     "a path with usual characters, and names of at most 255 bytes"},
    {"unreadable_project", NULL, "project_file", CP_REFUSAL_FILE, "a file that cannot be read",
     COMPLETE},
    {"malformed_project", NULL, "project_file", CP_REFUSAL_FILE,
     "text that is not a complete project", COMPLETE},
    {"invalid_project", NULL, "project_file", CP_REFUSAL_FILE,
     "settings with an unknown form", COMPLETE},
    {"unsupported_top_level_sheet", NULL, "sheets", CP_REFUSAL_FILE,
     "another top-level sheet", "only the root sheet of the project"},
    {"unsupported_drawing_sheet", NULL, "drawing_sheet", CP_REFUSAL_FILE,
     "a file outside the project", "a file in the project directory"},
    {"unsupported_library_table", NULL, "library_table", CP_REFUSAL_FILE,
     "a table that cannot be copied", "only libraries, with ${KIPRJMOD} or a complete path"},
    {"missing_file", NULL, "project_files", CP_REFUSAL_FILE, "0 found", "exactly 1"},
    {"unreadable_file", NULL, "project_files", CP_REFUSAL_FILE, "a file that cannot be read",
     "a readable file in the project directory"},
    {"project_changed", NULL, "project_files", CP_REFUSAL_FILE, "a file that changed",
     SAME_FILES},
    {"missing_sheet", NULL, "sheets", CP_REFUSAL_FILE, "0 found", "exactly 1"},
    {"unreadable_sheet", NULL, "sheets", CP_REFUSAL_FILE, "a file that cannot be read",
     COMPLETE},
    {"malformed_sheet", NULL, "sheets", CP_REFUSAL_FILE, "text that is not a complete sheet",
     COMPLETE},
    {"unsupported_format", NULL, "sheets", CP_REFUSAL_FILE, "another file format",
     "a format of the tested KiCad version"},
    {"invalid_profile", NULL, "toolchain_file", CP_REFUSAL_FILE,
     "a copperline-toolchain.json that cannot be used", COMPLETE},
    {"canary_name_used", NULL, "test_names", CP_REFUSAL_FILE, "1 or more found",
     "no use of the name copperline_canary or its UUID"},
    {"temporary_in_project", NULL, "temporary_directory", CP_REFUSAL_FILE,
     "a directory in the project", "a directory outside the project"},
    {"invalid_destination", NULL, "temporary_directory", CP_REFUSAL_FILE,
     "a directory in the libraries of KiCad, or libraries that cannot be examined",
     "a directory outside the libraries of each installed KiCad"},
    /* Sizes. */
    {"limit_exceeded", "report of the design", "report_size", CP_REFUSAL_FILE,
     "more than the limit", DOCUMENTED},
    {"limit_exceeded", "oolchain", "toolchain_file", CP_REFUSAL_FILE,
     "more than the limit", DOCUMENTED},
    {"limit_exceeded", "search for KiCad", "kicad_search", CP_REFUSAL_FILE,
     "more than the limit", SEARCH},
    {"limit_exceeded", "environment value", "machine_settings", CP_REFUSAL_FILE,
     "more than the limit", "8192 bytes"},
    /* The same as the rules of the board reader, which are after these ones. */
    {"limit_exceeded", "256 MiB", "board_size", CP_REFUSAL_FILE,
     "more than 268435456 bytes", "268435456 bytes"},
    {"limit_exceeded", "nested deeper", "board_depth", CP_REFUSAL_FILE,
     "65 levels or more", "64 levels"},
    {"limit_exceeded", NULL, "project_size", CP_REFUSAL_FILE, "more than the limit",
     DOCUMENTED},
    /* KiCad. */
    {"invalid_setting", NULL, "machine_settings", CP_REFUSAL_FILE,
     "a value that cannot be used", "the values in docs/requirements.md"},
    {"missing_cli", NULL, "kicad_found", CP_REFUSAL_FILE, "0 found", TESTED},
    {"unsupported_version", NULL, "kicad_version", CP_REFUSAL_FILE, "another version", TESTED},
    {"ambiguous_toolchain", NULL, "kicad_found", CP_REFUSAL_FILE, "2 or more found", TESTED},
    {"recorded_missing", NULL, "kicad_found", CP_REFUSAL_FILE,
     "not the KiCad that the project names", TESTED},
    {"library_mismatch", NULL, "kicad_libraries", CP_REFUSAL_FILE,
     "libraries of another version", "the libraries of the selected KiCad"},
    {"toolchain_changed", NULL, "kicad_found", CP_REFUSAL_FILE, "2 installations",
     "one KiCad for the two boards"},
    {"unreadable_directory", NULL, "kicad_search", CP_REFUSAL_FILE,
     "a directory that cannot be read", TESTED},
    {"unreadable_libraries", NULL, "kicad_libraries", CP_REFUSAL_FILE,
     "tables that cannot be read", "the libraries of the selected KiCad"},
    {"probe_failed", NULL, "kicad_starts", CP_REFUSAL_FILE, "no version from KiCad", TESTED},
    {"timeout", NULL, "time_limit", CP_REFUSAL_FILE, "more time than the limit",
     "COPPERLINE_KICAD_TIMEOUT_MS"},
    {"kicad_timeout", NULL, "time_limit", CP_REFUSAL_FILE, "more time than the limit",
     "30 times COPPERLINE_KICAD_TIMEOUT_MS"},
    {"stopped", NULL, "stop_request", CP_REFUSAL_FILE, "1 request to stop",
     "no request before the end"},
    {"kicad_start_failed", NULL, "kicad_starts", CP_REFUSAL_FILE, "a program that did not start",
     KICAD_ANSWER},
    {"kicad_exit", NULL, "kicad_exit", CP_REFUSAL_FILE, "an exit code above 0", "exit code 0"},
    {"kicad_signal", NULL, "kicad_exit", CP_REFUSAL_FILE, "an end by a signal", "exit code 0"},
    {"kicad_no_output", NULL, "kicad_report", CP_REFUSAL_FILE, "no report", KICAD_ANSWER},
    {"kicad_output_limit", NULL, "report_size", CP_REFUSAL_FILE, "more than the limit",
     DOCUMENTED},
    {"drc_invalid", NULL, "kicad_report", CP_REFUSAL_FILE, "a report that is not complete",
     KICAD_ANSWER},
    {"drc_schema", NULL, "kicad_report", CP_REFUSAL_FILE, "a report with an unknown form",
     KICAD_ANSWER},
    {"drc_partial", NULL, "kicad_report", CP_REFUSAL_FILE, "a report without all severities",
     KICAD_ANSWER},
    {"drc_other_release", NULL, "kicad_report", CP_REFUSAL_FILE, "a report of another version",
     KICAD_ANSWER},
    {"drc_other_source", NULL, "kicad_report", CP_REFUSAL_FILE, "a report about another board",
     KICAD_ANSWER},
    {"saved_board", NULL, "saved_board", CP_REFUSAL_FILE, "a board that cannot be used",
     "a board of a tested KiCad version"},
    {"zone_form", NULL, "saved_board", CP_REFUSAL_FILE, "a filled zone with an unknown form",
     "the form of a tested KiCad version"},
    {"invalid_board", NULL, "saved_board", CP_REFUSAL_FILE, "text with an unknown form",
     COMPLETE},
    /* The private directory. */
    {"path_too_long", NULL, "temporary_directory", CP_REFUSAL_FILE, "a path that is too long",
     "1023 bytes"},
    {"write_failed", NULL, "write", CP_REFUSAL_FILE, "not all bytes written", "all bytes"},
    {"cleanup_failed", "directory is removed", "write", CP_REFUSAL_FILE,
     "a directory that did not close", "a directory that closes without an error"},
    {"cleanup_failed", NULL, "write", CP_REFUSAL_FILE, "a private directory that stays",
     "no private directory"}
};

const CpRefusalTable cp_proof_refusals = {
    rules, sizeof rules / sizeof rules[0], &cp_board_refusals
};

/* The most bytes of a KiCad text as it is in this report, and the most objects of a
 * finding. The complete record has all of them. */
enum { TEXT_CAP = 250, OBJECTS_MAX = 8 };

/* The entries in their order: what fails is first. */
typedef enum {
    PART_FAILED_PROBLEMS = 0,
    PART_BLOCKING = 1,
    PART_OTHER_PROBLEMS = 2,
    PART_OTHER = 3,
    PART_EARLIER = 4,
    PART_COUNT = 5
} Part;

static bool in_part(const CpProofResult *result, Part part, size_t index) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpProofFinding *finding = index < result->findings.count
        ? &result->findings.items[index] : NULL;
    switch (part) {
    case PART_FAILED_PROBLEMS:
        return (bool)(result->problems[index].verdict == CP_PROOF_FAIL);
    case PART_OTHER_PROBLEMS:
        return (bool)(result->problems[index].verdict != CP_PROOF_FAIL);
    case PART_BLOCKING:
        return (bool)(finding != NULL && cp_drc_blocks(finding->finding));
    case PART_OTHER:
        return (bool)(finding != NULL && !cp_drc_blocks(finding->finding));
    case PART_EARLIER:
    case PART_COUNT:
    default:
        return (bool)(result->earlier.items[index].change != CP_PROOF_NO_COMPARISON);
    }
}

static size_t part_size(const CpProofResult *result, Part part)
{
    if (part == PART_FAILED_PROBLEMS || part == PART_OTHER_PROBLEMS) {
        return result->problem_count;
    }
    if (part == PART_EARLIER) {
        return result->compared ? result->earlier.count : 0U;
    }
    return result->findings.count;
}

static size_t count_entries(const CpProofResult *result)
{
    size_t total = 0U;
    for (int part = 0; part < (int)PART_COUNT; ++part) {
        for (size_t i = 0U; i < part_size(result, (Part)part); ++i) {
            total += in_part(result, (Part)part, i) ? 1U : 0U;
        }
    }
    return total;
}

static void put_text(CpBoardJson *json, const char *name, const char *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_board_json_field(json, name);
    cp_board_json_string(json, value);
}

static void put_number(CpBoardJson *json, const char *name, size_t value)
{
    if (value > 0U) {
        cp_board_json_field(json, name);
        cp_board_json_uint(json, (unsigned long long)value);
    }
}

static void put_flag(CpBoardJson *json, const char *name, bool value)
{
    cp_board_json_field(json, name);
    cp_board_json_bool(json, value);
}

static void put_problem(CpBoardJson *json, const CpProofProblem *problem)
{
    cp_board_json_first(json, "kind");
    cp_board_json_string(json, "problem");
    put_text(json, "verdict", cp_proof_verdict_name(problem->verdict));
    put_text(json, "code", cp_proof_code_name(problem->code));
    if (problem->subject[0] != '\0') {
        put_text(json, "subject", problem->subject);
    }
    put_number(json, problem->code == CP_PROOF_RULES_NOT_UNDERSTOOD ? "line" : "count",
               problem->count);
    put_number(json, "limit", problem->limit);
    put_text(json, "message", cp_proof_code_message(problem->code));
    cp_board_json_raw(json, "}");
}

/* Keep the characters that have a place. An escape has more bytes than its
 * character, and a byte outside ASCII counts two times. */
static bool cut_text(char *text)
{
    char part[CP_JSON_CHAR_CAP];
    CpBoardJson size;
    const size_t len = strlen(text);
    size_t at = 0U;
    cp_board_json_init(&size, NULL);
    while (at < len) {
        const size_t used = cp_json_char(&text[at], len - at, part);
        cp_board_json_raw(&size, part);
        if (used == 0U || size.bytes > (size_t)TEXT_CAP) {
            text[at] = '\0';
            return true;
        }
        at += used;
    }
    return false;
}

/* Write a text of the report of KiCad again, so that a character that a person
 * cannot see becomes an escape. Return true if it is too long and was cut. */
static bool put_kicad_text(CpBoardJson *json, const char *name, CpDrcText raw)
{
    /* A character that the scanner cuts at the end is after the last place. */
    char text[TEXT_CAP + 5];
    CpJsonScanner scanner;
    CpJsonToken token = {0};
    CpJsonScanLimits limits;
    if (raw.len == 0U) {
        return false;
    }
    cp_json_scan_limits_default(&limits);
    if (cp_json_scan_init(&scanner, raw.text, raw.len, &limits) != CP_JSON_SCAN_OK
        || cp_json_scan_next(&scanner, &token, text, sizeof text) != CP_JSON_SCAN_OK
        || token.kind != CP_JSON_TOKEN_STRING) {
        return false;
    }
    const bool cut = cut_text(text);
    put_text(json, name, text);
    return cut;
}

/* A number of the report of KiCad. */
static void put_place(CpBoardJson *json, const char *name, CpDrcText raw)
{
    char text[32];
    if (raw.len == 0U || raw.len >= sizeof text) {
        return;
    }
    for (size_t i = 0U; i < raw.len; ++i) {
        text[i] = raw.text[i];
    }
    text[raw.len] = '\0';
    cp_board_json_field(json, name);
    cp_board_json_raw(json, text);
}

static void put_objects(CpBoardJson *json, const CpProofFinding *item)
{
    const CpDrcFinding *finding = item->finding;
    char uuid[CP_DRC_UUID_CAP];
    cp_board_json_field(json, "objects");
    cp_board_json_raw(json, "[");
    for (size_t i = 0U; i < finding->item_count && i < (size_t)OBJECTS_MAX; ++i) {
        if (i > 0U) {
            cp_board_json_raw(json, ",");
        }
        if (cp_proof_uuid(&item->report->items[finding->first_item + i], uuid)) {
            cp_board_json_string(json, uuid);
        } else {
            cp_board_json_raw(json, "null");
        }
    }
    cp_board_json_raw(json, "]");
    if (finding->item_count > (size_t)OBJECTS_MAX) {
        put_number(json, "object_count", finding->item_count);
    }
}

static void put_violation(CpBoardJson *json, const CpProofFinding *item, bool earlier)
{
    const CpDrcFinding *finding = item->finding;
    bool cut = false;
    cp_board_json_first(json, "kind");
    cp_board_json_string(json, earlier ? "earlier_violation" : "violation");
    put_text(json, "check", cp_drc_key(item->report, finding->check));
    put_text(json, "severity", finding->severity == CP_DRC_ERROR ? "error" : "warning");
    if (!earlier) {
        put_flag(json, "blocking", cp_drc_blocks(finding));
    }
    if (finding->excluded) {
        put_flag(json, "excluded", true);
        cut = put_kicad_text(json, "exclusion_comment", finding->comment);
    }
    if (item->hidden) {
        put_flag(json, "hidden", true);
    }
    if (item->change != CP_PROOF_NO_COMPARISON) {
        put_text(json, "change", cp_proof_change_name(item->change));
    }
    if (put_kicad_text(json, "description", finding->description) || cut) {
        put_flag(json, "cut", true);
    }
    put_place(json, "x_mm", finding->x);
    put_place(json, "y_mm", finding->y);
    put_objects(json, item);
    cp_board_json_raw(json, "}");
}

static void put_entry(CpBoardJson *json, const CpProofResult *result, Part part, // NOLINT(bugprone-easily-swappable-parameters)
                      size_t index)
{
    if (part == PART_FAILED_PROBLEMS || part == PART_OTHER_PROBLEMS) {
        put_problem(json, &result->problems[index]);
    } else if (part == PART_EARLIER) {
        put_violation(json, &result->earlier.items[index], true);
    } else {
        put_violation(json, &result->findings.items[index], false);
    }
}

/* Write the entries of one part. skip is the number of entries before the
 * page. */
static void put_part(CpBoardJson *json, CpBoardJsonPage *page, const CpProofResult *result,
                     Part part, size_t *skip)
{
    for (size_t i = 0U; i < part_size(result, part) && !page->full; ++i) {
        CpBoardJson size;
        if (!in_part(result, part, i)) {
            continue;
        }
        if (*skip > 0U) {
            *skip -= 1U;
            continue;
        }
        cp_board_json_init(&size, NULL);
        put_entry(&size, result, part, i);
        if (cp_board_json_page_take(json, page, size.bytes)) {
            put_entry(json, result, part, i);
        }
    }
}

static void put_findings(CpBoardJson *json, const CpProofResult *result,
                         const CpProofPage *question)
{
    CpBoardJsonPage page;
    size_t skip = (size_t)question->from;
    const size_t total = count_entries(result);
    cp_board_json_page_open(json, &page, "findings", question->from, question->limit, total);
    for (int part = 0; part < (int)PART_COUNT; ++part) {
        put_part(json, &page, result, (Part)part, &skip);
    }
    cp_board_json_page_close(json, &page, total);
}

static void put_checks(CpBoardJson *json, const CpProofResult *result)
{
    cp_board_json_field(json, "checks");
    for (int state = 0; state <= (int)CP_PROOF_CHECK_NOT_CHECKED; ++state) {
        size_t count = 0U;
        const char *name = cp_proof_state_name((CpProofCheckState)state);
        for (size_t i = 0U; i < result->check_count; ++i) {
            count += result->states[i] == (CpProofCheckState)state ? 1U : 0U;
        }
        if (state == 0) {
            cp_board_json_first(json, name);
        } else {
            cp_board_json_field(json, name);
        }
        cp_board_json_uint(json, (unsigned long long)count);
    }
    cp_board_json_raw(json, "}");
}

static void put_comparison(CpBoardJson *json, const CpProofResult *result)
{
    cp_board_json_field(json, "comparison");
    if (!result->compared) {
        cp_board_json_raw(json, "null");
        return;
    }
    /* An earlier state never makes a violation acceptable. */
    cp_board_json_first(json, "authorizes_release");
    cp_board_json_bool(json, false);
    put_flag(json, "complete", result->comparison_complete);
    for (int change = (int)CP_PROOF_SAME; change <= (int)CP_PROOF_UNKNOWN; ++change) {
        cp_board_json_field(json, cp_proof_change_name((CpProofChange)change));
        cp_board_json_uint(json, (unsigned long long)result->changes[change]);
    }
    cp_board_json_raw(json, "}");
}

bool cp_proof_answer(const CpBoardResult *heading, const CpProofInput *input,
                     const CpProofResult *result, const CpProofPage *page,
                     CpSink *sink)
{
    static const CpBoardHeading title = {"copperline.board-proof-report.v1", "check board"};
    CpBoardJson json;
    cp_board_json_init(&json, sink);
    const bool good = cp_board_report_heading(&json, &title, heading);
    /* Results of Copperline's own checks are never in this document. */
    put_text(&json, "proof", "kicad");
    put_text(&json, "verdict", cp_proof_verdict_name(good ? result->verdict
                                                         : CP_PROOF_NOT_CHECKED));
    if (good) {
        put_text(&json, "kicad_version", input->version);
        if (input->rules_name[0] != '\0') {
            put_text(&json, "rules", input->rules_name);
        }
        put_checks(&json, result);
        put_comparison(&json, result);
        put_findings(&json, result, page);
    }
    return cp_board_json_finish(&json);
}
