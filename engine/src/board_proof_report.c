#include <string.h>
#include "board_proof.h"
#include "text.h"

/* A small JSON writer. The keys and the constant texts need no escape. */
enum { WRITE_DEPTH = 8 };

typedef struct {
    CpSink *sink;
    size_t depth;
    bool used[WRITE_DEPTH];
    char close[WRITE_DEPTH];
} Writer;

/* Write the comma and the key. key is NULL for an array item. */
static void put_key(Writer *w, const char *key)
{
    if (w->depth > 0U) {
        if (w->used[w->depth - 1U]) {
            cp_sink_char(w->sink, ',');
        }
        w->used[w->depth - 1U] = true;
    }
    if (key != NULL) {
        cp_sink_char(w->sink, '"');
        cp_sink_text(w->sink, key);
        cp_sink_text(w->sink, "\":");
    }
}

static void open_container(Writer *w, const char *key, char open, char close) // NOLINT(bugprone-easily-swappable-parameters)
{
    put_key(w, key);
    cp_sink_char(w->sink, open);
    if (w->depth < (size_t)WRITE_DEPTH) {
        w->used[w->depth] = false;
        w->close[w->depth] = close;
        w->depth++;
    }
}

static void put_object(Writer *w, const char *key)
{
    open_container(w, key, '{', '}');
}

static void put_array(Writer *w, const char *key)
{
    open_container(w, key, '[', ']');
}

static void put_end(Writer *w)
{
    if (w->depth > 0U) {
        w->depth--;
        cp_sink_char(w->sink, w->close[w->depth]);
    }
}

static void put_literal(Writer *w, const char *key, const char *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    put_key(w, key);
    cp_sink_text(w->sink, value);
}

static void put_bool(Writer *w, const char *key, bool value)
{
    put_literal(w, key, value ? "true" : "false");
}

static void put_uint(Writer *w, const char *key, size_t value)
{
    char data[32];
    CpText text;
    cp_text_init(&text, data, sizeof data);
    cp_text_uint(&text, (unsigned long long)value);
    put_literal(w, key, data);
}

static void put_character(CpSink *sink, unsigned char c, bool valid)
{
    static const char hex[] = "0123456789abcdef";
    if (c >= 128U && !valid) {
        cp_sink_text(sink, "\\ufffd");
    } else if (c < 32U || c == 127U || c == (unsigned char)'"'
               || c == (unsigned char)'\\') {
        cp_sink_text(sink, "\\u00");
        cp_sink_char(sink, hex[c / 16U]);
        cp_sink_char(sink, hex[c % 16U]);
    } else {
        cp_sink_bytes(sink, (const char *)&c, 1U);
    }
}

/* Write null for an empty text. */
static void put_text(Writer *w, const char *key, const char *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    const size_t len = strlen(value);
    const bool valid = cp_utf8_valid(value, len);
    if (len == 0U) {
        put_literal(w, key, "null");
        return;
    }
    put_key(w, key);
    cp_sink_char(w->sink, '"');
    for (size_t i = 0U; i < len; ++i) {
        put_character(w->sink, (unsigned char)value[i], valid);
    }
    cp_sink_char(w->sink, '"');
}

static const char *const verdict_names[] = {"pass", "not_checked", "fail"};
static const char *const state_names[] = {"passed", "warned", "failed", "ignored",
                                          "no_objects", "no_rule", "unproven",
                                          "not_checked"};
static const char *const change_names[] = {"", "same", "changed", "new", "resolved",
                                           "unknown"};

const char *cp_proof_verdict_name(CpProofVerdict verdict)
{
    return (size_t)verdict < sizeof verdict_names / sizeof verdict_names[0]
        ? verdict_names[verdict] : "not_checked";
}

const char *cp_proof_state_name(CpProofCheckState state)
{
    return (size_t)state < sizeof state_names / sizeof state_names[0]
        ? state_names[state] : "";
}

const char *cp_proof_change_name(CpProofChange change)
{
    return (size_t)change < sizeof change_names / sizeof change_names[0]
        ? change_names[change] : "";
}

static const struct {
    const char *name;
    const char *message;
} codes[] = {
    {"rules_not_loaded",
     "KiCad did not apply the custom rules file. The test rule at its end found nothing, so one part of the file is wrong, or KiCad cannot read UTF-8 texts on this computer. KiCad gives no message about it."},
    {"mandatory_ignored",
     "The severity of this check is \"ignore\" in the project. Set it to \"error\"."},
    {"violations", "KiCad found violations of this check."},
    {"excluded",
     "A person excluded violations of this check in KiCad. An exclusion is not a waiver."},
    {"hidden",
     "A weaker rule, a local clearance or a severity hides violations of a stricter limit in KiCad."},
    {"list_cut",
     "KiCad cut the list of this check at its limit. The number of violations is not known."},
    {"nothing_to_check", "The board has no track, via, copper pad or filled zone."},
    {"parity_not_run",
     "KiCad did not compare the board with the schematic. KiCad gives no message about it in its report."},
    {"rules_not_understood",
     "Copperline cannot compare the limits, because the rules file has an unknown form at this line."},
    {"rule_order",
     "Copperline cannot prove the strictest limit of this constraint. Use values with a unit and one severity, one rule for a length, skew or via count, brackets between && and ||, and the conditions that docs/board-proof.md permits."},
    {"stricter_not_run", "The check with the strictest limits did not run."},
    {"stricter_not_loaded",
     "KiCad did not apply the rules of the check with the strictest limits."},
    {"fills_not_copied",
     "A zone of a footprint is filled. Copperline cannot compare its copper with that of other zones."},
    {"zone_rules",
     "The condition of a rule for clearance or physical_clearance can be different for a filled area and its copy. Copperline cannot compare the filled areas with this rule."},
    {"zero_clearance",
     "The project permits a clearance of 0, and KiCad then does not look for shorts. Set the minimum clearance of the board above 0."},
    {"tuning_profile",
     "A net class has a tuning profile, and the severity of this check is \"ignore\". KiCad then does not check the width and the clearance of the class. Set the severity to \"error\"."},
    {"class_priority",
     "A net has two net classes, and KiCad uses the one with the smaller limit, or only one of their tuning profiles. Give the class with the larger clearance or microvia the higher priority, and use one tuning profile for the net."},
    {"microvia_size",
     "The microvia diameter of a net class is below the minimum of the board, and KiCad then does not use this minimum. Correct the value of the net class."},
    {"pair_clearance",
     "KiCad takes two nets such as V+ and V- as a differential pair, and the gap of the pair replaces the larger clearance of their net class. Give the class its own differential pair gap, or do not use a gap below the clearance."},
    {"negative_clearance",
     "The project has a clearance below 0 for this check, and KiCad then does not do the check. Set the clearance to 0 or more."},
    {"not_examined",
     "KiCad does not examine all objects or distances of the board in this check: a plated pad with other sizes on other layers, a hole that is not in its copper or on no copper layer, a via or pad without a ring on the front, a blind via in a rule area, a text box on copper near a pad, or copper near a solder mask opening."},
    {"place_text",
     "A text of the board or a text variable of the project uses the git revision, the path of the board file, the name of the design variant, a time, a random number, or a name that is made of parts, or KiCad calculates the text of a dimension with the language and the unit of the user. The value is different or not known in the private copy, so KiCad possibly examined another text. Write the value as a usual text. For a dimension, write its value and select a fixed unit, or put it on a layer for documents."},
    {"font_text",
     "The shape of a text in a font of the computer depends on the language and the fonts of each computer, so another computer can make another board. Use the font of KiCad, or convert the text to polygons."},
    {"variant_text",
     "A design variant gives a field another value, and a text on a layer with checks can show this field. KiCad examines only the default variant. Hide the field, or put the text on a layer for documents."},
    {"environment_variable",
     "A text uses a variable that the project does not define, but that the environment of this computer has. KiCad then gives no finding, and the text stays on the board as it is. Define the variable in the project with a usual text, or correct its name."},
    {"library_missing",
     "KiCad did not find the library of a footprint, or \"lib_footprint_issues\" is ignored, so it did not compare each footprint with its library. The project gives a difference the severity \"error\"."},
    {"unknown_check", "The report has a check that Copperline does not know."}
};

_Static_assert(sizeof codes / sizeof codes[0] == (size_t)CP_PROOF_UNKNOWN_CHECK + 1U,
               "each code needs a name");

const char *cp_proof_code_name(CpProofCode code)
{
    return (size_t)code < sizeof codes / sizeof codes[0] ? codes[code].name : "";
}

const char *cp_proof_code_message(CpProofCode code)
{
    return (size_t)code < sizeof codes / sizeof codes[0] ? codes[code].message : "";
}

static void write_problems(Writer *w, const CpProofResult *result)
{
    put_array(w, "problems");
    for (size_t i = 0U; i < result->problem_count; ++i) {
        const CpProofProblem *problem = &result->problems[i];
        put_object(w, NULL);
        put_text(w, "code", cp_proof_code_name(problem->code));
        put_text(w, "verdict", verdict_names[problem->verdict]);
        put_text(w, "subject", problem->subject);
        if (problem->code == CP_PROOF_RULES_NOT_UNDERSTOOD) {
            put_uint(w, "line", problem->count);
        } else if (problem->count > 0U) {
            put_uint(w, "count", problem->count);
        }
        if (problem->limit > 0U) {
            put_uint(w, "limit", problem->limit);
        }
        put_text(w, "message", codes[problem->code].message);
        put_end(w);
    }
    put_end(w);
}

static void write_state(Writer *w, const char *name, CpProofCheckState state,
                        const CpDrcReport *saved, const CpProofResult *result)
{
    put_array(w, name);
    for (size_t i = 0U; i < result->check_count; ++i) {
        if (result->states[i] == state) {
            put_text(w, NULL, cp_drc_key(saved, i));
        }
    }
    put_end(w);
}

/* Each check is in one list, so a missing check is visible. */
static void write_checks(Writer *w, const CpProofInput *input,
                         const CpProofResult *result)
{
    put_object(w, "checks");
    for (size_t state = 0U; state < sizeof state_names / sizeof state_names[0]; ++state) {
        write_state(w, state_names[state], (CpProofCheckState)state, input->reports.saved,
                    result);
    }
    put_end(w);
}

/* Write part of the report of KiCad without a change. */
static void write_raw(Writer *w, const char *key, CpDrcText text)
{
    if (text.len == 0U) {
        put_literal(w, key, "null");
    } else {
        put_key(w, key);
        cp_sink_bytes(w->sink, text.text, text.len);
    }
}

bool cp_proof_uuid(const CpDrcItem *item, char text[CP_DRC_UUID_CAP])
{
    static const char hex[] = "0123456789abcdef";
    size_t at = 0U;
    text[0] = '\0';
    if (!item->has_uuid) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)CP_DRC_ID_BYTES; ++i) {
        if (i == 4U || i == 6U || i == 8U || i == 10U) {
            text[at] = '-';
            at++;
        }
        text[at] = hex[item->id[i] / 16U];
        text[at + 1U] = hex[item->id[i] % 16U];
        at += 2U;
    }
    text[at] = '\0';
    return true;
}

static void write_uuid(Writer *w, const CpDrcItem *item)
{
    char text[CP_DRC_UUID_CAP];
    if (cp_proof_uuid(item, text)) {
        put_text(w, NULL, text);
    } else {
        put_literal(w, NULL, "null");
    }
}

static void write_finding(Writer *w, const CpProofFinding *item)
{
    const CpDrcFinding *finding = item->finding;
    put_object(w, NULL);
    put_text(w, "check", cp_drc_key(item->report, finding->check));
    put_text(w, "severity",
                       finding->severity == CP_DRC_ERROR ? "error" : "warning");
    put_bool(w, "blocking", cp_drc_blocks(finding));
    put_bool(w, "excluded", finding->excluded);
    if (finding->comment.len > 0U) {
        write_raw(w, "exclusion_comment", finding->comment);
    }
    put_bool(w, "hidden", item->hidden);
    if (item->change != CP_PROOF_NO_COMPARISON) {
        put_text(w, "change", cp_proof_change_name(item->change));
    }
    write_raw(w, "description", finding->description);
    write_raw(w, "x_mm", finding->x);
    write_raw(w, "y_mm", finding->y);
    put_array(w, "objects");
    for (size_t i = 0U; i < finding->item_count; ++i) {
        write_uuid(w, &item->report->items[finding->first_item + i]);
    }
    put_end(w);
    put_end(w);
}

static void write_comparison(Writer *w, const CpProofResult *result)
{
    if (!result->compared) {
        put_literal(w, "comparison", "null");
        return;
    }
    put_object(w, "comparison");
    /* An earlier state never makes a violation acceptable. */
    put_bool(w, "authorizes_release", false);
    put_bool(w, "complete", result->comparison_complete);
    put_uint(w, "same", result->changes[CP_PROOF_SAME]);
    put_uint(w, "changed", result->changes[CP_PROOF_CHANGED]);
    put_uint(w, "new", result->changes[CP_PROOF_NEW]);
    put_uint(w, "resolved", result->changes[CP_PROOF_RESOLVED]);
    put_uint(w, "unknown", result->changes[CP_PROOF_UNKNOWN]);
    put_array(w, "earlier_findings");
    for (size_t i = 0U; i < result->earlier.count; ++i) {
        if (result->earlier.items[i].change != CP_PROOF_NO_COMPARISON) {
            write_finding(w, &result->earlier.items[i]);
        }
    }
    put_end(w);
    put_end(w);
}

static void write_runs(Writer *w, const CpProofReports *reports)
{
    put_object(w, "runs");
    put_bool(w, "as_saved", true);
    put_bool(w, "board_limits", (bool)(reports->limits != NULL));
    put_bool(w, "strictest", (bool)(reports->strictest != NULL));
    put_bool(w, "rules_test_found", reports->saved->rule_fired);
    put_bool(w, "schematic_test_found", reports->saved->parity_fired);
    put_end(w);
}

/* The SHA-256 of each file. A release can compare them with its own files. */
static void write_files(Writer *w, const CpProofFiles *files)
{
    if (files == NULL) {
        return;
    }
    put_array(w, "files");
    for (size_t i = 0U; i < files->count; ++i) {
        if (files->items[i].hash[0] != '\0') {
            put_object(w, NULL);
            put_text(w, "file", files->items[i].name);
            put_text(w, "sha256", files->items[i].hash);
            put_end(w);
        }
    }
    put_end(w);
}

static void write_start(Writer *w, CpSink *sink)
{
    w->sink = sink;
    w->depth = 0U;
    put_object(w, NULL);
    put_text(w, "schema", "copperline.board-proof.v1");
    /* Results of Copperline's own checks are never in this document. */
    put_text(w, "proof", "kicad");
}

bool cp_proof_write(const CpProofInput *input, const CpProofResult *result,
                    CpSink *sink)
{
    Writer w;
    write_start(&w, sink);
    put_text(&w, "kicad_version", input->version);
    put_text(&w, "board", input->board_name);
    put_text(&w, "rules", input->rules_name);
    put_text(&w, "verdict", verdict_names[result->verdict]);
    write_files(&w, input->files);
    write_runs(&w, &input->reports);
    put_uint(&w, "rules_that_hide", input->facts->suppressing);
    write_problems(&w, result);
    write_checks(&w, input, result);
    put_array(&w, "findings");
    for (size_t i = 0U; i < result->findings.count; ++i) {
        write_finding(&w, &result->findings.items[i]);
    }
    put_end(&w);
    write_comparison(&w, result);
    put_end(&w);
    return (bool)(cp_sink_flush(sink) && !cp_sink_overflowed(sink));
}
