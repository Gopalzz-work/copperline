#include "requirements.h"
#include "copperline/copperline.h"
#include "requirements_internal.h"
#include "json_scan.h"
#include "text.h"
#include <stdint.h>

enum {
    REQ_KEY_CAP = 64,
    REQ_OBJECT_LOOP_CAP = 32,
    REQ_STAGE_ITEM_CAP = 4,
    REQ_EXPONENT_CAP = 1000000
};

typedef struct {
    CpJsonScanner scanner;
    CpRequirementsLoadStatus status;
    CpJsonToken token;
    char text[CP_REQ_BRIEF_CAP];
    char key[REQ_KEY_CAP];
} ReqReader;

/* An endpoint object can omit its value or its unit. */
typedef struct {
    bool present;
    bool scalar;
    bool has_value;
    bool has_unit;
    int64_t value_micro;
    CpUnit unit;
} ReqEndpoint;

typedef struct {
    bool negative;
    size_t int_start;
    size_t int_len;
    size_t frac_start;
    size_t frac_len;
    int64_t exponent;
} ReqNumberParts;

typedef enum {
    REQ_NUMBER_OK = 0,
    REQ_NUMBER_PRECISION = 1,
    REQ_NUMBER_OVERFLOW = 2,
    REQ_NUMBER_SYNTAX = 3
} ReqNumberResult;

typedef struct {
    ReqEndpoint min;
    ReqEndpoint max;
    ReqEndpoint single;
    CpUnit parent_unit;
    CpLoadMode mode;
    bool has_parent;
    bool kind_present;
    bool kind_load;
    bool mode_present;
} ReqConditionParse;

typedef struct {
    ReqEndpoint min;
    ReqEndpoint max;
    CpUnit parent_unit;
    bool has_parent;
} ReqLimitParse;

static void req_zero(void *object, size_t size)
{
    if (object == NULL) {
        return;
    }
    unsigned char *bytes = (unsigned char *)object;
    for (size_t i = 0U; i < size; ++i) {
        bytes[i] = 0U;
    }
}

static CpRequirementsLoadStatus req_map_scan(CpJsonScanStatus status)
{
    switch (status) {
    case CP_JSON_SCAN_OK:
        return CP_REQ_LOAD_OK;
    case CP_JSON_SCAN_INVALID:
        return CP_REQ_LOAD_SYNTAX;
    case CP_JSON_SCAN_INVALID_UTF8:
    case CP_JSON_SCAN_INVALID_SURROGATE:
        return CP_REQ_LOAD_ENCODING;
    case CP_JSON_SCAN_LIMIT_DEPTH:
    case CP_JSON_SCAN_LIMIT_TOKENS:
    case CP_JSON_SCAN_LIMIT_BYTES:
        return CP_REQ_LOAD_LIMIT_EXCEEDED;
    case CP_JSON_SCAN_INVALID_ARGUMENT:
        return CP_REQ_LOAD_INVALID_ARGUMENT;
    default:
        return CP_REQ_LOAD_SYNTAX;
    }
}

static bool req_fail(ReqReader *reader, CpRequirementsLoadStatus status)
{
    if (reader == NULL) {
        return false;
    }
    if (reader->status == CP_REQ_LOAD_OK) {
        reader->status = status;
    }
    return false;
}

static bool req_next(ReqReader *reader)
{
    CpJsonScanStatus scanned = cp_json_scan_next(
        &reader->scanner, &reader->token, reader->text,
        sizeof reader->text);
    if (scanned != CP_JSON_SCAN_OK) {
        return req_fail(reader, req_map_scan(scanned));
    }
    if (reader->token.kind == CP_JSON_TOKEN_KEY
        || reader->token.kind == CP_JSON_TOKEN_STRING) {
        if (reader->token.truncated) {
            return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
        }
        if (reader->token.has_nul) {
            return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
        }
    }
    return true;
}

static bool req_finish(ReqReader *reader)
{
    CpJsonScanStatus scanned = cp_json_scan_next(
        &reader->scanner, &reader->token, reader->text,
        sizeof reader->text);
    if (scanned == CP_JSON_SCAN_DONE) {
        return true;
    }
    if (scanned == CP_JSON_SCAN_OK) {
        return req_fail(reader, CP_REQ_LOAD_SYNTAX);
    }
    return req_fail(reader, req_map_scan(scanned));
}

static bool req_expect_begin(ReqReader *reader, CpJsonTokenKind kind)
{
    if (!req_next(reader)) {
        return false;
    }
    if (reader->token.kind != kind) {
        return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
    }
    return true;
}

static bool req_take_key(ReqReader *reader)
{
    if (reader->token.kind != CP_JSON_TOKEN_KEY) {
        return req_fail(reader, CP_REQ_LOAD_SYNTAX);
    }
    if (reader->token.decoded_len >= sizeof reader->key) {
        return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
    }
    if (!cp_copy(reader->key, sizeof reader->key, reader->text)) {
        return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
    }
    return true;
}

static bool req_object_step(ReqReader *reader, bool *end)
{
    if (end == NULL) {
        return req_fail(reader, CP_REQ_LOAD_INVALID_ARGUMENT);
    }
    if (!req_next(reader)) {
        return false;
    }
    if (reader->token.kind == CP_JSON_TOKEN_OBJECT_END) {
        *end = true;
        return true;
    }
    if (reader->token.kind != CP_JSON_TOKEN_KEY) {
        return req_fail(reader, CP_REQ_LOAD_SYNTAX);
    }
    *end = false;
    return req_take_key(reader);
}

static bool req_find_key(const char *key, const char *const *names,
                         size_t count, size_t *index)
{
    if (key == NULL || names == NULL || index == NULL) {
        return false;
    }
    for (size_t i = 0U; i < count && i < 64U; ++i) {
        if (cp_text_is(key, names[i])) {
            *index = i;
            return true;
        }
    }
    return false;
}

static bool req_mark_key(ReqReader *reader, unsigned long long *seen,
                        size_t index)
{
    if (seen == NULL || index >= 64U) {
        return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
    }
    unsigned long long mask = 1ULL << (unsigned)index;
    if ((*seen & mask) != 0ULL) {
        return req_fail(reader, CP_REQ_LOAD_DUPLICATE_KEY);
    }
    *seen |= mask;
    return true;
}

static bool req_read_string(ReqReader *reader, char *out, size_t cap)
{
    if (!req_next(reader)) {
        return false;
    }
    if (reader->token.kind != CP_JSON_TOKEN_STRING) {
        return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
    }
    if (reader->token.decoded_len >= cap) {
        return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
    }
    if (!cp_copy(out, cap, reader->text)) {
        return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
    }
    return true;
}

static bool req_read_small_string(ReqReader *reader, char *out, size_t cap)
{
    if (out == NULL || cap == 0U) {
        return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
    }
    out[0] = '\0';
    return req_read_string(reader, out, cap);
}

static bool req_read_bool(ReqReader *reader, bool *out)
{
    if (!req_next(reader)) {
        return false;
    }
    if (reader->token.kind == CP_JSON_TOKEN_TRUE) {
        *out = true;
        return true;
    }
    if (reader->token.kind == CP_JSON_TOKEN_FALSE) {
        *out = false;
        return true;
    }
    return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
}

static bool req_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

static void req_exponent_digit(int64_t *value, bool *huge, char c)
{
    if (*huge) {
        return;
    }
    int64_t next = *value * 10 + (int64_t)(c - '0');
    if (next > REQ_EXPONENT_CAP) {
        *huge = true;
        *value = REQ_EXPONENT_CAP;
        return;
    }
    *value = next;
}

static bool req_parse_exponent(const char *lexeme, size_t len, size_t *pos,
                               int64_t *exponent)
{
    size_t i = *pos + 1U;
    if (i >= len) {
        return false;
    }
    bool negative = false;
    if (lexeme[i] == '+' || lexeme[i] == '-') {
        negative = (bool)(lexeme[i] == '-');
        i++;
    }
    if (i >= len || !req_digit(lexeme[i])) {
        return false;
    }
    int64_t value = 0;
    bool huge = false;
    while (i < len && req_digit(lexeme[i])) {
        req_exponent_digit(&value, &huge, lexeme[i]);
        i++;
    }
    *pos = i;
    *exponent = negative ? -value : value;
    return true;
}

static bool req_parse_number_parts(const char *lexeme, size_t len,
                                   ReqNumberParts *parts)
{
    if (lexeme == NULL || parts == NULL || len == 0U) {
        return false;
    }
    req_zero(parts, sizeof *parts);
    size_t pos = 0U;
    if (lexeme[pos] == '-') {
        parts->negative = true;
        pos++;
        if (pos >= len) {
            return false;
        }
    }
    parts->int_start = pos;
    if (lexeme[pos] == '0') {
        pos++;
        if (pos < len && req_digit(lexeme[pos])) {
            return false;
        }
    } else if (lexeme[pos] >= '1' && lexeme[pos] <= '9') {
        while (pos < len && req_digit(lexeme[pos])) {
            pos++;
        }
    } else {
        return false;
    }
    parts->int_len = pos - parts->int_start;
    parts->frac_start = pos;
    if (pos < len && lexeme[pos] == '.') {
        pos++;
        parts->frac_start = pos;
        if (pos >= len || !req_digit(lexeme[pos])) {
            return false;
        }
        while (pos < len && req_digit(lexeme[pos])) {
            pos++;
        }
        parts->frac_len = pos - parts->frac_start;
    }
    int64_t exponent = 0;
    if (pos < len && (lexeme[pos] == 'e' || lexeme[pos] == 'E')) {
        if (!req_parse_exponent(lexeme, len, &pos, &exponent)) {
            return false;
        }
    }
    if (pos != len) {
        return false;
    }
    parts->exponent = exponent;
    return true;
}

static char req_number_digit(const char *lexeme, const ReqNumberParts *parts,
                             size_t index)
{
    if (index < parts->int_len) {
        return lexeme[parts->int_start + index];
    }
    return lexeme[parts->frac_start + (index - parts->int_len)];
}

static ReqNumberResult req_accumulate_digits(
    const char *lexeme, const ReqNumberParts *parts, size_t first, size_t last,
    uint64_t *magnitude)
{
    uint64_t value = 0ULL;
    for (size_t i = first; i <= last; ++i) {
        uint64_t digit = (uint64_t)(req_number_digit(lexeme, parts, i) - '0');
        if (value > (UINT64_MAX - digit) / 10ULL) {
            return REQ_NUMBER_OVERFLOW;
        }
        value = value * 10ULL + digit;
    }
    *magnitude = value;
    return REQ_NUMBER_OK;
}

static ReqNumberResult req_scale_digits(uint64_t magnitude, int64_t scale, // NOLINT(bugprone-easily-swappable-parameters)
                                        bool negative, int64_t *out)
{
    uint64_t limit = negative
        ? (uint64_t)INT64_MAX + 1ULL
        : (uint64_t)INT64_MAX;
    for (int64_t step = 0; step < scale; ++step) {
        if (magnitude > limit / 10ULL) {
            return REQ_NUMBER_OVERFLOW;
        }
        magnitude = magnitude * 10ULL;
    }
    if (magnitude > limit) {
        return REQ_NUMBER_OVERFLOW;
    }
    if (negative) {
        if (magnitude == (uint64_t)INT64_MAX + 1ULL) {
            *out = INT64_MIN;
        } else {
            *out = -(int64_t)magnitude;
        }
    } else {
        *out = (int64_t)magnitude;
    }
    return REQ_NUMBER_OK;
}

static bool req_number_significant(const char *lexeme,
                                   const ReqNumberParts *parts,
                                   size_t *first, size_t *last)
{
    size_t total = parts->int_len + parts->frac_len;
    size_t first_found = total;
    size_t last_found = 0U;
    bool any = false;
    for (size_t i = 0U; i < total; ++i) {
        if (req_number_digit(lexeme, parts, i) == '0') {
            continue;
        }
        if (!any) {
            first_found = i;
            any = true;
        }
        last_found = i;
    }
    *first = first_found;
    *last = last_found;
    return any;
}

static ReqNumberResult req_number_micro(const char *lexeme, size_t len,
                                        int64_t *out)
{
    if (out == NULL) {
        return REQ_NUMBER_SYNTAX;
    }
    ReqNumberParts parts;
    if (!req_parse_number_parts(lexeme, len, &parts)) {
        return REQ_NUMBER_SYNTAX;
    }
    size_t first = 0U;
    size_t last = 0U;
    if (!req_number_significant(lexeme, &parts, &first, &last)) {
        *out = 0;
        return REQ_NUMBER_OK;
    }
    size_t total = parts.int_len + parts.frac_len;
    size_t trailing = total - 1U - last;
    size_t significant = last - first + 1U;
    int64_t scale = parts.exponent - (int64_t)parts.frac_len + 6
        + (int64_t)trailing;
    if (scale < 0) {
        return REQ_NUMBER_PRECISION;
    }
    if (significant > 19U || scale > (int64_t)(19U - significant)) {
        return REQ_NUMBER_OVERFLOW;
    }
    uint64_t magnitude = 0ULL;
    ReqNumberResult result = req_accumulate_digits(lexeme, &parts, first,
                                                   last, &magnitude);
    if (result != REQ_NUMBER_OK) {
        return result;
    }
    return req_scale_digits(magnitude, scale, parts.negative, out);
}

bool cp_json_number_micro(const char *lexeme, size_t len, int64_t *out)
{
    return (bool)(req_number_micro(lexeme, len, out) == REQ_NUMBER_OK);
}

static bool req_convert_number(ReqReader *reader, int64_t *value)
{
    ReqNumberResult result = req_number_micro(reader->token.lexeme,
                                              reader->token.lexeme_len,
                                              value);
    if (result == REQ_NUMBER_PRECISION) {
        return req_fail(reader, CP_REQ_LOAD_NUMBER_PRECISION);
    }
    if (result == REQ_NUMBER_OVERFLOW) {
        return req_fail(reader, CP_REQ_LOAD_NUMBER_OVERFLOW);
    }
    if (result != REQ_NUMBER_OK) {
        return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
    }
    return true;
}

static bool req_read_number(ReqReader *reader, int64_t *value)
{
    if (!req_next(reader)) {
        return false;
    }
    if (reader->token.kind != CP_JSON_TOKEN_NUMBER) {
        return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
    }
    return req_convert_number(reader, value);
}

static bool req_parse_point_name(const char *name, CpOperatingPoint *point)
{
    if (cp_text_is(name, "nominal")) {
        *point = CP_OPERATING_NOMINAL;
        return true;
    }
    if (cp_text_is(name, "worst_case")) {
        *point = CP_OPERATING_WORST_CASE;
        return true;
    }
    if (cp_text_is(name, "transient")) {
        *point = CP_OPERATING_TRANSIENT;
        return true;
    }
    return false;
}

static bool req_read_point(ReqReader *reader, CpOperatingPoint *point)
{
    char buffer[16] = {0};
    if (!req_read_small_string(reader, buffer, sizeof buffer)) {
        return false;
    }
    if (!req_parse_point_name(buffer, point)) {
        return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
    }
    return true;
}

static bool req_parse_mode_name(const char *name, CpLoadMode *mode)
{
    if (cp_text_is(name, "unspecified")) {
        *mode = CP_LOAD_MODE_UNSPECIFIED;
        return true;
    }
    if (cp_text_is(name, "continuous")) {
        *mode = CP_LOAD_MODE_CONTINUOUS;
        return true;
    }
    if (cp_text_is(name, "peak")) {
        *mode = CP_LOAD_MODE_PEAK;
        return true;
    }
    return false;
}

static bool req_parse_verification_kind(const char *name,
                                        CpVerificationKind *kind)
{
    if (cp_text_is(name, "calculation")) {
        *kind = CP_VERIFICATION_CALCULATION;
        return true;
    }
    if (cp_text_is(name, "simulation")) {
        *kind = CP_VERIFICATION_SIMULATION;
        return true;
    }
    if (cp_text_is(name, "bench")) {
        *kind = CP_VERIFICATION_BENCH;
        return true;
    }
    if (cp_text_is(name, "inspection")) {
        *kind = CP_VERIFICATION_INSPECTION;
        return true;
    }
    if (cp_text_is(name, "review")) {
        *kind = CP_VERIFICATION_REVIEW;
        return true;
    }
    return false;
}

static bool req_parse_unit_value(ReqReader *reader, CpUnit *unit)
{
    char buffer[64] = {0};
    if (!req_read_small_string(reader, buffer, sizeof buffer)) {
        return false;
    }
    if (!cp_unit_parse(buffer, unit)) {
        return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
    }
    return true;
}

static bool req_parse_endpoint_object_body(ReqReader *reader,
                                           ReqEndpoint *endpoint)
{
    static const char *const names[] = {"value", "unit"};
    unsigned long long seen = 0ULL;
    int64_t value = 0;
    CpUnit unit = CP_UNIT_NONE;
    bool ended = false;
    for (size_t step = 0U; step < REQ_OBJECT_LOOP_CAP; ++step) {
        bool end = false;
        if (!req_object_step(reader, &end)) {
            return false;
        }
        if (end) {
            ended = true;
            break;
        }
        size_t index = 0U;
        if (!req_find_key(reader->key, names, 2U, &index)) {
            return req_fail(reader, CP_REQ_LOAD_UNKNOWN_FIELD);
        }
        if (!req_mark_key(reader, &seen, index)) {
            return false;
        }
        bool ok = false;
        if (index == 0U) {
            ok = req_read_number(reader, &value);
        } else {
            ok = req_parse_unit_value(reader, &unit);
        }
        if (!ok) {
            return false;
        }
    }
    if (!ended) {
        return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
    }
    endpoint->present = true;
    endpoint->scalar = false;
    endpoint->has_value = (bool)((seen & 1ULL) != 0ULL);
    endpoint->has_unit = (bool)((seen & 2ULL) != 0ULL);
    endpoint->value_micro = value;
    endpoint->unit = unit;
    return true;
}

static bool req_parse_endpoint(ReqReader *reader, ReqEndpoint *endpoint)
{
    req_zero(endpoint, sizeof *endpoint);
    endpoint->unit = CP_UNIT_NONE;
    if (!req_next(reader)) {
        return false;
    }
    if (reader->token.kind == CP_JSON_TOKEN_NUMBER) {
        endpoint->present = true;
        endpoint->scalar = true;
        return req_convert_number(reader, &endpoint->value_micro);
    }
    if (reader->token.kind != CP_JSON_TOKEN_OBJECT_BEGIN) {
        return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
    }
    return req_parse_endpoint_object_body(reader, endpoint);
}

_Static_assert(CP_OMIT_MIN_UNIT == CP_OMIT_MIN_VALUE * 2
                   && CP_OMIT_MAX_UNIT == CP_OMIT_MAX_VALUE * 2
                   && CP_OMIT_VALUE_UNIT == CP_OMIT_VALUE_VALUE * 2,
               "The unit bit of an endpoint follows its value bit.");

/* The members that a present endpoint omits. A scalar needs the enclosing
 * unit. An object needs its own value and unit. */
static unsigned req_endpoint_omissions(const ReqEndpoint *endpoint,
                                       bool has_parent, CpOmission value_bit)
{
    if (!endpoint->present) {
        return 0U;
    }
    if (endpoint->scalar) {
        return has_parent ? 0U : (unsigned)CP_OMIT_UNIT;
    }
    unsigned omitted = endpoint->has_value ? 0U : (unsigned)value_bit;
    if (!endpoint->has_unit) {
        omitted |= (unsigned)value_bit * 2U;
    }
    return omitted;
}

/* Copy an endpoint and refuse a unit conflict. An omitted unit stays unset. */
static bool req_resolve_endpoint(ReqReader *reader, const ReqEndpoint *endpoint,
                                 bool has_parent, CpUnit parent_unit,
                                 CpQuantity *out,
                                 CpRequirementsLoadStatus invalid_status)
{
    if (!endpoint->scalar && has_parent && endpoint->has_unit
        && endpoint->unit != parent_unit) {
        return req_fail(reader, invalid_status);
    }
    out->value_micro = endpoint->value_micro;
    out->unit = endpoint->scalar ? parent_unit : endpoint->unit;
    return true;
}

static bool req_read_kind(ReqReader *reader, ReqConditionParse *state)
{
    char buffer[16] = {0};
    if (!req_read_small_string(reader, buffer, sizeof buffer)) {
        return false;
    }
    if (cp_text_is(buffer, "load_mode")) {
        state->kind_present = true;
        state->kind_load = true;
        return true;
    }
    if (cp_text_is(buffer, "quantity")) {
        state->kind_present = true;
        state->kind_load = false;
        return true;
    }
    return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
}

static bool req_read_mode(ReqReader *reader, bool *present, CpLoadMode *mode)
{
    char buffer[16] = {0};
    if (!req_read_small_string(reader, buffer, sizeof buffer)) {
        return false;
    }
    if (!req_parse_mode_name(buffer, mode)) {
        return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
    }
    *present = true;
    return true;
}

static bool req_condition_field(ReqReader *reader, size_t index,
                                CpCondition *condition,
                                ReqConditionParse *state)
{
    if (index == 0U) {
        return req_read_string(reader, condition->name,
                               sizeof condition->name);
    }
    if (index == 1U) {
        return req_read_kind(reader, state);
    }
    if (index == 2U) {
        return req_read_mode(reader, &state->mode_present, &state->mode);
    }
    if (index == 3U) {
        return req_parse_endpoint(reader, &state->min);
    }
    if (index == 4U) {
        return req_parse_endpoint(reader, &state->max);
    }
    if (index == 5U) {
        return req_parse_endpoint(reader, &state->single);
    }
    if (!req_parse_unit_value(reader, &state->parent_unit)) {
        return false;
    }
    state->has_parent = true;
    return true;
}

static bool req_build_mode_condition(ReqReader *reader,
                                     CpCondition *condition,
                                     const ReqConditionParse *state)
{
    if (state->min.present || state->max.present
        || state->single.present || state->has_parent) {
        return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
    }
    condition->kind = CP_CONDITION_LOAD_MODE;
    condition->load_mode = state->mode;
    condition->omitted = (state->kind_present ? 0U : (unsigned)CP_OMIT_KIND)
        | (state->mode_present ? 0U : (unsigned)CP_OMIT_MODE);
    condition->min.unit = CP_UNIT_NONE;
    condition->max.unit = CP_UNIT_NONE;
    return true;
}

/* The members that a required range omits. */
static unsigned req_range_omissions(const ReqEndpoint *min_ep, // NOLINT(bugprone-easily-swappable-parameters)
                                    const ReqEndpoint *max_ep,
                                    bool has_parent)
{
    if (!min_ep->present && !max_ep->present) {
        return (unsigned)CP_OMIT_VALUE;
    }
    unsigned omitted = req_endpoint_omissions(min_ep, has_parent,
                                              CP_OMIT_MIN_VALUE)
        | req_endpoint_omissions(max_ep, has_parent, CP_OMIT_MAX_VALUE);
    if (!min_ep->present) {
        omitted |= (unsigned)CP_OMIT_MIN;
    }
    if (!max_ep->present) {
        omitted |= (unsigned)CP_OMIT_MAX;
    }
    return omitted;
}

static bool req_build_quantity_condition(ReqReader *reader,
                                         CpCondition *condition,
                                         const ReqConditionParse *state)
{
    if (state->mode_present) {
        return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
    }
    condition->kind = CP_CONDITION_QUANTITY;
    condition->load_mode = CP_LOAD_MODE_UNSPECIFIED;
    if (state->single.present) {
        if (state->min.present || state->max.present) {
            return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
        }
        if (!req_resolve_endpoint(reader, &state->single, state->has_parent,
                                  state->parent_unit, &condition->min,
                                  CP_REQ_LOAD_INVALID_VALUE)) {
            return false;
        }
        condition->max = condition->min;
        condition->omitted = req_endpoint_omissions(
            &state->single, state->has_parent, CP_OMIT_VALUE_VALUE);
        return true;
    }
    condition->omitted = req_range_omissions(&state->min, &state->max,
                                             state->has_parent);
    if (!req_resolve_endpoint(reader, &state->min, state->has_parent,
                              state->parent_unit, &condition->min,
                              CP_REQ_LOAD_INVALID_VALUE)) {
        return false;
    }
    return req_resolve_endpoint(reader, &state->max, state->has_parent,
                                state->parent_unit, &condition->max,
                                CP_REQ_LOAD_INVALID_VALUE);
}

static bool req_parse_condition_body(ReqReader *reader,
                                     CpCondition *condition)
{
    static const char *const names[] = {
        "name", "kind", "mode", "min", "max", "value", "unit"
    };
    ReqConditionParse state;
    req_zero(&state, sizeof state);
    state.parent_unit = CP_UNIT_NONE;
    state.mode = CP_LOAD_MODE_UNSPECIFIED;
    unsigned long long seen = 0ULL;
    bool ended = false;
    for (size_t step = 0U; step < REQ_OBJECT_LOOP_CAP; ++step) {
        bool end = false;
        if (!req_object_step(reader, &end)) {
            return false;
        }
        if (end) {
            ended = true;
            break;
        }
        size_t index = 0U;
        if (!req_find_key(reader->key, names, 7U, &index)) {
            return req_fail(reader, CP_REQ_LOAD_UNKNOWN_FIELD);
        }
        if (!req_mark_key(reader, &seen, index)) {
            return false;
        }
        if (!req_condition_field(reader, index, condition, &state)) {
            return false;
        }
    }
    if (!ended) {
        return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
    }
    /* A mode without a kind is a load mode when no quantity member is
     * present. Otherwise the members contradict each other. */
    bool mode_only = (bool)(!state.kind_present && state.mode_present
                            && !state.min.present && !state.max.present
                            && !state.single.present && !state.has_parent);
    if (state.kind_load || mode_only) {
        return req_build_mode_condition(reader, condition, &state);
    }
    return req_build_quantity_condition(reader, condition, &state);
}

static bool req_parse_conditions_array(ReqReader *reader,
                                       CpOperatingCase *operating_case)
{
    if (!req_expect_begin(reader, CP_JSON_TOKEN_ARRAY_BEGIN)) {
        return false;
    }
    for (size_t step = 0U; step <= CP_REQ_MAX_CONDITIONS; ++step) {
        if (!req_next(reader)) {
            return false;
        }
        if (reader->token.kind == CP_JSON_TOKEN_ARRAY_END) {
            return true;
        }
        if (reader->token.kind != CP_JSON_TOKEN_OBJECT_BEGIN) {
            return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
        }
        if (operating_case->condition_count >= CP_REQ_MAX_CONDITIONS) {
            return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
        }
        CpCondition *condition =
            &operating_case->conditions[operating_case->condition_count];
        req_zero(condition, sizeof *condition);
        condition->min.unit = CP_UNIT_NONE;
        condition->max.unit = CP_UNIT_NONE;
        if (!req_parse_condition_body(reader, condition)) {
            return false;
        }
        operating_case->condition_count++;
    }
    return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
}

static bool req_parse_case_body(ReqReader *reader,
                                CpOperatingCase *operating_case)
{
    static const char *const names[] = {"point", "conditions"};
    unsigned long long seen = 0ULL;
    bool ended = false;
    for (size_t step = 0U; step < REQ_OBJECT_LOOP_CAP; ++step) {
        bool end = false;
        if (!req_object_step(reader, &end)) {
            return false;
        }
        if (end) {
            ended = true;
            break;
        }
        size_t index = 0U;
        if (!req_find_key(reader->key, names, 2U, &index)) {
            return req_fail(reader, CP_REQ_LOAD_UNKNOWN_FIELD);
        }
        if (!req_mark_key(reader, &seen, index)) {
            return false;
        }
        bool ok = false;
        if (index == 0U) {
            ok = req_read_point(reader, &operating_case->point);
        } else {
            ok = req_parse_conditions_array(reader, operating_case);
        }
        if (!ok) {
            return false;
        }
    }
    if (!ended) {
        return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
    }
    if ((seen & 1ULL) == 0ULL) {
        operating_case->omitted = (unsigned)CP_OMIT_POINT;
    }
    return true;
}

static bool req_parse_cases_array(ReqReader *reader, CpRequirement *requirement)
{
    if (!req_expect_begin(reader, CP_JSON_TOKEN_ARRAY_BEGIN)) {
        return false;
    }
    for (size_t step = 0U; step <= CP_REQ_MAX_CASES; ++step) {
        if (!req_next(reader)) {
            return false;
        }
        if (reader->token.kind == CP_JSON_TOKEN_ARRAY_END) {
            return true;
        }
        if (reader->token.kind != CP_JSON_TOKEN_OBJECT_BEGIN) {
            return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
        }
        if (requirement->case_count >= CP_REQ_MAX_CASES) {
            return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
        }
        CpOperatingCase *operating_case =
            &requirement->cases[requirement->case_count];
        req_zero(operating_case, sizeof *operating_case);
        if (!req_parse_case_body(reader, operating_case)) {
            return false;
        }
        requirement->case_count++;
    }
    return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
}

static bool req_parse_source_body(ReqReader *reader, CpSourceClause *source)
{
    static const char *const names[] = {"reference", "excerpt"};
    unsigned long long seen = 0ULL;
    bool ended = false;
    for (size_t step = 0U; step < REQ_OBJECT_LOOP_CAP; ++step) {
        bool end = false;
        if (!req_object_step(reader, &end)) {
            return false;
        }
        if (end) {
            ended = true;
            break;
        }
        size_t index = 0U;
        if (!req_find_key(reader->key, names, 2U, &index)) {
            return req_fail(reader, CP_REQ_LOAD_UNKNOWN_FIELD);
        }
        if (!req_mark_key(reader, &seen, index)) {
            return false;
        }
        bool ok = false;
        if (index == 0U) {
            ok = req_read_string(reader, source->reference,
                                 sizeof source->reference);
        } else {
            ok = req_read_string(reader, source->excerpt,
                                 sizeof source->excerpt);
        }
        if (!ok) {
            return false;
        }
    }
    if (!ended) {
        return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
    }
    return true;
}

static bool req_parse_sources_array(ReqReader *reader,
                                    CpRequirement *requirement)
{
    if (!req_expect_begin(reader, CP_JSON_TOKEN_ARRAY_BEGIN)) {
        return false;
    }
    for (size_t step = 0U; step <= CP_REQ_MAX_SOURCES; ++step) {
        if (!req_next(reader)) {
            return false;
        }
        if (reader->token.kind == CP_JSON_TOKEN_ARRAY_END) {
            return true;
        }
        if (reader->token.kind != CP_JSON_TOKEN_OBJECT_BEGIN) {
            return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
        }
        if (requirement->source_count >= CP_REQ_MAX_SOURCES) {
            return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
        }
        CpSourceClause *source =
            &requirement->sources[requirement->source_count];
        req_zero(source, sizeof *source);
        if (!req_parse_source_body(reader, source)) {
            return false;
        }
        requirement->source_count++;
    }
    return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
}

static bool req_parse_stages(ReqReader *reader, unsigned *stages)
{
    if (!req_expect_begin(reader, CP_JSON_TOKEN_ARRAY_BEGIN)) {
        return false;
    }
    for (size_t step = 0U; step <= REQ_STAGE_ITEM_CAP; ++step) {
        if (!req_next(reader)) {
            return false;
        }
        if (reader->token.kind == CP_JSON_TOKEN_ARRAY_END) {
            return true;
        }
        if (reader->token.kind != CP_JSON_TOKEN_STRING) {
            return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
        }
        unsigned stage = 0U;
        if (cp_text_is(reader->text, "schematic")) {
            stage = (unsigned)CP_STAGE_SCHEMATIC;
        } else if (cp_text_is(reader->text, "production")) {
            stage = (unsigned)CP_STAGE_PRODUCTION;
        }
        if (stage == 0U || (*stages & stage) != 0U) {
            return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
        }
        *stages |= stage;
    }
    return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
}

static bool req_verification_field(ReqReader *reader, size_t index,
                                   CpVerificationMethod *method)
{
    if (index == 0U) {
        return req_read_string(reader, method->name, sizeof method->name);
    }
    if (index == 1U) {
        char buffer[16] = {0};
        if (!req_read_small_string(reader, buffer, sizeof buffer)) {
            return false;
        }
        if (!req_parse_verification_kind(buffer, &method->kind)) {
            return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
        }
        return true;
    }
    return req_parse_stages(reader, &method->stages);
}

static bool req_parse_verification_body(ReqReader *reader,
                                        CpVerificationMethod *method)
{
    static const char *const names[] = {"name", "kind", "required_at"};
    unsigned long long seen = 0ULL;
    bool ended = false;
    for (size_t step = 0U; step < REQ_OBJECT_LOOP_CAP; ++step) {
        bool end = false;
        if (!req_object_step(reader, &end)) {
            return false;
        }
        if (end) {
            ended = true;
            break;
        }
        size_t index = 0U;
        if (!req_find_key(reader->key, names, 3U, &index)) {
            return req_fail(reader, CP_REQ_LOAD_UNKNOWN_FIELD);
        }
        if (!req_mark_key(reader, &seen, index)) {
            return false;
        }
        if (!req_verification_field(reader, index, method)) {
            return false;
        }
    }
    if (!ended) {
        return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
    }
    if ((seen & 2ULL) == 0ULL) {
        method->omitted = (unsigned)CP_OMIT_KIND;
    }
    return true;
}

static bool req_parse_verifications_array(ReqReader *reader,
                                          CpRequirement *requirement)
{
    if (!req_expect_begin(reader, CP_JSON_TOKEN_ARRAY_BEGIN)) {
        return false;
    }
    for (size_t step = 0U; step <= CP_REQ_MAX_VERIFICATIONS; ++step) {
        if (!req_next(reader)) {
            return false;
        }
        if (reader->token.kind == CP_JSON_TOKEN_ARRAY_END) {
            return true;
        }
        if (reader->token.kind != CP_JSON_TOKEN_OBJECT_BEGIN) {
            return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
        }
        if (requirement->verification_count >= CP_REQ_MAX_VERIFICATIONS) {
            return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
        }
        CpVerificationMethod *method =
            &requirement->verifications[requirement->verification_count];
        req_zero(method, sizeof *method);
        if (!req_parse_verification_body(reader, method)) {
            return false;
        }
        requirement->verification_count++;
    }
    return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
}

static bool req_limits_field(ReqReader *reader, size_t index,
                             ReqLimitParse *state)
{
    if (index == 0U) {
        return req_parse_endpoint(reader, &state->min);
    }
    if (index == 1U) {
        return req_parse_endpoint(reader, &state->max);
    }
    if (!req_parse_unit_value(reader, &state->parent_unit)) {
        return false;
    }
    state->has_parent = true;
    return true;
}

static bool req_resolve_limits(ReqReader *reader, CpLimit *limit,
                               const ReqLimitParse *state)
{
    req_zero(limit, sizeof *limit);
    limit->omitted = req_endpoint_omissions(&state->min, state->has_parent,
                                            CP_OMIT_MIN_VALUE)
        | req_endpoint_omissions(&state->max, state->has_parent,
                                 CP_OMIT_MAX_VALUE);
    limit->min.unit = CP_UNIT_NONE;
    limit->max.unit = CP_UNIT_NONE;
    if (state->min.present) {
        if (!req_resolve_endpoint(reader, &state->min, state->has_parent,
                                  state->parent_unit, &limit->min,
                                  CP_REQ_LOAD_INVALID_VALUE)) {
            return false;
        }
        limit->has_min = true;
    }
    if (state->max.present) {
        if (!req_resolve_endpoint(reader, &state->max, state->has_parent,
                                  state->parent_unit, &limit->max,
                                  CP_REQ_LOAD_INVALID_VALUE)) {
            return false;
        }
        limit->has_max = true;
    }
    return true;
}

static bool req_parse_limits(ReqReader *reader, CpLimit *limit)
{
    static const char *const names[] = {"min", "max", "unit"};
    if (!req_expect_begin(reader, CP_JSON_TOKEN_OBJECT_BEGIN)) {
        return false;
    }
    unsigned long long seen = 0ULL;
    ReqLimitParse state;
    req_zero(&state, sizeof state);
    state.min.unit = CP_UNIT_NONE;
    state.max.unit = CP_UNIT_NONE;
    state.parent_unit = CP_UNIT_NONE;
    bool ended = false;
    for (size_t step = 0U; step < REQ_OBJECT_LOOP_CAP; ++step) {
        bool end = false;
        if (!req_object_step(reader, &end)) {
            return false;
        }
        if (end) {
            ended = true;
            break;
        }
        size_t index = 0U;
        if (!req_find_key(reader->key, names, 3U, &index)) {
            return req_fail(reader, CP_REQ_LOAD_UNKNOWN_FIELD);
        }
        if (!req_mark_key(reader, &seen, index)) {
            return false;
        }
        if (!req_limits_field(reader, index, &state)) {
            return false;
        }
    }
    if (!ended) {
        return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
    }
    return req_resolve_limits(reader, limit, &state);
}

static bool req_parse_measurement_field(ReqReader *reader,
                                        CpRequirement *requirement)
{
    char buffer[32] = {0};
    if (!req_read_small_string(reader, buffer, sizeof buffer)) {
        return false;
    }
    CpMeasurement measurement = CP_MEASUREMENT_NONE;
    if (!cp_measurement_parse(buffer, &measurement)) {
        return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
    }
    requirement->measurement = measurement;
    return true;
}

static bool req_requirement_field(ReqReader *reader, size_t index,
                                  CpRequirement *requirement)
{
    switch (index) {
    case 0:
        return req_read_string(reader, requirement->id,
                               sizeof requirement->id);
    case 1:
        return req_parse_sources_array(reader, requirement);
    case 2:
        return req_read_string(reader, requirement->subject,
                               sizeof requirement->subject);
    case 3:
        return req_parse_measurement_field(reader, requirement);
    case 4:
        return req_parse_limits(reader, &requirement->limits);
    case 5:
        return req_parse_cases_array(reader, requirement);
    case 6:
        return req_parse_verifications_array(reader, requirement);
    default:
        requirement->has_mandatory = true;
        return req_read_bool(reader, &requirement->mandatory);
    }
}

static bool req_parse_requirement_body(ReqReader *reader,
                                       CpRequirement *requirement)
{
    static const char *const names[] = {
        "id", "sources", "subject", "measurement", "limits",
        "operating_points", "verification", "mandatory"
    };
    unsigned long long seen = 0ULL;
    bool ended = false;
    for (size_t step = 0U; step < REQ_OBJECT_LOOP_CAP; ++step) {
        bool end = false;
        if (!req_object_step(reader, &end)) {
            return false;
        }
        if (end) {
            ended = true;
            break;
        }
        size_t index = 0U;
        if (!req_find_key(reader->key, names, 8U, &index)) {
            return req_fail(reader, CP_REQ_LOAD_UNKNOWN_FIELD);
        }
        if (!req_mark_key(reader, &seen, index)) {
            return false;
        }
        if (!req_requirement_field(reader, index, requirement)) {
            return false;
        }
    }
    if (!ended) {
        return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
    }
    return true;
}

static bool req_parse_requirements_array(ReqReader *reader,
                                         CpRequirementSet *set)
{
    if (!req_expect_begin(reader, CP_JSON_TOKEN_ARRAY_BEGIN)) {
        return false;
    }
    for (size_t step = 0U; step <= CP_REQ_MAX_REQUIREMENTS; ++step) {
        if (!req_next(reader)) {
            return false;
        }
        if (reader->token.kind == CP_JSON_TOKEN_ARRAY_END) {
            return true;
        }
        if (reader->token.kind != CP_JSON_TOKEN_OBJECT_BEGIN) {
            return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
        }
        if (set->requirement_count >= CP_REQ_MAX_REQUIREMENTS) {
            return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
        }
        CpRequirement *requirement =
            &set->requirements[set->requirement_count];
        cp_requirement_init(requirement);
        if (!req_parse_requirement_body(reader, requirement)) {
            return false;
        }
        set->requirement_count++;
    }
    return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
}

static bool req_text_ok(const char *text, size_t cap, bool allow_empty,
                        bool allow_space)
{
    for (size_t i = 0U; i < cap; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c == 0U) {
            return (bool)(allow_empty || i > 0U);
        }
        if (c < 32U || c > 126U) {
            return false;
        }
        if (!allow_space && c == (unsigned char)' ') {
            return false;
        }
    }
    return false;
}

static bool req_id_ok(const char *text)
{
    for (size_t i = 0U; i < CP_REQ_ID_CAP; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c == 0U) {
            return (bool)(i > 0U);
        }
        bool letter = (bool)((c >= (unsigned char)'A' && c <= (unsigned char)'Z')
                             || (c >= (unsigned char)'a'
                                 && c <= (unsigned char)'z'));
        bool digit = (bool)(c >= (unsigned char)'0'
                            && c <= (unsigned char)'9');
        if (!letter && !digit && c != (unsigned char)'.'
            && c != (unsigned char)'_' && c != (unsigned char)'-') {
            return false;
        }
    }
    return false;
}

static bool req_trace_field(ReqReader *reader, size_t index,
                            CpResolutionTrace *trace, ReqEndpoint *min_ep,
                            ReqEndpoint *max_ep, CpUnit *parent_unit,
                            bool *has_parent)
{
    if (index == 0U) {
        return req_read_string(reader, trace->requirement_id,
                               sizeof trace->requirement_id);
    }
    if (index == 1U) {
        return req_read_string(reader, trace->source_reference,
                               sizeof trace->source_reference);
    }
    if (index == 2U) {
        return req_read_string(reader, trace->source_excerpt,
                               sizeof trace->source_excerpt);
    }
    if (index == 3U) {
        return req_read_string(reader, trace->subject,
                               sizeof trace->subject);
    }
    if (index == 4U) {
        return req_read_point(reader, &trace->point);
    }
    if (index == 5U) {
        return req_read_string(reader, trace->condition_name,
                               sizeof trace->condition_name);
    }
    if (index == 6U) {
        return req_parse_endpoint(reader, min_ep);
    }
    if (index == 7U) {
        return req_parse_endpoint(reader, max_ep);
    }
    if (index == 8U) {
        char buffer[16] = {0};
        if (!req_read_small_string(reader, buffer, sizeof buffer)) {
            return false;
        }
        if (!req_parse_mode_name(buffer, &trace->resolved_mode)) {
            return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
        }
        return true;
    }
    if (index == 9U) {
        return req_read_string(reader, trace->resolution_source,
                               sizeof trace->resolution_source);
    }
    if (!req_parse_unit_value(reader, parent_unit)) {
        return false;
    }
    *has_parent = true;
    return true;
}

static bool req_trace_quantities(ReqReader *reader, CpResolutionTrace *trace,
                                 const ReqEndpoint *min_ep,
                                 const ReqEndpoint *max_ep, bool has_parent,
                                 CpUnit parent_unit)
{
    /* Both bounds are optional together. One bound, or a unit for bounds,
     * requires the others. */
    if (min_ep->present || max_ep->present || has_parent) {
        trace->omitted |= req_range_omissions(min_ep, max_ep, has_parent);
    }
    if (!req_resolve_endpoint(reader, min_ep, has_parent, parent_unit,
                              &trace->min, CP_REQ_LOAD_INVALID_RESOLUTION)
        || !req_resolve_endpoint(reader, max_ep, has_parent, parent_unit,
                                 &trace->max,
                                 CP_REQ_LOAD_INVALID_RESOLUTION)) {
        return false;
    }
    return true;
}

/* An absent bound or unit is not wrong. It is reported as an omission. */
static bool req_trace_bound_ok(const CpQuantity *bound)
{
    if (bound->unit == CP_UNIT_NONE) {
        return true;
    }
    CpDimension dimension = CP_DIM_NONE;
    int64_t canonical = 0;
    return (bool)(cp_unit_dimension(bound->unit, &dimension)
                  && dimension == CP_DIM_CURRENT
                  && cp_quantity_canonical(bound, &canonical));
}

static bool req_trace_quantities_ok(const CpResolutionTrace *trace)
{
    if (!req_trace_bound_ok(&trace->min) || !req_trace_bound_ok(&trace->max)) {
        return false;
    }
    if (trace->min.unit == CP_UNIT_NONE
        || (trace->omitted & (unsigned)CP_OMIT_ANY_BOUND) != 0U) {
        return true;
    }
    int order = 0;
    return (bool)(cp_quantity_compare(&trace->min, &trace->max, &order)
                  && order <= 0);
}

static bool req_trace_semantics(ReqReader *reader, const CpResolutionTrace *trace)
{
    bool has_id = (bool)(trace->requirement_id[0] != '\0');
    if ((has_id && !req_id_ok(trace->requirement_id))
        || !req_text_ok(trace->source_reference,
                        CP_REQ_SOURCE_CAP, true, false)
        || !req_text_ok(trace->source_excerpt, CP_REQ_EXCERPT_CAP, true, true)
        || !req_text_ok(trace->subject, CP_REQ_SUBJECT_CAP, true, true)
        || !req_text_ok(trace->condition_name,
                        CP_REQ_CONDITION_CAP, true, false)
        || !req_text_ok(trace->resolution_source,
                        CP_REQ_SOURCE_CAP, true, false)) {
        return req_fail(reader, CP_REQ_LOAD_INVALID_RESOLUTION);
    }
    if ((trace->omitted & (unsigned)CP_OMIT_MODE) == 0U
        && trace->resolved_mode != CP_LOAD_MODE_CONTINUOUS
        && trace->resolved_mode != CP_LOAD_MODE_PEAK) {
        return req_fail(reader, CP_REQ_LOAD_INVALID_RESOLUTION);
    }
    if (!req_trace_quantities_ok(trace)) {
        return req_fail(reader, CP_REQ_LOAD_INVALID_RESOLUTION);
    }
    return true;
}

/* Empty text gives no information, so it counts as omitted. Only the source
 * clause can be empty, because a condition can have no clause. */
static unsigned req_trace_omissions(const CpResolutionTrace *trace,
                                    unsigned long long seen)
{
    const struct {
        bool omitted;
        CpOmission omission;
    } members[] = {
        {(bool)(trace->requirement_id[0] == '\0'), CP_OMIT_ID},
        {(bool)((seen & (1ULL << 1U)) == 0ULL), CP_OMIT_SOURCE_REFERENCE},
        {(bool)((seen & (1ULL << 2U)) == 0ULL), CP_OMIT_SOURCE_EXCERPT},
        {(bool)(trace->subject[0] == '\0'), CP_OMIT_SUBJECT},
        {(bool)((seen & (1ULL << 4U)) == 0ULL), CP_OMIT_POINT},
        {(bool)(trace->condition_name[0] == '\0'), CP_OMIT_CONDITION_NAME},
        {(bool)((seen & (1ULL << 8U)) == 0ULL), CP_OMIT_MODE},
        {(bool)(trace->resolution_source[0] == '\0'),
         CP_OMIT_RESOLUTION_SOURCE}
    };
    unsigned omitted = 0U;
    for (size_t i = 0U; i < sizeof members / sizeof members[0]; ++i) {
        if (members[i].omitted) {
            omitted |= (unsigned)members[i].omission;
        }
    }
    return omitted;
}

static bool req_parse_trace_body(ReqReader *reader, CpResolutionTrace *trace)
{
    static const char *const names[] = {
        "requirement_id", "source_reference", "source_excerpt", "subject",
        "point", "condition_name", "min", "max", "resolved_mode",
        "resolution_source", "unit"
    };
    unsigned long long seen = 0ULL;
    ReqEndpoint min_ep;
    ReqEndpoint max_ep;
    req_zero(&min_ep, sizeof min_ep);
    req_zero(&max_ep, sizeof max_ep);
    min_ep.unit = CP_UNIT_NONE;
    max_ep.unit = CP_UNIT_NONE;
    CpUnit parent_unit = CP_UNIT_NONE;
    bool has_parent = false;
    bool ended = false;
    for (size_t step = 0U; step < REQ_OBJECT_LOOP_CAP; ++step) {
        bool end = false;
        if (!req_object_step(reader, &end)) {
            return false;
        }
        if (end) {
            ended = true;
            break;
        }
        size_t index = 0U;
        if (!req_find_key(reader->key, names, 11U, &index)) {
            return req_fail(reader, CP_REQ_LOAD_UNKNOWN_FIELD);
        }
        if (!req_mark_key(reader, &seen, index)) {
            return false;
        }
        if (!req_trace_field(reader, index, trace, &min_ep, &max_ep,
                             &parent_unit, &has_parent)) {
            return false;
        }
    }
    if (!ended) {
        return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
    }
    trace->omitted = req_trace_omissions(trace, seen);
    if (!req_trace_quantities(reader, trace, &min_ep, &max_ep, has_parent,
                              parent_unit)) {
        return false;
    }
    return req_trace_semantics(reader, trace);
}

static bool req_parse_resolutions_array(ReqReader *reader,
                                        CpRequirementsDocument *document)
{
    if (!req_expect_begin(reader, CP_JSON_TOKEN_ARRAY_BEGIN)) {
        return false;
    }
    for (size_t step = 0U; step <= CP_REQ_MAX_RESOLUTIONS; ++step) {
        if (!req_next(reader)) {
            return false;
        }
        if (reader->token.kind == CP_JSON_TOKEN_ARRAY_END) {
            return true;
        }
        if (reader->token.kind != CP_JSON_TOKEN_OBJECT_BEGIN) {
            return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
        }
        if (document->resolution_count >= CP_REQ_MAX_RESOLUTIONS) {
            return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
        }
        CpResolutionTrace *trace =
            &document->resolutions[document->resolution_count];
        req_zero(trace, sizeof *trace);
        if (!req_parse_trace_body(reader, trace)) {
            return false;
        }
        document->resolution_count++;
    }
    return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
}

static bool req_parse_schema(ReqReader *reader)
{
    char buffer[40] = {0};
    if (!req_read_small_string(reader, buffer, sizeof buffer)) {
        return false;
    }
    if (!cp_text_is(buffer, COPPERLINE_REQUIREMENTS_SCHEMA)) {
        return req_fail(reader, CP_REQ_LOAD_INVALID_SCHEMA);
    }
    return true;
}

static bool req_parse_brief(ReqReader *reader, CpRequirementsDocument *document)
{
    if (!req_read_string(reader, document->brief, sizeof document->brief)) {
        return false;
    }
    if (!req_text_ok(document->brief, CP_REQ_BRIEF_CAP, false, true)) {
        return req_fail(reader, CP_REQ_LOAD_INVALID_VALUE);
    }
    document->has_brief = true;
    return true;
}

static bool req_document_field(ReqReader *reader, size_t index,
                               CpRequirementsDocument *document)
{
    if (index == 0U) {
        return req_parse_schema(reader);
    }
    if (index == 1U) {
        return req_parse_brief(reader, document);
    }
    if (index == 2U) {
        return req_parse_requirements_array(reader, &document->requirements);
    }
    return req_parse_resolutions_array(reader, document);
}

static bool req_parse_document_body(ReqReader *reader,
                                    CpRequirementsDocument *document)
{
    static const char *const names[] = {
        "schema", "brief", "requirements", "resolutions"
    };
    unsigned long long seen = 0ULL;
    bool ended = false;
    for (size_t step = 0U; step < REQ_OBJECT_LOOP_CAP; ++step) {
        bool end = false;
        if (!req_object_step(reader, &end)) {
            return false;
        }
        if (end) {
            ended = true;
            break;
        }
        size_t index = 0U;
        if (!req_find_key(reader->key, names, 4U, &index)) {
            return req_fail(reader, CP_REQ_LOAD_UNKNOWN_FIELD);
        }
        if (!req_mark_key(reader, &seen, index)) {
            return false;
        }
        if (!req_document_field(reader, index, document)) {
            return false;
        }
    }
    if (!ended) {
        return req_fail(reader, CP_REQ_LOAD_LIMIT_EXCEEDED);
    }
    if ((seen & 1ULL) == 0ULL) {
        document->omitted |= (unsigned)CP_OMIT_SCHEMA;
    }
    if ((seen & 4ULL) == 0ULL) {
        document->omitted |= (unsigned)CP_OMIT_REQUIREMENTS;
    }
    return true;
}

/* Classify a report by all its diagnostics, also those that the list does not
 * store. One invalid value makes the document invalid. Otherwise the document
 * only lacks information. Ambiguous load modes alone are acceptable until they
 * exceed the diagnostic capacity. */
static CpRequirementsLoadStatus req_report_status(
    const CpRequirementReport *report)
{
    if (report->has_invalid) {
        return CP_REQ_LOAD_INVALID_REQUIREMENT;
    }
    if (report->has_missing) {
        return CP_REQ_LOAD_MISSING_INFORMATION;
    }
    return report->truncated ? CP_REQ_LOAD_LIMIT_EXCEEDED : CP_REQ_LOAD_OK;
}

static bool req_validate_document(ReqReader *reader,
                                  const CpRequirementsDocument *document,
                                  CpRequirementReport *report)
{
    (void)cp_requirement_set_validate(&document->requirements, report);
    cp_requirements_document_omissions(document->omitted, report);
    if (req_report_status(report) != CP_REQ_LOAD_OK) {
        /* A trace is not compared with rejected requirements. */
        cp_resolution_traces_omissions(document->resolutions,
                                       document->resolution_count, report);
        return req_fail(reader, req_report_status(report));
    }
    if (!cp_resolution_traces_validate(&document->requirements,
                                       document->resolutions,
                                       document->resolution_count, report)) {
        return req_fail(reader, report->has_invalid
                                    ? CP_REQ_LOAD_INVALID_RESOLUTION
                                    : CP_REQ_LOAD_MISSING_INFORMATION);
    }
    return true;
}

static CpRequirementsLoadStatus req_run(const char *text, size_t len,
                                        CpRequirementsDocument *document,
                                        CpRequirementReport *report)
{
    ReqReader reader;
    req_zero(&reader, sizeof reader);
    CpJsonScanLimits limits;
    limits.max_depth = CP_REQ_JSON_MAX_DEPTH;
    limits.max_tokens = CP_REQ_JSON_MAX_TOKENS;
    limits.max_bytes = CP_REQ_JSON_MAX_BYTES;
    CpJsonScanStatus scanned = cp_json_scan_init(&reader.scanner, text, len,
                                                 &limits);
    if (scanned != CP_JSON_SCAN_OK) {
        return req_map_scan(scanned);
    }
    reader.status = CP_REQ_LOAD_OK;
    if (!req_expect_begin(&reader, CP_JSON_TOKEN_OBJECT_BEGIN)
        || !req_parse_document_body(&reader, document)
        || !req_finish(&reader)
        || !req_validate_document(&reader, document, report)) {
        return reader.status;
    }
    return CP_REQ_LOAD_OK;
}

void cp_requirements_document_init(CpRequirementsDocument *document)
{
    if (document == NULL) {
        return;
    }
    req_zero(document, sizeof *document);
}

CpRequirementsLoadStatus cp_requirements_load(const char *text, size_t len,
                                              CpRequirementsDocument *document)
{
    CpRequirementReport report;
    return cp_requirements_load_report(text, len, document, &report);
}

CpRequirementsLoadStatus cp_requirements_load_report(
    const char *text, size_t len, CpRequirementsDocument *document,
    CpRequirementReport *report)
{
    cp_requirement_report_init(report);
    if (document == NULL) {
        return CP_REQ_LOAD_INVALID_ARGUMENT;
    }
    cp_requirements_document_init(document);
    if (text == NULL || report == NULL) {
        return CP_REQ_LOAD_INVALID_ARGUMENT;
    }
    if (len > (size_t)CP_REQ_JSON_MAX_BYTES) {
        return CP_REQ_LOAD_LIMIT_EXCEEDED;
    }
    CpRequirementsLoadStatus status = req_run(text, len, document, report);
    if (status != CP_REQ_LOAD_OK) {
        cp_requirements_document_init(document);
    }
    return status;
}

const char *cp_requirements_load_status_name(CpRequirementsLoadStatus status)
{
    switch (status) {
    case CP_REQ_LOAD_OK: return "ok";
    case CP_REQ_LOAD_INVALID_ARGUMENT: return "invalid_argument";
    case CP_REQ_LOAD_SYNTAX: return "syntax";
    case CP_REQ_LOAD_ENCODING: return "encoding";
    case CP_REQ_LOAD_LIMIT_EXCEEDED: return "limit_exceeded";
    case CP_REQ_LOAD_DUPLICATE_KEY: return "duplicate_key";
    case CP_REQ_LOAD_UNKNOWN_FIELD: return "unknown_field";
    case CP_REQ_LOAD_INVALID_SCHEMA: return "invalid_schema";
    case CP_REQ_LOAD_INVALID_VALUE: return "invalid_value";
    case CP_REQ_LOAD_NUMBER_PRECISION: return "number_precision";
    case CP_REQ_LOAD_NUMBER_OVERFLOW: return "number_overflow";
    case CP_REQ_LOAD_INVALID_REQUIREMENT: return "invalid_requirement";
    case CP_REQ_LOAD_INVALID_RESOLUTION: return "invalid_resolution";
    case CP_REQ_LOAD_MISSING_INFORMATION: return "missing_information";
    default: return "unknown";
    }
}
