#include "requirements_input.h"
#include "inspect.h"
#include "text.h"

static void put(char *dst, size_t cap, const char *src)
{
    size_t i = 0U;
    while (i + 1U < cap && src != NULL && src[i] != '\0') {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static bool id_valid(const char *text)
{
    if (text == NULL) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)CP_REQ_ID_CAP; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c == 0U) {
            return (bool)(i > 0U);
        }
        bool letter = (bool)((c >= (unsigned char)'A' && c <= (unsigned char)'Z')
                             || (c >= (unsigned char)'a'
                                 && c <= (unsigned char)'z'));
        bool digit = (bool)(c >= (unsigned char)'0' && c <= (unsigned char)'9');
        bool punctuation = (bool)(c == (unsigned char)'.'
                                  || c == (unsigned char)'_'
                                  || c == (unsigned char)'-');
        if (!letter && !digit && !punctuation) {
            return false;
        }
    }
    return false;
}

static bool point_parse(const char *text, CpOperatingPoint *point)
{
    if (point == NULL) {
        return false;
    }
    *point = CP_OPERATING_NOMINAL;
    if (text == NULL) {
        return false;
    }
    if (cp_text_is(text, "nominal")) {
        *point = CP_OPERATING_NOMINAL;
        return true;
    }
    if (cp_text_is(text, "worst_case")) {
        *point = CP_OPERATING_WORST_CASE;
        return true;
    }
    if (cp_text_is(text, "transient")) {
        *point = CP_OPERATING_TRANSIENT;
        return true;
    }
    return false;
}

static bool mode_parse(const char *text, CpLoadMode *mode)
{
    if (mode == NULL) {
        return false;
    }
    *mode = CP_LOAD_MODE_UNSPECIFIED;
    if (text == NULL) {
        return false;
    }
    if (cp_text_is(text, "continuous")) {
        *mode = CP_LOAD_MODE_CONTINUOUS;
        return true;
    }
    if (cp_text_is(text, "peak")) {
        *mode = CP_LOAD_MODE_PEAK;
        return true;
    }
    return false;
}

static bool source_valid(const char *text)
{
    if (text == NULL) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)CP_REQ_SOURCE_CAP; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c == 0U) {
            return (bool)(i > 0U);
        }
        if (c < 33U || c > 126U) {
            return false;
        }
    }
    return false;
}

typedef struct {
    size_t index;
    uint64_t whole;
    uint64_t frac;
} Decimal;

static bool parse_whole(const char *text, Decimal *number)
{
    size_t start = number->index;
    uint64_t value = UINT64_C(0);
    for (size_t count = 0U; count < 13U; ++count) {
        char c = text[number->index];
        if (c < '0' || c > '9') {
            break;
        }
        uint64_t digit = (uint64_t)(unsigned char)(c - '0');
        value = value * UINT64_C(10) + digit;
        number->index++;
    }
    if (number->index == start
        || (text[number->index] >= '0' && text[number->index] <= '9')) {
        return false;
    }
    number->whole = value;
    return true;
}

static bool parse_frac(const char *text, Decimal *number)
{
    uint64_t value = UINT64_C(0);
    size_t digits = 0U;
    if (text[number->index] != '.') {
        number->frac = UINT64_C(0);
        return true;
    }
    number->index++;
    while (text[number->index] >= '0' && text[number->index] <= '9') {
        if (digits >= 6U) {
            return false;
        }
        uint64_t digit = (uint64_t)(unsigned char)(text[number->index] - '0');
        value = value * UINT64_C(10) + digit;
        digits++;
        number->index++;
    }
    if (digits == 0U) {
        return false;
    }
    while (digits < 6U) {
        value *= UINT64_C(10);
        digits++;
    }
    number->frac = value;
    return true;
}

static bool parse_micro(const char *text, int64_t *out)
{
    if (text == NULL || out == NULL) {
        return false;
    }
    *out = 0;
    Decimal number = {0U, UINT64_C(0), UINT64_C(0)};
    bool negative = false;
    if (text[0] == '-') {
        negative = true;
        number.index = 1U;
    }
    if (!parse_whole(text, &number)
        || !parse_frac(text, &number)
        || text[number.index] != '\0') {
        return false;
    }
    uint64_t limit = negative ? UINT64_C(9223372036854775808)
                              : UINT64_C(9223372036854775807);
    if (number.whole > limit / UINT64_C(1000000)) {
        return false;
    }
    uint64_t micro = number.whole * UINT64_C(1000000) + number.frac;
    if (micro > limit) {
        return false;
    }
    if (!negative || micro == 0ULL) {
        *out = (int64_t)micro;
        return true;
    }
    if (micro == UINT64_C(9223372036854775808)) {
        *out = INT64_MIN;
        return true;
    }
    *out = -(int64_t)micro;
    return true;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_requirements_parse_quantity(const char *value, const char *unit,
                                    CpQuantity *out)
{
    if (out == NULL) {
        return false;
    }
    out->value_micro = 0;
    out->unit = CP_UNIT_NONE;
    if (value == NULL || unit == NULL) {
        return false;
    }
    CpUnit parsed_unit = CP_UNIT_NONE;
    if (!cp_unit_parse(unit, &parsed_unit)) {
        return false;
    }
    int64_t micro = 0;
    if (!parse_micro(value, &micro)) {
        return false;
    }
    out->value_micro = micro;
    out->unit = parsed_unit;
    return true;
}

static void append_text(char *out, size_t cap, size_t *used,
                            const char *text)
{
    if (out == NULL || used == NULL || text == NULL || cap == 0U) {
        return;
    }
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        if (*used + 1U >= cap) {
            return;
        }
        out[*used] = text[i];
        *used = *used + 1U;
        out[*used] = '\0';
    }
}

static void build_summary(char *out, size_t cap, const char *reason)
{
    size_t used = 0U;
    if (out == NULL || cap == 0U) {
        return;
    }
    out[0] = '\0';
    append_text(out, cap, &used, "Requirements check failed: ");
    append_text(out, cap, &used,
                    reason == NULL || reason[0] == '\0' ? "error" : reason);
    append_text(out, cap, &used, ".");
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void cp_requirements_fail(CpRequirementsCheckResult *result,
                          CpRequirementsOperationStatus status,
                          const char *reason, const char *message)
{
    cp_requirements_check_init(result);
    result->status = status;
    put(result->error.category, sizeof result->error.category,
             "invalid_input");
    put(result->error.reason, sizeof result->error.reason, reason);
    put(result->error.message, sizeof result->error.message, message);
    build_summary(result->summary, sizeof result->summary, reason);
}

CpRequirementsArgument cp_requirements_add_measure(
    const CpMeasureText *text, CpRequirementEvidence *evidence,
    CpRequirementsCheckRequest *request)
{
    if (request->evidence_count >= (size_t)CP_REQ_OP_MAX_EVIDENCE) {
        return CP_REQ_ARG_LIMIT;
    }
    CpRequirementEvidence *item = &evidence[request->evidence_count];
    cp_zero_bytes(item, sizeof *item);
    if (!id_valid(text->id)) {
        return CP_REQ_ARG_ID;
    }
    if (!point_parse(text->point, &item->point)) {
        return CP_REQ_ARG_POINT;
    }
    if (!cp_requirements_parse_quantity(text->value, text->unit,
                                        &item->measured)) {
        return CP_REQ_ARG_VALUE;
    }
    put(item->requirement_id, sizeof item->requirement_id, text->id);
    request->evidence = evidence;
    request->evidence_count++;
    return CP_REQ_ARG_OK;
}

CpRequirementsArgument cp_requirements_set_resolution(
    const CpResolutionText *text, CpRequirementsCheckRequest *request)
{
    if (request->apply_resolution) {
        return CP_REQ_ARG_REPEATED;
    }
    if (!id_valid(text->id)) {
        return CP_REQ_ARG_ID;
    }
    if (!point_parse(text->point, &request->point)) {
        return CP_REQ_ARG_POINT;
    }
    if (!mode_parse(text->mode, &request->mode)) {
        return CP_REQ_ARG_MODE;
    }
    if (!source_valid(text->source)) {
        return CP_REQ_ARG_SOURCE;
    }
    put(request->requirement_id, sizeof request->requirement_id, text->id);
    put(request->resolution_source, sizeof request->resolution_source,
        text->source);
    request->apply_resolution = true;
    return CP_REQ_ARG_OK;
}

static CpStatus read_failure(CpRequirementsWork *work, CpReadStatus read)
{
    if (read == CP_READ_MISSING) {
        cp_requirements_fail(&work->result, CP_REQ_OP_LOAD_FAILED,
            "missing_file", "The requirements file is missing.");
    } else if (read == CP_READ_LIMIT) {
        cp_requirements_fail(&work->result, CP_REQ_OP_LOAD_FAILED,
            "limit_exceeded", "The requirements file exceeds 131072 bytes.");
    } else {
        cp_requirements_fail(&work->result, CP_REQ_OP_LOAD_FAILED,
            "unreadable_file", "The requirements file could not be read.");
    }
    return CP_STATUS_INPUT;
}

/* A check that is not complete or has a failure stops a pipeline, the same as
 * a part check without a match. */
static CpStatus exit_status(CpRequirementsOperationStatus status,
                            const CpRequirementsCheckResult *result)
{
    if (status == CP_REQ_OP_OK) {
        return result->passed ? CP_STATUS_OK : CP_STATUS_GATE;
    }
    if (status == CP_REQ_OP_INVALID_ARGUMENT || status == CP_REQ_OP_LOAD_FAILED
        || status == CP_REQ_OP_VALIDATION_FAILED
        || status == CP_REQ_OP_RESOLUTION_FAILED) {
        return CP_STATUS_INPUT;
    }
    return CP_STATUS_INTERNAL;
}

CpStatus cp_requirements_check_file(const CpRequirementsFile *file,
                                    CpRequirementsCheckRequest *request,
                                    CpRequirementsWork *work)
{
    size_t length = 0U;
    CpReadStatus read = cp_project_read_bounded(file->root, file->path,
        work->text, (size_t)CP_REQ_JSON_MAX_BYTES, &length);
    if (read != CP_READ_OK) {
        return read_failure(work, read);
    }
    request->text = work->text;
    request->len = length;
    CpRequirementsOperationStatus status =
        cp_requirements_check_run(request, &work->result);
    return exit_status(status, &work->result);
}
