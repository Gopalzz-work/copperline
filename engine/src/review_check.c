#include "review_internal.h"
#include "json_pull.h"
#include "text.h"
#include <string.h>

/* The result in the report of a check. A person can give each file as an input,
 * so a text that is not such a report did not pass. The review drawings have a
 * result too. */

/* Too large for the stack. The engine has one thread. */
static CpJsonPull pull; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

typedef struct {
    bool ok;
    bool complete;
    char schema[CP_NAME_CAP];
    char operation[CP_NAME_CAP];
    char result[CP_NAME_CAP];
} CheckResult;

enum { SEEN_OK = 1, SEEN_COMPLETE = 2, SEEN_SCHEMA = 4, SEEN_OPERATION = 8,
       SEEN_RESULT = 16 };

bool cp_review_is_check_kind(const char *kind)
{
    return (bool)(cp_text_is(kind, CP_REVIEW_KIND_CHECK)
                  || cp_text_is(kind, CP_REVIEW_KIND_SCHEMATIC)
                  || cp_text_is(kind, CP_REVIEW_KIND_CONSTRAINTS));
}

static bool take_flag(unsigned *seen, unsigned bit, bool *value)
{
    return (bool)(cp_json_pull_once(&pull, seen, bit)
                  && cp_json_pull_value(&pull)
                  && cp_json_pull_boolean(&pull, value));
}

static bool take_text(unsigned *seen, unsigned bit, char out[CP_NAME_CAP])
{
    return (bool)(cp_json_pull_once(&pull, seen, bit)
                  && cp_json_pull_value(&pull) && cp_json_pull_string(&pull)
                  && cp_copy(out, (size_t)CP_NAME_CAP, pull.text));
}

static bool take_member(bool drawings, unsigned *seen, CheckResult *result)
{
    if (drawings && cp_text_is(pull.text, "result")) {
        return take_text(seen, (unsigned)SEEN_RESULT, result->result);
    }
    if (cp_text_is(pull.text, "ok")) {
        return take_flag(seen, (unsigned)SEEN_OK, &result->ok);
    }
    if (cp_text_is(pull.text, "complete")) {
        return take_flag(seen, (unsigned)SEEN_COMPLETE, &result->complete);
    }
    if (cp_text_is(pull.text, "schema")) {
        return take_text(seen, (unsigned)SEEN_SCHEMA, result->schema);
    }
    if (cp_text_is(pull.text, "operation")) {
        return take_text(seen, (unsigned)SEEN_OPERATION, result->operation);
    }
    return (bool)(cp_json_pull_value(&pull) && cp_json_pull_skip(&pull));
}

static bool starts_with(const char *text, const char *prefix) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t i = 0U;
    while (prefix[i] != '\0' && text[i] == prefix[i]) {
        i++;
    }
    return (bool)(prefix[i] == '\0');
}

/* The operation must fit the kind, so that the report of the constraints cannot
 * replace the check of the schematic. */
static bool operation_fits(const char *kind, const char *operation) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (cp_text_is(kind, CP_REVIEW_KIND_SCHEMATIC)) {
        return cp_text_is(operation, "check_schematic");
    }
    if (cp_text_is(kind, CP_REVIEW_KIND_SIMULATION)) {
        return starts_with(operation, "simulate_");
    }
    return cp_text_is(kind, CP_REVIEW_KIND_CONSTRAINTS)
        ? cp_text_is(operation, "generate_constraints")
        : starts_with(operation, "check_");
}

/* Read the members of the report. Each necessary member is there one time. */
static bool read_result(const char *text, size_t length, bool drawings,
                        CheckResult *result)
{
    const unsigned all = (unsigned)SEEN_COMPLETE | (unsigned)SEEN_SCHEMA
        | (drawings ? (unsigned)SEEN_RESULT
                    : (unsigned)SEEN_OK | (unsigned)SEEN_OPERATION);
    unsigned seen = 0U;
    cp_zero_bytes(result, sizeof *result);
    if (text == NULL || !cp_json_pull_init(&pull, text, length)
        || !cp_json_pull_object(&pull)) {
        return false;
    }
    while (cp_json_pull_member(&pull)) {
        if (!take_member(drawings, &seen, result)) {
            return false;
        }
    }
    return (bool)(cp_json_pull_finish(&pull) && (seen & all) == all);
}

bool cp_review_drawings_passed(const char *text, size_t length)
{
    CheckResult result;
    return (bool)(read_result(text, length, true, &result) && result.complete
                  && cp_text_is(result.schema, "copperline.review-drawings.v1")
                  && cp_text_is(result.result, "no_errors"));
}

bool cp_review_check_passed(const char *kind, const char *text, size_t length)
{
    CheckResult result;
    return (bool)(kind != NULL && read_result(text, length, false, &result)
                  && result.ok && result.complete
                  && starts_with(result.schema, "copperline.")
                  && operation_fits(kind, result.operation));
}

static char lower(char c)
{
    return (char)(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
}

/* The end is in small letters. */
static bool ends_with(const char *name, const char *end) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t i = strlen(name);
    size_t k = strlen(end);
    while (i > 0U && k > 0U && lower(name[i - 1U]) == end[k - 1U]) {
        i--;
        k--;
    }
    return (bool)(k == 0U);
}

bool cp_review_is_json_name(const char *name)
{
    return ends_with(name, ".json");
}

/* Read the operation of the member that begins here, or skip its value. */
static bool find_simulation(bool *simulation)
{
    const bool operation = cp_text_is(pull.text, "operation");
    if (!cp_json_pull_value(&pull)) {
        return false;
    }
    if (operation && pull.token.kind == CP_JSON_TOKEN_STRING) {
        *simulation = (bool)(*simulation || starts_with(pull.text, "simulate_"));
    }
    return cp_json_pull_skip(&pull);
}

bool cp_review_json_passed(const char *text, size_t length)
{
    bool simulation = false;
    bool valid = cp_json_pull_init(&pull, text, length);
    if (valid && pull.token.kind == CP_JSON_TOKEN_OBJECT_BEGIN) {
        while (valid && cp_json_pull_member(&pull)) {
            valid = find_simulation(&simulation);
        }
    } else {
        valid = (bool)(valid && cp_json_pull_skip(&pull));
    }
    /* A report of Copperline does not reach a limit of the reader. */
    valid = (bool)((valid && cp_json_pull_finish(&pull)) || pull.limit);
    return simulation ? cp_review_check_passed(CP_REVIEW_KIND_SIMULATION, text,
                                               length)
                      : valid;
}
