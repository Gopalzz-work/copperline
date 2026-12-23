#include <time.h>
#include "decision.h"
#include "json_pull.h"
#include "json_write.h"
#include "platform/platform.h"
#include "review.h"
#include "text.h"

/* One record of the history of the decisions: its rules, its bytes and its
 * dates. The rules are the same for the writer and the reader, so a record that
 * Copperline writes is always one that it can read. */

#define STAGE "schematic"
#define WHILE_REVISION "revision"

enum {
    DATE_LENGTH = CP_DECISION_DATE_CAP - 1,
    TEXTS = 11,
    MEMBERS = TEXTS + 3,
    FEBRUARY = 2
};

typedef struct {
    const char *name;
    char *text;
    size_t cap;
} Field;

/* The texts of a record that are not in CpDecision as they are in the file. */
typedef struct {
    char schema[40];
    char stage[16];
    char action[16];
    bool has_original;
} Parsed;

static bool refuse(CpError *error, const char *message)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "invalid_decision",
                 message, "Correct the decision and run the command again.");
    return false;
}

const char *cp_decision_action_name(CpDecisionAction action)
{
    switch (action) {
    case CP_DECISION_APPROVE:
        return "approve";
    case CP_DECISION_REJECT:
        return "reject";
    case CP_DECISION_WAIVE:
        return "waive";
    case CP_DECISION_REOPEN:
        return "reopen";
    default:
        return "unknown";
    }
}

/* Dates */

/* The number of the digits from this place, or 0 if there is another
 * character. No part of a date is 0. */
static unsigned date_part(const char *text, size_t at, size_t length) // NOLINT(bugprone-easily-swappable-parameters)
{
    unsigned value = 0U;
    for (size_t i = at; i < at + length; ++i) {
        if (text[i] < '0' || text[i] > '9') {
            return 0U;
        }
        value = value * 10U + (unsigned)(text[i] - '0');
    }
    return value;
}

static unsigned days_of(unsigned year, unsigned month) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const unsigned days[12] = {31U, 28U, 31U, 30U, 31U, 30U, 31U, 31U,
        30U, 31U, 30U, 31U};
    const bool leap = (bool)((year % 4U == 0U && year % 100U != 0U)
                             || year % 400U == 0U);
    return days[month - 1U] + (month == (unsigned)FEBRUARY && leap ? 1U : 0U);
}

bool cp_decision_date_ok(const char *text)
{
    size_t length = 0U;
    if (text == NULL) {
        return false;
    }
    while (length <= (size_t)DATE_LENGTH && text[length] != '\0') {
        length++;
    }
    if (length != (size_t)DATE_LENGTH || text[4] != '-' || text[7] != '-') {
        return false;
    }
    const unsigned year = date_part(text, 0U, 4U);
    const unsigned month = date_part(text, 5U, 2U);
    const unsigned day = date_part(text, 8U, 2U);
    return (bool)(year > 0U && month > 0U && month <= 12U && day > 0U
                  && day <= days_of(year, month));
}

bool cp_decision_today(char out[CP_DECISION_DATE_CAP])
{
    if (out == NULL) {
        return false;
    }
    out[0] = '\0';
#ifdef COPPERLINE_TEST_FAULTS
    char text[24];
    if (cp_platform_env_get("COPPERLINE_TEST_TODAY", text, sizeof text)
        == CP_ENV_OK) {
        return (bool)(cp_decision_date_ok(text)
                      && cp_copy(out, CP_DECISION_DATE_CAP, text));
    }
#endif
    const time_t now = time(NULL);
    /* The engine has one thread, and the result is used at once. */
    const struct tm *utc = now == (time_t)-1 ? NULL : gmtime(&now); // NOLINT(concurrency-mt-unsafe)
    if (utc != NULL && strftime(out, CP_DECISION_DATE_CAP, "%Y-%m-%d", utc)
        == (size_t)DATE_LENGTH && cp_decision_date_ok(out)) {
        return true;
    }
    out[0] = '\0';
    return false;
}

bool cp_decision_expired(const CpDecision *decision, const char *manifest, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *today)
{
    if (decision == NULL) {
        return true;
    }
    if (cp_text_is(decision->expires, WHILE_REVISION)) {
        return (bool)!cp_text_is(decision->manifest, manifest);
    }
    /* A date that is not good permits nothing. */
    return (bool)(!cp_decision_date_ok(decision->expires)
                  || !cp_decision_date_ok(today)
                  || cp_string_compare(today, decision->expires) > 0);
}

/* Rules */

/* Clean text with a visible character. */
static bool filled(const char *text, size_t cap)
{
    size_t i = 0U;
    if (!cp_text_clean(text, cap, CP_TEXT_NAME)) {
        return false;
    }
    while (text[i] == ' ') {
        i++;
    }
    return (bool)(text[i] != '\0');
}

/* "<name>.review.json" without a directory. */
static bool review_name_ok(const char *name)
{
    const size_t end = sizeof CP_REVIEW_SUFFIX - 1U;
    size_t length = 0U;
    if (!cp_text_clean(name, CP_NAME_CAP, CP_TEXT_NAME)
        || !cp_is_relative_name(name)) {
        return false;
    }
    for (; name[length] != '\0'; ++length) {
        if (cp_platform_is_path_separator(name[length])) {
            return false;
        }
    }
    return (bool)(length > end
                  && cp_text_is(&name[length - end], CP_REVIEW_SUFFIX));
}

static const char *head_problem(const CpDecision *d)
{
    if (d->sequence == 0U || d->sequence > (unsigned)CP_DECISION_MAX
        || !(d->sequence == 1U ? cp_text_is(d->previous, "")
                               : cp_sha256_text_ok(d->previous))) {
        return "The number of the record, or the hash of the record before it, is not good.";
    }
    if (!review_name_ok(d->review) || !cp_sha256_text_ok(d->manifest)) {
        return "The name of the review file or the digest of the manifest is not good.";
    }
    if (!filled(d->reviewer, sizeof d->reviewer)
        || !cp_decision_date_ok(d->date)) {
        return "A decision needs the name of the reviewer and a date in the form YYYY-MM-DD.";
    }
    return NULL;
}

/* The target has another id than each target before it. */
static bool target_is_new(const CpDecision *d, size_t index)
{
    for (size_t i = 0U; i < index; ++i) {
        if (cp_text_is(d->targets[i].id, d->targets[index].id)) {
            return false;
        }
    }
    return true;
}

static const char *target_problem(const CpDecision *d)
{
    if (d->target_count == 0U
        || d->target_count > (size_t)CP_DECISION_TARGETS) {
        return "A decision needs from 1 to 64 targets.";
    }
    for (size_t i = 0U; i < d->target_count; ++i) {
        if (!filled(d->targets[i].id, sizeof d->targets[i].id)
            || !cp_sha256_text_ok(d->targets[i].digest)) {
            return "A target needs an id and a SHA-256 digest.";
        }
        if (!target_is_new(d, i)) {
            return "A target is in the decision more than one time.";
        }
    }
    return NULL;
}

static const char *waiver_problem(const CpDecision *d)
{
    const CpDecisionOriginal *o = &d->original;
    if (d->target_count != 1U || !filled(d->reason, sizeof d->reason)
        || !filled(d->risk, sizeof d->risk)) {
        return "A waiver is for exactly one row, and it needs a reason and a risk.";
    }
    if (!cp_text_is(d->expires, WHILE_REVISION)
        && !cp_decision_date_ok(d->expires)) {
        return "A waiver needs an end: a date in the form YYYY-MM-DD, or 'revision'.";
    }
    if ((!cp_text_is(o->state, "fail") && !cp_text_is(o->state, "not_checked"))
        || !cp_text_clean(o->reason, sizeof o->reason, CP_TEXT_NAME)
        || !cp_text_clean(o->expected, sizeof o->expected, CP_TEXT_NAME)
        || !cp_text_clean(o->measured, sizeof o->measured, CP_TEXT_NAME)) {
        return "A waiver is only for a row that is 'fail' or 'not_checked', and it keeps this result.";
    }
    return NULL;
}

static const char *action_problem(const CpDecision *d)
{
    const CpDecisionOriginal *o = &d->original;
    if ((unsigned)d->action > (unsigned)CP_DECISION_REOPEN) {
        return "The action is not known.";
    }
    if (!cp_text_clean(d->reason, sizeof d->reason, CP_TEXT_NAME)
        || !cp_text_clean(d->risk, sizeof d->risk, CP_TEXT_NAME)) {
        return "A text is too long, or it has a control character or bytes that are not UTF-8.";
    }
    if (d->action == CP_DECISION_WAIVE) {
        return waiver_problem(d);
    }
    if (d->expires[0] != '\0' || o->state[0] != '\0' || o->reason[0] != '\0'
        || o->expected[0] != '\0' || o->measured[0] != '\0') {
        return "Only a waiver has an end and an original result.";
    }
    if (d->action != CP_DECISION_APPROVE
        && !filled(d->reason, sizeof d->reason)) {
        return "A rejection or a reopening needs a reason.";
    }
    return NULL;
}

static bool rules_ok(const CpDecision *decision, CpError *error)
{
    const char *problem = head_problem(decision);
    problem = problem == NULL ? target_problem(decision) : problem;
    problem = problem == NULL ? action_problem(decision) : problem;
    return (bool)(problem == NULL || refuse(error, problem));
}

/* Write */

static void write_targets(CpJsonWriter *w, const CpDecision *d)
{
    cp_json_write_array(w, "targets");
    for (size_t i = 0U; i < d->target_count; ++i) {
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "id", d->targets[i].id);
        cp_json_write_text(w, "digest", d->targets[i].digest);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_original(CpJsonWriter *w, const CpDecision *d)
{
    if (d->action != CP_DECISION_WAIVE) {
        cp_json_write_null(w, "original");
        return;
    }
    cp_json_write_object(w, "original");
    cp_json_write_text(w, "state", d->original.state);
    cp_json_write_text(w, "reason", d->original.reason);
    cp_json_write_text(w, "expected", d->original.expected);
    cp_json_write_text(w, "measured", d->original.measured);
    cp_json_write_end(w);
}

bool cp_decision_write(const CpDecision *decision, char *out, size_t cap,
                       size_t *length, CpError *error)
{
    CpSink sink;
    CpJsonWriter w;
    if (decision == NULL || out == NULL || length == NULL || error == NULL) {
        return false;
    }
    *length = 0U;
    if (!rules_ok(decision, error)) {
        return false;
    }
    cp_sink_buffer(&sink, out, cap);
    cp_json_write_init_sink(&w, &sink);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", CP_DECISION_SCHEMA);
    cp_json_write_uint(&w, "sequence", decision->sequence);
    cp_json_write_text(&w, "previous", decision->previous);
    cp_json_write_text(&w, "review", decision->review);
    cp_json_write_text(&w, "action", cp_decision_action_name(decision->action));
    cp_json_write_text(&w, "stage", STAGE);
    cp_json_write_text(&w, "manifest", decision->manifest);
    write_targets(&w, decision);
    write_original(&w, decision);
    cp_json_write_text(&w, "reviewer", decision->reviewer);
    cp_json_write_text(&w, "date", decision->date);
    cp_json_write_text(&w, "reason", decision->reason);
    cp_json_write_text(&w, "risk", decision->risk);
    cp_json_write_text(&w, "expires", decision->expires);
    cp_json_write_end(&w);
    if (!cp_json_write_finish(&w) || cp_sink_overflowed(&sink)
        || sink.len > (size_t)CP_DECISION_BYTES) {
        return refuse(error, "The record does not fit in its buffer.");
    }
    *length = sink.len;
    return true;
}

/* Read */

static bool read_text(CpJsonPull *pull, char *out, size_t cap)
{
    return (bool)(cp_json_pull_value(pull) && cp_json_pull_string(pull)
                  && cp_copy(out, cap, pull->text));
}

/* Read an object of texts from its first token. Each one must be there one
 * time. */
static bool read_fields(CpJsonPull *pull, const Field *fields, size_t count)
{
    unsigned seen = 0U;
    if (!cp_json_pull_object(pull)) {
        return false;
    }
    for (size_t n = 0U; n <= count && cp_json_pull_member(pull); ++n) {
        unsigned i = 0U;
        while (i < count && !cp_text_is(pull->text, fields[i].name)) {
            i++;
        }
        if (i == count || !cp_json_pull_once(pull, &seen, 1U << i)
            || !read_text(pull, fields[i].text, fields[i].cap)) {
            return false;
        }
    }
    return (bool)(!pull->failed && seen == (1U << (unsigned)count) - 1U);
}

static bool read_targets(CpJsonPull *pull, CpDecision *d)
{
    if (!cp_json_pull_value(pull) || !cp_json_pull_array(pull)) {
        return false;
    }
    while (cp_json_pull_item(pull)) {
        if (d->target_count >= (size_t)CP_DECISION_TARGETS) {
            return false;
        }
        CpDecisionTarget *target = &d->targets[d->target_count];
        const Field fields[2] = {{"id", target->id, sizeof target->id},
            {"digest", target->digest, sizeof target->digest}};
        if (!read_fields(pull, fields, 2U)) {
            return false;
        }
        d->target_count++;
    }
    return (bool)!pull->failed;
}

static bool read_original(CpJsonPull *pull, CpDecision *d, Parsed *parsed)
{
    CpDecisionOriginal *o = &d->original;
    const Field fields[4] = {{"state", o->state, sizeof o->state},
        {"reason", o->reason, sizeof o->reason},
        {"expected", o->expected, sizeof o->expected},
        {"measured", o->measured, sizeof o->measured}};
    if (!cp_json_pull_value(pull)) {
        return false;
    }
    parsed->has_original = (bool)(pull->token.kind != CP_JSON_TOKEN_NULL);
    return (bool)(!parsed->has_original || read_fields(pull, fields, 4U));
}

static bool read_member(CpJsonPull *pull, CpDecision *d, Parsed *parsed,
                        unsigned *seen)
{
    const Field fields[TEXTS] = {
        {"schema", parsed->schema, sizeof parsed->schema},
        {"previous", d->previous, sizeof d->previous},
        {"review", d->review, sizeof d->review},
        {"action", parsed->action, sizeof parsed->action},
        {"stage", parsed->stage, sizeof parsed->stage},
        {"manifest", d->manifest, sizeof d->manifest},
        {"reviewer", d->reviewer, sizeof d->reviewer},
        {"date", d->date, sizeof d->date},
        {"reason", d->reason, sizeof d->reason},
        {"risk", d->risk, sizeof d->risk},
        {"expires", d->expires, sizeof d->expires}};
    for (unsigned i = 0U; i < (unsigned)TEXTS; ++i) {
        if (cp_text_is(pull->text, fields[i].name)) {
            return (bool)(cp_json_pull_once(pull, seen, 1U << i)
                          && read_text(pull, fields[i].text, fields[i].cap));
        }
    }
    if (cp_text_is(pull->text, "sequence")) {
        return (bool)(cp_json_pull_once(pull, seen, 1U << (unsigned)TEXTS)
                      && cp_json_pull_value(pull)
                      && cp_json_pull_unsigned(pull, &d->sequence));
    }
    if (cp_text_is(pull->text, "targets")) {
        return (bool)(cp_json_pull_once(pull, seen,
                                        1U << ((unsigned)TEXTS + 1U))
                      && read_targets(pull, d));
    }
    return (bool)(cp_text_is(pull->text, "original")
                  && cp_json_pull_once(pull, seen,
                                       1U << ((unsigned)TEXTS + 2U))
                  && read_original(pull, d, parsed));
}

static bool find_action(const char *name, CpDecisionAction *action)
{
    for (unsigned i = 0U; i <= (unsigned)CP_DECISION_REOPEN; ++i) {
        if (cp_text_is(name, cp_decision_action_name((CpDecisionAction)i))) {
            *action = (CpDecisionAction)i;
            return true;
        }
    }
    return false;
}

static bool read_record(const char *text, size_t length, CpDecision *d)
{
    /* Too large for the stack. The engine has one thread. */
    static CpJsonPull pull; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    Parsed parsed = {{0}, {0}, {0}, false};
    unsigned seen = 0U;
    if (length > (size_t)CP_DECISION_BYTES
        || !cp_json_pull_init(&pull, text, length)
        || !cp_json_pull_object(&pull)) {
        return false;
    }
    for (size_t i = 0U; i <= (size_t)MEMBERS && cp_json_pull_member(&pull);
         ++i) {
        if (!read_member(&pull, d, &parsed, &seen)) {
            return false;
        }
    }
    return (bool)(cp_json_pull_finish(&pull)
                  && seen == (1U << (unsigned)MEMBERS) - 1U
                  && cp_text_is(parsed.schema, CP_DECISION_SCHEMA)
                  && cp_text_is(parsed.stage, STAGE)
                  && find_action(parsed.action, &d->action)
                  && parsed.has_original
                     == (bool)(d->action == CP_DECISION_WAIVE));
}

bool cp_decision_parse(const char *text, size_t length, CpDecision *decision,
                       CpError *error)
{
    if (text == NULL || decision == NULL || error == NULL) {
        return false;
    }
    cp_zero_bytes(decision, sizeof *decision);
    const bool good = (bool)((read_record(text, length, decision)
            || refuse(error, "The file is not a complete record of a decision."))
        && rules_ok(decision, error));
    if (!good) {
        cp_zero_bytes(decision, sizeof *decision);
    }
    return good;
}
