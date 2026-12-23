#include "review_internal.h"
#include "json_pull.h"
#include "text.h"

/* The result in the report of a check. A person can give each file as an input,
 * so a text that is not such a report did not pass. */

/* Too large for the stack. The engine has one thread. */
static CpJsonPull pull; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

typedef struct {
    bool ok;
    bool complete;
    char schema[CP_NAME_CAP];
    char operation[CP_NAME_CAP];
} CheckResult;

enum { SEEN_OK = 1, SEEN_COMPLETE = 2, SEEN_SCHEMA = 4, SEEN_OPERATION = 8 };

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

static bool take_member(unsigned *seen, CheckResult *result)
{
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
    return cp_text_is(kind, CP_REVIEW_KIND_CONSTRAINTS)
        ? cp_text_is(operation, "generate_constraints")
        : (bool)(starts_with(operation, "check_")
                 || starts_with(operation, "simulate_"));
}

bool cp_review_check_passed(const char *kind, const char *text, size_t length)
{
    const unsigned all = (unsigned)SEEN_OK | (unsigned)SEEN_COMPLETE
        | (unsigned)SEEN_SCHEMA | (unsigned)SEEN_OPERATION;
    CheckResult result = {false, false, {0}, {0}};
    unsigned seen = 0U;
    if (kind == NULL || text == NULL || !cp_json_pull_init(&pull, text, length)
        || !cp_json_pull_object(&pull)) {
        return false;
    }
    while (cp_json_pull_member(&pull)) {
        if (!take_member(&seen, &result)) {
            return false;
        }
    }
    return (bool)(cp_json_pull_finish(&pull) && seen == all && result.ok
                  && result.complete
                  && starts_with(result.schema, "copperline.")
                  && operation_fits(kind, result.operation));
}
