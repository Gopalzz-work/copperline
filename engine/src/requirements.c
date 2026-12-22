#include "requirements.h"
#include "requirements_internal.h"

typedef enum {
    REQ_TEXT_REQUIRED = 0,
    REQ_TEXT_OPTIONAL = 1,
    REQ_TEXT_TOKEN = 2,
    REQ_TEXT_ID = 3
} ReqTextRule;

typedef struct {
    CpRequirementReport *report;
    size_t index;
    const char *id;
} ReqCtx;

static void req_copy_text(char *dst, size_t cap, const char *src)
{
    if (dst == NULL || cap == 0U) {
        return;
    }
    size_t i = 0U;
    while (i + 1U < cap && src != NULL && src[i] != '\0') {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static bool text_equal(const char *left, const char *right, size_t cap)
{
    if (left == NULL || right == NULL) {
        return false;
    }
    for (size_t i = 0U; i < cap; ++i) {
        if (left[i] != right[i]) {
            return false;
        }
        if (left[i] == '\0') {
            return true;
        }
    }
    return false;
}

static bool bounded_length(const char *text, size_t cap, size_t *length)
{
    if (text == NULL || length == NULL) {
        return false;
    }
    for (size_t i = 0U; i < cap; ++i) {
        if (text[i] == '\0') {
            *length = i;
            return true;
        }
    }
    return false;
}

static bool bytes_equal(const char *left, const char *right, size_t length)
{
    if (left == NULL || right == NULL) {
        return false;
    }
    for (size_t i = 0U; i < length; ++i) {
        if (left[i] != right[i]) {
            return false;
        }
    }
    return true;
}

bool cp_requirement_source_matches_condition(const char *reference,
                                             const char *condition_name)
{
    size_t reference_length = 0U;
    size_t name_length = 0U;
    if (!bounded_length(reference, CP_REQ_SOURCE_CAP, &reference_length)
        || !bounded_length(condition_name, CP_REQ_CONDITION_CAP, &name_length)
        || name_length == 0U) {
        return false;
    }
    if (reference_length == name_length) {
        return bytes_equal(reference, condition_name, name_length);
    }
    if (reference_length <= name_length) {
        return false;
    }
    size_t suffix_start = reference_length - name_length;
    if (reference[suffix_start - 1U] != '#') {
        return false;
    }
    return bytes_equal(reference + suffix_start, condition_name, name_length);
}

size_t cp_requirement_source_match_count(const CpRequirement *requirement,
                                         const char *condition_name)
{
    if (requirement == NULL || condition_name == NULL) {
        return 0U;
    }
    size_t limit = requirement->source_count < CP_REQ_MAX_SOURCES
        ? requirement->source_count : CP_REQ_MAX_SOURCES;
    size_t count = 0U;
    for (size_t i = 0U; i < limit; ++i) {
        if (cp_requirement_source_matches_condition(
                requirement->sources[i].reference, condition_name)) {
            count++;
        }
    }
    return count;
}

void cp_requirement_init(CpRequirement *requirement)
{
    if (requirement == NULL) {
        return;
    }
    unsigned char *bytes = (unsigned char *)requirement;
    for (size_t i = 0U; i < sizeof *requirement; ++i) {
        bytes[i] = 0U;
    }
}

void cp_requirement_set_init(CpRequirementSet *set)
{
    if (set == NULL) {
        return;
    }
    unsigned char *bytes = (unsigned char *)set;
    for (size_t i = 0U; i < sizeof *set; ++i) {
        bytes[i] = 0U;
    }
}

void cp_requirement_report_init(CpRequirementReport *report)
{
    if (report == NULL) {
        return;
    }
    unsigned char *bytes = (unsigned char *)report;
    for (size_t i = 0U; i < sizeof *report; ++i) {
        bytes[i] = 0U;
    }
    report->ok = true;
}

void cp_requirement_report_add(CpRequirementReport *report,
                               CpRequirementIssue issue, size_t index, // NOLINT(bugprone-easily-swappable-parameters)
                               const char *requirement_id,
                               const char *detail)
{
    if (report == NULL) {
        return;
    }
    if (!cp_requirement_issue_is_missing(issue)) {
        report->has_invalid = true;
    } else if (issue != CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE) {
        report->has_missing = true;
    }
    if (report->count >= CP_REQ_MAX_DIAGNOSTICS) {
        report->truncated = true;
        report->ok = false;
        return;
    }
    CpRequirementDiagnostic *item = &report->items[report->count];
    item->issue = issue;
    item->requirement_index = index;
    req_copy_text(item->requirement_id, sizeof item->requirement_id, requirement_id);
    req_copy_text(item->detail, sizeof item->detail, detail);
    report->count++;
    report->ok = false;
}

static void ctx_diagnostic(const ReqCtx *ctx, CpRequirementIssue issue,
                           const char *detail)
{
    if (ctx == NULL || ctx->report == NULL) {
        return;
    }
    cp_requirement_report_add(ctx->report, issue, ctx->index, ctx->id,
                              detail);
}

static const CpOmissionRule limit_rules[] = {
    {CP_OMIT_UNIT, CP_REQ_ISSUE_MISSING_UNIT, "limits.unit"},
    {CP_OMIT_MIN_VALUE, CP_REQ_ISSUE_MISSING_VALUE, "limits.min.value"},
    {CP_OMIT_MIN_UNIT, CP_REQ_ISSUE_MISSING_UNIT, "limits.min.unit"},
    {CP_OMIT_MAX_VALUE, CP_REQ_ISSUE_MISSING_VALUE, "limits.max.value"},
    {CP_OMIT_MAX_UNIT, CP_REQ_ISSUE_MISSING_UNIT, "limits.max.unit"}
};

static const CpOmissionTable limit_omissions = {
    limit_rules, sizeof limit_rules / sizeof limit_rules[0], "limits.omitted"
};

static const CpOmissionRule condition_rules[] = {
    {CP_OMIT_KIND, CP_REQ_ISSUE_MISSING_CONDITION_KIND, "condition.kind"},
    {CP_OMIT_MODE, CP_REQ_ISSUE_MISSING_LOAD_MODE, "condition.mode"},
    {CP_OMIT_VALUE, CP_REQ_ISSUE_MISSING_BOUND, "condition.value"},
    {CP_OMIT_MIN, CP_REQ_ISSUE_MISSING_BOUND, "condition.min"},
    {CP_OMIT_MAX, CP_REQ_ISSUE_MISSING_BOUND, "condition.max"},
    {CP_OMIT_UNIT, CP_REQ_ISSUE_MISSING_UNIT, "condition.unit"},
    {CP_OMIT_MIN_VALUE, CP_REQ_ISSUE_MISSING_VALUE, "condition.min.value"},
    {CP_OMIT_MIN_UNIT, CP_REQ_ISSUE_MISSING_UNIT, "condition.min.unit"},
    {CP_OMIT_MAX_VALUE, CP_REQ_ISSUE_MISSING_VALUE, "condition.max.value"},
    {CP_OMIT_MAX_UNIT, CP_REQ_ISSUE_MISSING_UNIT, "condition.max.unit"},
    {CP_OMIT_VALUE_VALUE, CP_REQ_ISSUE_MISSING_VALUE,
     "condition.value.value"},
    {CP_OMIT_VALUE_UNIT, CP_REQ_ISSUE_MISSING_UNIT, "condition.value.unit"}
};

static const CpOmissionTable condition_omissions = {
    condition_rules, sizeof condition_rules / sizeof condition_rules[0],
    "condition.omitted"
};

static const CpOmissionRule case_rules[] = {
    {CP_OMIT_POINT, CP_REQ_ISSUE_MISSING_OPERATING_POINT, "case.point"}
};

static const CpOmissionTable case_omissions = {
    case_rules, sizeof case_rules / sizeof case_rules[0], "case.omitted"
};

static const CpOmissionRule verification_rules[] = {
    {CP_OMIT_KIND, CP_REQ_ISSUE_MISSING_VERIFICATION_KIND,
     "verification.kind"}
};

static const CpOmissionTable verification_omissions = {
    verification_rules,
    sizeof verification_rules / sizeof verification_rules[0],
    "verification.omitted"
};

static const CpOmissionRule trace_rules[] = {
    {CP_OMIT_ID, CP_REQ_ISSUE_MISSING_ID, "resolution.requirement_id"},
    {CP_OMIT_SOURCE_REFERENCE, CP_REQ_ISSUE_MISSING_SOURCE_REFERENCE,
     "resolution.source_reference"},
    {CP_OMIT_SOURCE_EXCERPT, CP_REQ_ISSUE_MISSING_SOURCE_EXCERPT,
     "resolution.source_excerpt"},
    {CP_OMIT_SUBJECT, CP_REQ_ISSUE_MISSING_SUBJECT, "resolution.subject"},
    {CP_OMIT_POINT, CP_REQ_ISSUE_MISSING_OPERATING_POINT,
     "resolution.point"},
    {CP_OMIT_CONDITION_NAME, CP_REQ_ISSUE_MISSING_CONDITION_NAME,
     "resolution.condition_name"},
    {CP_OMIT_VALUE, CP_REQ_ISSUE_MISSING_BOUND, "resolution.bounds"},
    {CP_OMIT_MIN, CP_REQ_ISSUE_MISSING_BOUND, "resolution.min"},
    {CP_OMIT_MAX, CP_REQ_ISSUE_MISSING_BOUND, "resolution.max"},
    {CP_OMIT_UNIT, CP_REQ_ISSUE_MISSING_UNIT, "resolution.unit"},
    {CP_OMIT_MIN_VALUE, CP_REQ_ISSUE_MISSING_VALUE, "resolution.min.value"},
    {CP_OMIT_MIN_UNIT, CP_REQ_ISSUE_MISSING_UNIT, "resolution.min.unit"},
    {CP_OMIT_MAX_VALUE, CP_REQ_ISSUE_MISSING_VALUE, "resolution.max.value"},
    {CP_OMIT_MAX_UNIT, CP_REQ_ISSUE_MISSING_UNIT, "resolution.max.unit"},
    {CP_OMIT_MODE, CP_REQ_ISSUE_MISSING_LOAD_MODE,
     "resolution.resolved_mode"},
    {CP_OMIT_RESOLUTION_SOURCE, CP_REQ_ISSUE_MISSING_RESOLUTION_SOURCE,
     "resolution.resolution_source"}
};

static const CpOmissionTable trace_omissions = {
    trace_rules, sizeof trace_rules / sizeof trace_rules[0],
    "resolution.omitted"
};

static const CpOmissionRule document_rules[] = {
    {CP_OMIT_SCHEMA, CP_REQ_ISSUE_MISSING_SCHEMA, "document.schema"},
    {CP_OMIT_REQUIREMENTS, CP_REQ_ISSUE_MISSING_REQUIREMENTS,
     "document.requirements"}
};

static const CpOmissionTable document_omissions = {
    document_rules, sizeof document_rules / sizeof document_rules[0],
    "document.omitted"
};

/* The bits that explain an unset unit, and those that explain a reversed
 * range. An omitted enclosing unit can explain each endpoint. A unit bit does
 * not explain a reversed range, because the values are stated. */
static const unsigned limit_min_unit_bits =
    (unsigned)CP_OMIT_UNIT | (unsigned)CP_OMIT_MIN_UNIT;
static const unsigned limit_max_unit_bits =
    (unsigned)CP_OMIT_UNIT | (unsigned)CP_OMIT_MAX_UNIT;
static const unsigned limit_range_bits =
    (unsigned)CP_OMIT_MIN_VALUE | (unsigned)CP_OMIT_MAX_VALUE;
static const unsigned condition_min_unit_bits =
    (unsigned)CP_OMIT_UNIT | (unsigned)CP_OMIT_VALUE
    | (unsigned)CP_OMIT_VALUE_UNIT | (unsigned)CP_OMIT_MIN
    | (unsigned)CP_OMIT_MIN_UNIT;
static const unsigned condition_max_unit_bits =
    (unsigned)CP_OMIT_UNIT | (unsigned)CP_OMIT_VALUE
    | (unsigned)CP_OMIT_VALUE_UNIT | (unsigned)CP_OMIT_MAX
    | (unsigned)CP_OMIT_MAX_UNIT;
static const unsigned condition_range_bits =
    (unsigned)CP_OMIT_VALUE | (unsigned)CP_OMIT_VALUE_VALUE
    | (unsigned)CP_OMIT_MIN | (unsigned)CP_OMIT_MIN_VALUE
    | (unsigned)CP_OMIT_MAX | (unsigned)CP_OMIT_MAX_VALUE;

/* Report each set bit. A bit without a rule does not apply to the structure
 * and is invalid. */
static void ctx_omissions(const ReqCtx *ctx, unsigned omitted,
                          const CpOmissionTable *table)
{
    unsigned other = omitted;
    for (size_t i = 0U; i < table->count; ++i) {
        const CpOmissionRule *rule = &table->rules[i];
        if ((omitted & (unsigned)rule->omission) != 0U) {
            ctx_diagnostic(ctx, rule->issue, rule->detail);
            other &= ~(unsigned)rule->omission;
        }
    }
    if (other != 0U) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_INVALID_OMISSION,
                       table->mask_detail);
    }
}

void cp_requirements_document_omissions(unsigned omitted,
                                        CpRequirementReport *report)
{
    ReqCtx ctx = {report, 0U, ""};
    ctx_omissions(&ctx, omitted, &document_omissions);
}

void cp_resolution_traces_omissions(const CpResolutionTrace *traces,
                                    size_t trace_count,
                                    CpRequirementReport *report)
{
    if (traces == NULL) {
        return;
    }
    for (size_t i = 0U; i < trace_count && i < CP_REQ_MAX_RESOLUTIONS; ++i) {
        ReqCtx ctx = {report, i, traces[i].requirement_id};
        ctx_omissions(&ctx, traces[i].omitted, &trace_omissions);
    }
}

static bool id_character(unsigned char c)
{
    bool letter = (bool)((c >= (unsigned char)'A' && c <= (unsigned char)'Z')
                         || (c >= (unsigned char)'a' && c <= (unsigned char)'z'));
    bool digit = (bool)(c >= (unsigned char)'0' && c <= (unsigned char)'9');
    return (bool)(letter || digit || c == (unsigned char)'.'
                  || c == (unsigned char)'_' || c == (unsigned char)'-');
}

static bool field_ok(const char *text, size_t cap, ReqTextRule rule) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (text == NULL) {
        return false;
    }
    for (size_t i = 0U; i < cap; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c == 0U) {
            return (bool)(rule == REQ_TEXT_OPTIONAL || i > 0U);
        }
        if (c < 32U || c > 126U) {
            return false;
        }
        if (rule == REQ_TEXT_TOKEN && c == (unsigned char)' ') {
            return false;
        }
        if (rule == REQ_TEXT_ID && !id_character(c)) {
            return false;
        }
    }
    return false;
}

static void validate_id(const ReqCtx *ctx, const CpRequirement *requirement)
{
    if (requirement->id[0] == '\0') {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_MISSING_ID, "id");
    } else if (!field_ok(requirement->id, CP_REQ_ID_CAP, REQ_TEXT_ID)) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_INVALID_ID, "id");
    }
}

static void validate_source(const ReqCtx *ctx, const CpRequirement *requirement,
                            size_t index)
{
    const CpSourceClause *source = &requirement->sources[index];
    bool reference_ok = field_ok(source->reference, CP_REQ_SOURCE_CAP,
                                 REQ_TEXT_TOKEN);
    if (source->reference[0] == '\0') {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_MISSING_SOURCE_REFERENCE,
                       "source.reference");
    } else if (!reference_ok) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_INVALID_SOURCE, "source.reference");
    }
    if (!field_ok(source->excerpt, CP_REQ_EXCERPT_CAP, REQ_TEXT_OPTIONAL)) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_INVALID_SOURCE, "source.excerpt");
    }
    if (!reference_ok) {
        return;
    }
    for (size_t j = 0U; j < index; ++j) {
        if (text_equal(source->reference, requirement->sources[j].reference,
                       CP_REQ_SOURCE_CAP)) {
            ctx_diagnostic(ctx, CP_REQ_ISSUE_DUPLICATE_SOURCE,
                           "source.reference");
            return;
        }
    }
}

static void validate_sources(const ReqCtx *ctx, const CpRequirement *requirement)
{
    if (requirement->source_count == 0U) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_MISSING_SOURCE, "sources");
        return;
    }
    if (requirement->source_count > CP_REQ_MAX_SOURCES) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_TOO_MANY_ITEMS, "source_count");
    }
    size_t limit = requirement->source_count < CP_REQ_MAX_SOURCES
        ? requirement->source_count : CP_REQ_MAX_SOURCES;
    for (size_t i = 0U; i < limit; ++i) {
        validate_source(ctx, requirement, i);
    }
}

static void validate_subject(const ReqCtx *ctx, const CpRequirement *requirement)
{
    if (requirement->subject[0] == '\0') {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_MISSING_SUBJECT, "subject");
    } else if (!field_ok(requirement->subject, CP_REQ_SUBJECT_CAP,
                         REQ_TEXT_REQUIRED)) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_INVALID_SUBJECT, "subject");
    }
}

/* An unset unit has no diagnostic here when an omission bit explains it. */
static bool validate_quantity(const ReqCtx *ctx, const char *label,
                              const CpQuantity *quantity, bool explained,
                              CpDimension expected,
                              CpDimension *dim_out, int64_t *value_out)
{
    CpDimension dimension = CP_DIM_NONE;
    int64_t value = 0;
    if (quantity == NULL || dim_out == NULL || value_out == NULL) {
        return false;
    }
    *dim_out = CP_DIM_NONE;
    *value_out = 0;
    if (quantity->unit == CP_UNIT_NONE) {
        if (!explained) {
            ctx_diagnostic(ctx, CP_REQ_ISSUE_MISSING_UNIT, label);
        }
        return false;
    }
    if (!cp_unit_dimension(quantity->unit, &dimension)) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_UNKNOWN_UNIT, label);
        return false;
    }
    if (!cp_quantity_canonical(quantity, &value)) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_VALUE_OVERFLOW, label);
        return false;
    }
    if (expected != CP_DIM_NONE && dimension != expected) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_INCOMPATIBLE_UNIT, label);
        return false;
    }
    *dim_out = dimension;
    *value_out = value;
    return true;
}

static void validate_limits(const ReqCtx *ctx, const CpRequirement *requirement,
                            bool measurement_ok, CpDimension measurement_dim)
{
    CpDimension min_dim = CP_DIM_NONE;
    CpDimension max_dim = CP_DIM_NONE;
    int64_t min_value = 0;
    int64_t max_value = 0;
    CpDimension expected = measurement_ok ? measurement_dim : CP_DIM_NONE;
    unsigned omitted = requirement->limits.omitted;
    ctx_omissions(ctx, omitted, &limit_omissions);
    if (!requirement->limits.has_min && !requirement->limits.has_max) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_MISSING_LIMIT, "limits");
        return;
    }
    bool min_ok = false;
    bool max_ok = false;
    if (requirement->limits.has_min) {
        min_ok = validate_quantity(ctx, "limits.min", &requirement->limits.min,
                                   (bool)((omitted & limit_min_unit_bits)
                                          != 0U),
                                   expected, &min_dim, &min_value);
    }
    if (requirement->limits.has_max) {
        max_ok = validate_quantity(ctx, "limits.max", &requirement->limits.max,
                                   (bool)((omitted & limit_max_unit_bits)
                                          != 0U),
                                   expected, &max_dim, &max_value);
    }
    if (!min_ok || !max_ok) {
        return;
    }
    if (min_dim != max_dim) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_INCOMPATIBLE_UNIT, "limits.range");
    } else if ((omitted & limit_range_bits) == 0U && min_value > max_value) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_CONTRADICTORY_RANGE, "limits.range");
    }
}

static void validate_condition_quantity(const ReqCtx *ctx,
                                        const CpCondition *condition)
{
    CpDimension min_dim = CP_DIM_NONE;
    CpDimension max_dim = CP_DIM_NONE;
    int64_t min_value = 0;
    int64_t max_value = 0;
    unsigned omitted = condition->omitted;
    bool min_ok = validate_quantity(ctx, "condition.min", &condition->min,
                                    (bool)((omitted & condition_min_unit_bits)
                                           != 0U),
                                    CP_DIM_NONE, &min_dim, &min_value);
    bool max_ok = validate_quantity(ctx, "condition.max", &condition->max,
                                    (bool)((omitted & condition_max_unit_bits)
                                           != 0U),
                                    CP_DIM_NONE, &max_dim, &max_value);
    if (!min_ok || !max_ok) {
        return;
    }
    if (min_dim != max_dim) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_INCOMPATIBLE_UNIT, "condition.range");
    } else if ((omitted & condition_range_bits) == 0U
               && min_value > max_value) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_CONTRADICTORY_RANGE, "condition.range");
    }
}

static void validate_condition_mode(const ReqCtx *ctx,
                                    const CpCondition *condition)
{
    int mode = (int)condition->load_mode;
    if (mode != (int)CP_LOAD_MODE_UNSPECIFIED
        && mode != (int)CP_LOAD_MODE_CONTINUOUS
        && mode != (int)CP_LOAD_MODE_PEAK) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_INVALID_CONDITION,
                       "condition.load_mode");
    }
}

static void validate_condition_name(const ReqCtx *ctx,
                                    const CpOperatingCase *operating_case,
                                    size_t condition_index)
{
    const CpCondition *condition = &operating_case->conditions[condition_index];
    if (condition->name[0] == '\0') {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_MISSING_CONDITION_NAME,
                       "condition.name");
        return;
    }
    if (!field_ok(condition->name, CP_REQ_CONDITION_CAP, REQ_TEXT_TOKEN)) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_INVALID_CONDITION, "condition.name");
        return;
    }
    for (size_t j = 0U; j < condition_index; ++j) {
        if (text_equal(condition->name, operating_case->conditions[j].name,
                       CP_REQ_CONDITION_CAP)) {
            ctx_diagnostic(ctx, CP_REQ_ISSUE_DUPLICATE_CONDITION,
                           "condition.name");
            return;
        }
    }
}

static bool condition_is_load_quantity(const CpCondition *condition)
{
    if ((int)condition->kind != (int)CP_CONDITION_QUANTITY
        || !text_equal(condition->name, "load", CP_REQ_CONDITION_CAP)) {
        return false;
    }
    CpDimension dimension = CP_DIM_NONE;
    if (cp_unit_dimension(condition->min.unit, &dimension)
        && dimension == CP_DIM_CURRENT) {
        return true;
    }
    if (cp_unit_dimension(condition->max.unit, &dimension)
        && dimension == CP_DIM_CURRENT) {
        return true;
    }
    return false;
}

static bool mode_is_resolved(CpLoadMode mode)
{
    return (bool)(mode == CP_LOAD_MODE_CONTINUOUS
                  || mode == CP_LOAD_MODE_PEAK);
}

size_t cp_requirement_case_mode_count(const CpOperatingCase *operating_case)
{
    if (operating_case == NULL) {
        return 0U;
    }
    size_t count = 0U;
    size_t limit = operating_case->condition_count < CP_REQ_MAX_CONDITIONS
        ? operating_case->condition_count : CP_REQ_MAX_CONDITIONS;
    for (size_t i = 0U; i < limit; ++i) {
        if ((int)operating_case->conditions[i].kind
            == (int)CP_CONDITION_LOAD_MODE) {
            count++;
        }
    }
    return count;
}

static bool condition_omits_mode(const CpCondition *condition)
{
    return (bool)((int)condition->kind == (int)CP_CONDITION_LOAD_MODE
                  && (condition->omitted & (unsigned)CP_OMIT_MODE) != 0U);
}

bool cp_requirement_case_is_load_ambiguous(const CpOperatingCase *operating_case)
{
    if (operating_case == NULL
        || cp_requirement_case_mode_count(operating_case) > 1U) {
        return false;
    }
    bool has_load = false;
    bool resolved = false;
    bool unspecified = false;
    size_t limit = operating_case->condition_count < CP_REQ_MAX_CONDITIONS
        ? operating_case->condition_count : CP_REQ_MAX_CONDITIONS;
    for (size_t i = 0U; i < limit; ++i) {
        const CpCondition *condition = &operating_case->conditions[i];
        if (condition_omits_mode(condition)) {
            unspecified = true;
        } else if ((int)condition->kind == (int)CP_CONDITION_LOAD_MODE) {
            unspecified = (bool)(unspecified
                || condition->load_mode == CP_LOAD_MODE_UNSPECIFIED);
            resolved = (bool)(resolved || mode_is_resolved(condition->load_mode));
        } else if (condition_is_load_quantity(condition)) {
            has_load = true;
        }
    }
    return (bool)(unspecified || (has_load && !resolved));
}

bool cp_requirement_case_is_stated(const CpRequirement *requirement,
                                   size_t case_index,
                                   CpRequirementReport *report)
{
    if (requirement == NULL || case_index >= CP_REQ_MAX_CASES) {
        return false;
    }
    const CpOperatingCase *operating_case = &requirement->cases[case_index];
    ReqCtx ctx = {report, 0U, requirement->id};
    bool stated = (bool)(operating_case->omitted == 0U);
    ctx_omissions(&ctx, operating_case->omitted, &case_omissions);
    size_t limit = operating_case->condition_count < CP_REQ_MAX_CONDITIONS
        ? operating_case->condition_count : CP_REQ_MAX_CONDITIONS;
    for (size_t i = 0U; i < limit; ++i) {
        const CpCondition *condition = &operating_case->conditions[i];
        unsigned omitted = condition->omitted;
        if (condition_omits_mode(condition)) {
            omitted &= ~(unsigned)CP_OMIT_MODE;
        }
        stated = (bool)(stated && omitted == 0U);
        ctx_omissions(&ctx, omitted, &condition_omissions);
    }
    return stated;
}

static void validate_condition(const ReqCtx *ctx,
                               const CpOperatingCase *operating_case,
                               size_t condition_index)
{
    const CpCondition *condition = &operating_case->conditions[condition_index];
    validate_condition_name(ctx, operating_case, condition_index);
    ctx_omissions(ctx, condition->omitted, &condition_omissions);
    if ((int)condition->kind == (int)CP_CONDITION_QUANTITY) {
        validate_condition_quantity(ctx, condition);
    } else if ((int)condition->kind == (int)CP_CONDITION_LOAD_MODE) {
        validate_condition_mode(ctx, condition);
    } else {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_INVALID_CONDITION, "condition.kind");
    }
}

static void validate_case_point(const ReqCtx *ctx,
                                const CpRequirement *requirement,
                                size_t case_index)
{
    unsigned omitted = requirement->cases[case_index].omitted;
    ctx_omissions(ctx, omitted, &case_omissions);
    if ((omitted & (unsigned)CP_OMIT_POINT) != 0U) {
        return;
    }
    int point = (int)requirement->cases[case_index].point;
    if (point < 0 || point >= (int)CP_OPERATING_COUNT) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_INVALID_OPERATING_POINT, "case.point");
        return;
    }
    for (size_t j = 0U; j < case_index; ++j) {
        if ((requirement->cases[j].omitted & (unsigned)CP_OMIT_POINT) == 0U
            && (int)requirement->cases[j].point == point) {
            ctx_diagnostic(ctx, CP_REQ_ISSUE_DUPLICATE_CASE, "case.point");
            return;
        }
    }
}

/* An omitted mode is already reported as missing. */
static bool case_omits_mode(const CpOperatingCase *operating_case,
                            size_t limit)
{
    for (size_t i = 0U; i < limit; ++i) {
        if (condition_omits_mode(&operating_case->conditions[i])) {
            return true;
        }
    }
    return false;
}

static void validate_case(const ReqCtx *ctx, const CpRequirement *requirement,
                          size_t case_index)
{
    const CpOperatingCase *operating_case = &requirement->cases[case_index];
    validate_case_point(ctx, requirement, case_index);
    if (operating_case->condition_count == 0U) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_MISSING_CONDITION, "conditions");
    }
    if (operating_case->condition_count > CP_REQ_MAX_CONDITIONS) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_TOO_MANY_ITEMS, "condition_count");
    }
    if (cp_requirement_case_mode_count(operating_case) > 1U) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_MULTIPLE_LOAD_MODE,
                       "condition.load_mode");
    }
    size_t limit = operating_case->condition_count < CP_REQ_MAX_CONDITIONS
        ? operating_case->condition_count : CP_REQ_MAX_CONDITIONS;
    for (size_t i = 0U; i < limit; ++i) {
        validate_condition(ctx, operating_case, i);
    }
    if (cp_requirement_case_is_load_ambiguous(operating_case)
        && !case_omits_mode(operating_case, limit)) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE, "load_mode");
    }
}

static void validate_cases(const ReqCtx *ctx, const CpRequirement *requirement)
{
    if (requirement->case_count == 0U) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_MISSING_CASE, "cases");
        return;
    }
    if (requirement->case_count > CP_REQ_MAX_CASES) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_TOO_MANY_ITEMS, "case_count");
    }
    size_t limit = requirement->case_count < CP_REQ_MAX_CASES
        ? requirement->case_count : CP_REQ_MAX_CASES;
    for (size_t i = 0U; i < limit; ++i) {
        validate_case(ctx, requirement, i);
    }
}

static bool case_has_condition_name(const CpOperatingCase *operating_case,
                                    size_t limit, const char *name)
{
    for (size_t k = 0U; k < limit; ++k) {
        if (text_equal(operating_case->conditions[k].name, name,
                       CP_REQ_CONDITION_CAP)) {
            return true;
        }
    }
    return false;
}

static bool condition_name_seen_earlier(const CpRequirement *requirement,
                                        size_t case_index,
                                        size_t condition_index,
                                        const char *name)
{
    for (size_t c = 0U; c <= case_index && c < CP_REQ_MAX_CASES; ++c) {
        const CpOperatingCase *operating_case = &requirement->cases[c];
        size_t limit = operating_case->condition_count < CP_REQ_MAX_CONDITIONS
            ? operating_case->condition_count : CP_REQ_MAX_CONDITIONS;
        if (c == case_index && condition_index < limit) {
            limit = condition_index;
        }
        if (case_has_condition_name(operating_case, limit, name)) {
            return true;
        }
    }
    return false;
}

static void validate_case_source_binding(const ReqCtx *ctx,
                                         const CpRequirement *requirement,
                                         size_t case_index)
{
    const CpOperatingCase *operating_case = &requirement->cases[case_index];
    size_t condition_limit = operating_case->condition_count
            < CP_REQ_MAX_CONDITIONS
        ? operating_case->condition_count : CP_REQ_MAX_CONDITIONS;
    for (size_t k = 0U; k < condition_limit; ++k) {
        const char *name = operating_case->conditions[k].name;
        if (!field_ok(name, CP_REQ_CONDITION_CAP, REQ_TEXT_TOKEN)
            || condition_name_seen_earlier(requirement, case_index, k,
                                           name)) {
            continue;
        }
        if (cp_requirement_source_match_count(requirement, name) > 1U) {
            ctx_diagnostic(ctx, CP_REQ_ISSUE_AMBIGUOUS_SOURCE,
                           "condition.name");
        }
    }
}

static void validate_source_bindings(const ReqCtx *ctx,
                                     const CpRequirement *requirement)
{
    size_t source_count = requirement->source_count < CP_REQ_MAX_SOURCES
        ? requirement->source_count : CP_REQ_MAX_SOURCES;
    if (source_count < 2U) {
        return;
    }
    size_t case_limit = requirement->case_count < CP_REQ_MAX_CASES
        ? requirement->case_count : CP_REQ_MAX_CASES;
    for (size_t c = 0U; c < case_limit; ++c) {
        validate_case_source_binding(ctx, requirement, c);
    }
}

static void validate_verification_name(const ReqCtx *ctx,
                                       const CpRequirement *requirement,
                                       size_t index)
{
    const CpVerificationMethod *method = &requirement->verifications[index];
    if (method->name[0] == '\0') {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_MISSING_VERIFICATION_NAME,
                       "verification.name");
        return;
    }
    if (!field_ok(method->name, CP_REQ_METHOD_CAP, REQ_TEXT_TOKEN)) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_INVALID_VERIFICATION,
                       "verification.name");
        return;
    }
    for (size_t j = 0U; j < index; ++j) {
        if (text_equal(method->name, requirement->verifications[j].name,
                       CP_REQ_METHOD_CAP)) {
            ctx_diagnostic(ctx, CP_REQ_ISSUE_DUPLICATE_VERIFICATION,
                           "verification.name");
            return;
        }
    }
}

static void validate_verification(const ReqCtx *ctx,
                                  const CpRequirement *requirement,
                                  size_t index, unsigned valid_stage_bits) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpVerificationMethod *method = &requirement->verifications[index];
    validate_verification_name(ctx, requirement, index);
    int kind = (int)method->kind;
    ctx_omissions(ctx, method->omitted, &verification_omissions);
    if ((method->omitted & (unsigned)CP_OMIT_KIND) == 0U
        && (kind < 0 || kind >= (int)CP_VERIFICATION_KIND_COUNT)) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_INVALID_VERIFICATION,
                       "verification.kind");
    }
    if (method->stages == 0U) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_MISSING_APPROVAL_STAGE,
                       "verification.stages");
    } else if ((method->stages & ~valid_stage_bits) != 0U) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_INVALID_APPROVAL_STAGE,
                       "verification.stages");
    }
}

static void validate_verifications(const ReqCtx *ctx,
                                   const CpRequirement *requirement)
{
    if (requirement->verification_count == 0U) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_MISSING_VERIFICATION, "verifications");
        return;
    }
    if (requirement->verification_count > CP_REQ_MAX_VERIFICATIONS) {
        ctx_diagnostic(ctx, CP_REQ_ISSUE_TOO_MANY_ITEMS, "verification_count");
    }
    size_t limit = requirement->verification_count < CP_REQ_MAX_VERIFICATIONS
        ? requirement->verification_count : CP_REQ_MAX_VERIFICATIONS;
    unsigned valid_stage_bits = (unsigned)CP_STAGE_SCHEMATIC
        | (unsigned)CP_STAGE_PRODUCTION;
    for (size_t i = 0U; i < limit; ++i) {
        validate_verification(ctx, requirement, i, valid_stage_bits);
    }
}

static void validate_into(const CpRequirement *requirement,
                          size_t requirement_index, CpRequirementReport *report)
{
    ReqCtx ctx = {report, requirement_index, requirement->id};
    validate_id(&ctx, requirement);
    validate_sources(&ctx, requirement);
    validate_subject(&ctx, requirement);
    CpDimension dimension = CP_DIM_NONE;
    bool measurement_ok = false;
    if (requirement->measurement == CP_MEASUREMENT_NONE) {
        ctx_diagnostic(&ctx, CP_REQ_ISSUE_MISSING_MEASUREMENT, "measurement");
    } else if ((int)requirement->measurement < 0
               || (int)requirement->measurement >= (int)CP_MEASUREMENT_COUNT) {
        ctx_diagnostic(&ctx, CP_REQ_ISSUE_INVALID_MEASUREMENT, "measurement");
    } else {
        measurement_ok = cp_measurement_dimension(requirement->measurement,
                                                  &dimension);
    }
    validate_limits(&ctx, requirement, measurement_ok, dimension);
    validate_cases(&ctx, requirement);
    validate_source_bindings(&ctx, requirement);
    validate_verifications(&ctx, requirement);
    if (!requirement->has_mandatory) {
        ctx_diagnostic(&ctx, CP_REQ_ISSUE_MISSING_MANDATORY, "mandatory");
    }
}

bool cp_requirement_validate_one(const CpRequirement *requirement,
                                 CpRequirementReport *report)
{
    if (report == NULL) {
        return false;
    }
    cp_requirement_report_init(report);
    if (requirement == NULL) {
        cp_requirement_report_add(report, CP_REQ_ISSUE_INVALID_ARGUMENT, 0U, "",
                       "null requirement");
        return false;
    }
    validate_into(requirement, 0U, report);
    return report->ok;
}

static bool earlier_id_matches(const CpRequirementSet *set, size_t index)
{
    for (size_t j = 0U; j < index; ++j) {
        if (text_equal(set->requirements[index].id,
                       set->requirements[j].id, CP_REQ_ID_CAP)) {
            return true;
        }
    }
    return false;
}

static void validate_set_duplicates(const CpRequirementSet *set, size_t limit,
                                    CpRequirementReport *report)
{
    for (size_t i = 1U; i < limit; ++i) {
        if (set->requirements[i].id[0] != '\0'
            && earlier_id_matches(set, i)) {
            cp_requirement_report_add(report, CP_REQ_ISSUE_DUPLICATE_ID, i,
                           set->requirements[i].id, "duplicate id");
        }
    }
}

bool cp_requirement_set_validate(const CpRequirementSet *set,
                                 CpRequirementReport *report)
{
    if (report == NULL) {
        return false;
    }
    cp_requirement_report_init(report);
    if (set == NULL) {
        cp_requirement_report_add(report, CP_REQ_ISSUE_INVALID_ARGUMENT, 0U, "",
                       "null set");
        return false;
    }
    if (set->requirement_count > CP_REQ_MAX_REQUIREMENTS) {
        cp_requirement_report_add(report, CP_REQ_ISSUE_LIMIT_EXCEEDED, 0U, "",
                       "requirement capacity");
    }
    size_t limit = set->requirement_count < CP_REQ_MAX_REQUIREMENTS
        ? set->requirement_count : CP_REQ_MAX_REQUIREMENTS;
    for (size_t i = 0U; i < limit; ++i) {
        validate_into(&set->requirements[i], i, report);
    }
    validate_set_duplicates(set, limit, report);
    return report->ok;
}

bool cp_requirement_set_add(CpRequirementSet *set,
                            const CpRequirement *requirement,
                            CpRequirementReport *report)
{
    if (report == NULL) {
        return false;
    }
    if (set == NULL || requirement == NULL) {
        cp_requirement_report_init(report);
        cp_requirement_report_add(report, CP_REQ_ISSUE_INVALID_ARGUMENT, 0U, "",
                       "null argument");
        return false;
    }
    if (!cp_requirement_validate_one(requirement, report)) {
        return false;
    }
    size_t existing = set->requirement_count < CP_REQ_MAX_REQUIREMENTS
        ? set->requirement_count : CP_REQ_MAX_REQUIREMENTS;
    for (size_t i = 0U; i < existing; ++i) {
        if (text_equal(set->requirements[i].id, requirement->id,
                       CP_REQ_ID_CAP)) {
            cp_requirement_report_add(report, CP_REQ_ISSUE_DUPLICATE_ID,
                           set->requirement_count, requirement->id,
                           "duplicate id");
            return false;
        }
    }
    if (set->requirement_count >= CP_REQ_MAX_REQUIREMENTS) {
        cp_requirement_report_add(report, CP_REQ_ISSUE_LIMIT_EXCEEDED,
                       set->requirement_count, requirement->id,
                       "requirement capacity");
        return false;
    }
    set->requirements[set->requirement_count] = *requirement;
    set->requirement_count++;
    return true;
}

bool cp_requirement_requires_stage(const CpRequirement *requirement,
                                   CpApprovalStage stage)
{
    if (requirement == NULL) {
        return false;
    }
    for (size_t i = 0U; i < requirement->verification_count
                        && i < CP_REQ_MAX_VERIFICATIONS; ++i) {
        unsigned bit = (unsigned)stage;
        if ((requirement->verifications[i].stages & bit) != 0U) {
            return true;
        }
    }
    return false;
}

bool cp_requirement_issue_is_missing(CpRequirementIssue issue)
{
    switch (issue) {
    case CP_REQ_ISSUE_MISSING_ID:
    case CP_REQ_ISSUE_MISSING_SOURCE:
    case CP_REQ_ISSUE_MISSING_SUBJECT:
    case CP_REQ_ISSUE_MISSING_MEASUREMENT:
    case CP_REQ_ISSUE_MISSING_LIMIT:
    case CP_REQ_ISSUE_MISSING_CASE:
    case CP_REQ_ISSUE_MISSING_CONDITION:
    case CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE:
    case CP_REQ_ISSUE_MISSING_VERIFICATION:
    case CP_REQ_ISSUE_MISSING_APPROVAL_STAGE:
    case CP_REQ_ISSUE_MISSING_RESOLUTION_SOURCE:
    case CP_REQ_ISSUE_MISSING_MANDATORY:
    case CP_REQ_ISSUE_MISSING_SOURCE_REFERENCE:
    case CP_REQ_ISSUE_MISSING_SOURCE_EXCERPT:
    case CP_REQ_ISSUE_MISSING_UNIT:
    case CP_REQ_ISSUE_MISSING_VALUE:
    case CP_REQ_ISSUE_MISSING_BOUND:
    case CP_REQ_ISSUE_MISSING_OPERATING_POINT:
    case CP_REQ_ISSUE_MISSING_CONDITION_NAME:
    case CP_REQ_ISSUE_MISSING_CONDITION_KIND:
    case CP_REQ_ISSUE_MISSING_LOAD_MODE:
    case CP_REQ_ISSUE_MISSING_VERIFICATION_NAME:
    case CP_REQ_ISSUE_MISSING_VERIFICATION_KIND:
    case CP_REQ_ISSUE_MISSING_SCHEMA:
    case CP_REQ_ISSUE_MISSING_REQUIREMENTS:
        return true;
    default:
        return false;
    }
}

const char *cp_requirement_issue_name(CpRequirementIssue issue)
{
    switch (issue) {
    case CP_REQ_ISSUE_NONE: return "none";
    case CP_REQ_ISSUE_INVALID_ARGUMENT: return "invalid_argument";
    case CP_REQ_ISSUE_MISSING_ID: return "missing_id";
    case CP_REQ_ISSUE_INVALID_ID: return "invalid_id";
    case CP_REQ_ISSUE_DUPLICATE_ID: return "duplicate_id";
    case CP_REQ_ISSUE_MISSING_SOURCE: return "missing_source";
    case CP_REQ_ISSUE_INVALID_SOURCE: return "invalid_source";
    case CP_REQ_ISSUE_DUPLICATE_SOURCE: return "duplicate_source";
    case CP_REQ_ISSUE_MISSING_SUBJECT: return "missing_subject";
    case CP_REQ_ISSUE_INVALID_SUBJECT: return "invalid_subject";
    case CP_REQ_ISSUE_MISSING_MEASUREMENT: return "missing_measurement";
    case CP_REQ_ISSUE_INVALID_MEASUREMENT: return "invalid_measurement";
    case CP_REQ_ISSUE_MISSING_LIMIT: return "missing_limit";
    case CP_REQ_ISSUE_UNKNOWN_UNIT: return "unknown_unit";
    case CP_REQ_ISSUE_INCOMPATIBLE_UNIT: return "incompatible_unit";
    case CP_REQ_ISSUE_CONTRADICTORY_RANGE: return "contradictory_range";
    case CP_REQ_ISSUE_VALUE_OVERFLOW: return "value_overflow";
    case CP_REQ_ISSUE_MISSING_CASE: return "missing_case";
    case CP_REQ_ISSUE_DUPLICATE_CASE: return "duplicate_case";
    case CP_REQ_ISSUE_INVALID_OPERATING_POINT: return "invalid_operating_point";
    case CP_REQ_ISSUE_MISSING_CONDITION: return "missing_condition";
    case CP_REQ_ISSUE_DUPLICATE_CONDITION: return "duplicate_condition";
    case CP_REQ_ISSUE_INVALID_CONDITION: return "invalid_condition";
    case CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE: return "ambiguous_load_mode";
    case CP_REQ_ISSUE_MISSING_VERIFICATION: return "missing_verification";
    case CP_REQ_ISSUE_INVALID_VERIFICATION: return "invalid_verification";
    case CP_REQ_ISSUE_DUPLICATE_VERIFICATION: return "duplicate_verification";
    case CP_REQ_ISSUE_MISSING_APPROVAL_STAGE: return "missing_approval_stage";
    case CP_REQ_ISSUE_INVALID_APPROVAL_STAGE: return "invalid_approval_stage";
    case CP_REQ_ISSUE_TOO_MANY_ITEMS: return "too_many_items";
    case CP_REQ_ISSUE_LIMIT_EXCEEDED: return "limit_exceeded";
    case CP_REQ_ISSUE_UNKNOWN_REQUIREMENT: return "unknown_requirement";
    case CP_REQ_ISSUE_UNKNOWN_CASE: return "unknown_case";
    case CP_REQ_ISSUE_NOT_AMBIGUOUS: return "not_ambiguous";
    case CP_REQ_ISSUE_INVALID_LOAD_MODE: return "invalid_load_mode";
    case CP_REQ_ISSUE_MISSING_RESOLUTION_SOURCE: return "missing_resolution_source";
    case CP_REQ_ISSUE_MULTIPLE_LOAD_MODE: return "multiple_load_mode";
    case CP_REQ_ISSUE_AMBIGUOUS_SOURCE: return "ambiguous_source";
    case CP_REQ_ISSUE_MISSING_MANDATORY: return "missing_mandatory";
    case CP_REQ_ISSUE_DUPLICATE_RESOLUTION: return "duplicate_resolution";
    case CP_REQ_ISSUE_CONFLICTING_RESOLUTION: return "conflicting_resolution";
    case CP_REQ_ISSUE_MISSING_SOURCE_REFERENCE: return "missing_source_reference";
    case CP_REQ_ISSUE_MISSING_SOURCE_EXCERPT: return "missing_source_excerpt";
    case CP_REQ_ISSUE_MISSING_UNIT: return "missing_unit";
    case CP_REQ_ISSUE_MISSING_VALUE: return "missing_value";
    case CP_REQ_ISSUE_MISSING_BOUND: return "missing_bound";
    case CP_REQ_ISSUE_MISSING_OPERATING_POINT: return "missing_operating_point";
    case CP_REQ_ISSUE_MISSING_CONDITION_NAME: return "missing_condition_name";
    case CP_REQ_ISSUE_MISSING_CONDITION_KIND: return "missing_condition_kind";
    case CP_REQ_ISSUE_MISSING_LOAD_MODE: return "missing_load_mode";
    case CP_REQ_ISSUE_MISSING_VERIFICATION_NAME: return "missing_verification_name";
    case CP_REQ_ISSUE_MISSING_VERIFICATION_KIND: return "missing_verification_kind";
    case CP_REQ_ISSUE_MISSING_SCHEMA: return "missing_schema";
    case CP_REQ_ISSUE_MISSING_REQUIREMENTS: return "missing_requirements";
    case CP_REQ_ISSUE_INVALID_OMISSION: return "invalid_omission";
    default: return "unknown";
    }
}
