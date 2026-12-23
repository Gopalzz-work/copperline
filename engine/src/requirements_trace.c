#include "requirements.h"
#include "requirements_internal.h"

static const char default_mode_condition_name[] = "load_mode";

static void trace_copy_text(char *dst, size_t cap, const char *src)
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

static void trace_zero(void *object, size_t size)
{
    unsigned char *bytes = object;
    for (size_t i = 0U; i < size; ++i) {
        bytes[i] = 0U;
    }
}

static bool trace_text_equal(const char *left, const char *right, size_t cap)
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

static void trace_diagnostic(CpRequirementReport *report,
                             CpRequirementIssue issue, const char *requirement_id,
                             const char *detail) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_requirement_report_add(report, issue, 0U, requirement_id, detail);
}

void cp_question_list_init(CpQuestionList *list)
{
    if (list == NULL) {
        return;
    }
    trace_zero(list, sizeof *list);
}

static bool resolution_source_ok(const char *source)
{
    if (source == NULL) {
        return false;
    }
    for (size_t i = 0U; i < CP_REQ_SOURCE_CAP; ++i) {
        unsigned char c = (unsigned char)source[i];
        if (c == 0U) {
            return (bool)(i > 0U);
        }
        if (c < 33U || c > 126U) {
            return false;
        }
    }
    return false;
}

static const CpSourceClause *select_source(const CpRequirement *requirement,
                                           const char *condition_name)
{
    if (requirement == NULL) {
        return NULL;
    }
    size_t limit = requirement->source_count < CP_REQ_MAX_SOURCES
        ? requirement->source_count : CP_REQ_MAX_SOURCES;
    for (size_t i = 0U; i < limit; ++i) {
        if (cp_requirement_source_matches_condition(
                requirement->sources[i].reference, condition_name)) {
            return &requirement->sources[i];
        }
    }
    return NULL;
}

static bool condition_is_load(const CpCondition *condition)
{
    if ((int)condition->kind != (int)CP_CONDITION_QUANTITY) {
        return false;
    }
    if (condition->name[0] != 'l' || condition->name[1] != 'o'
        || condition->name[2] != 'a' || condition->name[3] != 'd'
        || condition->name[4] != '\0') {
        return false;
    }
    CpDimension dimension = CP_DIM_NONE;
    if (cp_unit_dimension(condition->min.unit, &dimension)
        && dimension == CP_DIM_CURRENT) {
        return true;
    }
    return (bool)(cp_unit_dimension(condition->max.unit, &dimension)
                  && dimension == CP_DIM_CURRENT);
}

static bool find_load_condition(const CpOperatingCase *operating_case,
                                size_t *index)
{
    size_t limit = operating_case->condition_count < CP_REQ_MAX_CONDITIONS
        ? operating_case->condition_count : CP_REQ_MAX_CONDITIONS;
    for (size_t i = 0U; i < limit; ++i) {
        if (condition_is_load(&operating_case->conditions[i])) {
            *index = i;
            return true;
        }
    }
    return false;
}

static bool find_mode_condition(const CpOperatingCase *operating_case,
                                size_t *index)
{
    size_t limit = operating_case->condition_count < CP_REQ_MAX_CONDITIONS
        ? operating_case->condition_count : CP_REQ_MAX_CONDITIONS;
    for (size_t i = 0U; i < limit; ++i) {
        if ((int)operating_case->conditions[i].kind
            == (int)CP_CONDITION_LOAD_MODE) {
            *index = i;
            return true;
        }
    }
    return false;
}

typedef struct {
    char condition_name[CP_REQ_CONDITION_CAP];
    CpQuantity min;
    CpQuantity max;
} AmbiguityInfo;

static void describe_ambiguity(const CpOperatingCase *operating_case,
                              AmbiguityInfo *info)
{
    if (info == NULL) {
        return;
    }
    trace_zero(info, sizeof *info);
    info->min.unit = CP_UNIT_NONE;
    info->max.unit = CP_UNIT_NONE;
    if (operating_case == NULL) {
        return;
    }
    size_t index = 0U;
    if (find_load_condition(operating_case, &index)) {
        const CpCondition *load = &operating_case->conditions[index];
        trace_copy_text(info->condition_name, sizeof info->condition_name,
                        load->name);
        info->min = load->min;
        info->max = load->max;
        return;
    }
    if (find_mode_condition(operating_case, &index)) {
        trace_copy_text(info->condition_name, sizeof info->condition_name,
                        operating_case->conditions[index].name);
    }
}

static bool prompt_append(char *out, size_t cap, size_t *used,
                          const char *part)
{
    for (size_t i = 0U; part != NULL && part[i] != '\0'; ++i) {
        if (*used + 2U > cap) {
            return false;
        }
        out[*used] = part[i];
        *used = *used + 1U;
        out[*used] = '\0';
    }
    return true;
}

static void build_prompt(const CpQuestion *question,
                         char out[CP_REQ_PROMPT_CAP])
{
    if (question == NULL || out == NULL) {
        return;
    }
    const char *source = question->source_reference;
    if (source[0] == '\0') {
        source = "brief";
    }
    size_t used = 0U;
    out[0] = '\0';
    bool ok = (bool)(
        prompt_append(out, CP_REQ_PROMPT_CAP, &used, question->requirement_id)
        && prompt_append(out, CP_REQ_PROMPT_CAP, &used, " (")
        && prompt_append(out, CP_REQ_PROMPT_CAP, &used, source)
        && prompt_append(out, CP_REQ_PROMPT_CAP, &used, "): is the "));
    char min_text[48] = {0};
    char max_text[48] = {0};
    int order = 0;
    bool formatted = (bool)(
        cp_quantity_format(&question->min, min_text, sizeof min_text)
        && cp_quantity_format(&question->max, max_text, sizeof max_text)
        && cp_quantity_compare(&question->min, &question->max, &order));
    if (ok && formatted) {
        ok = prompt_append(out, CP_REQ_PROMPT_CAP, &used, min_text);
        if (ok && order != 0) {
            ok = (bool)(prompt_append(out, CP_REQ_PROMPT_CAP, &used, " to ")
                && prompt_append(out, CP_REQ_PROMPT_CAP, &used, max_text));
        }
        if (ok) {
            ok = prompt_append(out, CP_REQ_PROMPT_CAP, &used, " ");
        }
    }
    if (ok) {
        ok = prompt_append(out, CP_REQ_PROMPT_CAP, &used,
                           "load continuous or peak?");
    }
    if (!ok) {
        trace_copy_text(out, CP_REQ_PROMPT_CAP,
                        "State whether the load is continuous or peak.");
    }
}

static void build_question(const CpRequirement *requirement,
                           size_t case_index, CpQuestion *question)
{
    trace_zero(question, sizeof *question);
    question->kind = CP_QUESTION_AMBIGUOUS_LOAD_MODE;
    trace_copy_text(question->requirement_id, sizeof question->requirement_id,
                    requirement->id);
    trace_copy_text(question->subject, sizeof question->subject,
                    requirement->subject);
    const CpOperatingCase *operating_case = &requirement->cases[case_index];
    question->point = operating_case->point;
    AmbiguityInfo info;
    describe_ambiguity(operating_case, &info);
    trace_copy_text(question->condition_name, sizeof question->condition_name,
                    info.condition_name);
    question->min = info.min;
    question->max = info.max;
    const CpSourceClause *source = select_source(requirement,
                                                 question->condition_name);
    if (source != NULL) {
        trace_copy_text(question->source_reference,
                        sizeof question->source_reference, source->reference);
        trace_copy_text(question->source_excerpt,
                        sizeof question->source_excerpt, source->excerpt);
    }
    build_prompt(question, question->prompt);
}

bool cp_requirement_questions(const CpRequirement *requirement,
                              CpQuestionList *list)
{
    if (list == NULL) {
        return false;
    }
    cp_question_list_init(list);
    if (requirement == NULL) {
        return false;
    }
    size_t case_limit = requirement->case_count < CP_REQ_MAX_CASES
        ? requirement->case_count : CP_REQ_MAX_CASES;
    for (size_t i = 0U; i < case_limit; ++i) {
        const CpOperatingCase *operating_case = &requirement->cases[i];
        if (cp_requirement_case_mode_count(operating_case) > 1U) {
            cp_question_list_init(list);
            return false;
        }
        if (!cp_requirement_case_is_load_ambiguous(operating_case)) {
            continue;
        }
        AmbiguityInfo info;
        describe_ambiguity(operating_case, &info);
        if (!cp_requirement_case_is_stated(requirement, i, NULL)
            || cp_requirement_source_match_count(requirement,
                                                 info.condition_name) > 1U) {
            cp_question_list_init(list);
            return false;
        }
        if (list->count >= CP_REQ_MAX_QUESTIONS) {
            list->truncated = true;
            return true;
        }
        build_question(requirement, i, &list->items[list->count]);
        list->count++;
    }
    return true;
}

/* An omitted point has the zero value, which is CP_OPERATING_NOMINAL. Such a
 * case matches no point. */
static bool find_case_index(const CpRequirement *requirement,
                            CpOperatingPoint point, size_t *index)
{
    size_t limit = requirement->case_count < CP_REQ_MAX_CASES
        ? requirement->case_count : CP_REQ_MAX_CASES;
    for (size_t i = 0U; i < limit; ++i) {
        if ((requirement->cases[i].omitted & (unsigned)CP_OMIT_POINT) == 0U
            && requirement->cases[i].point == point) {
            *index = i;
            return true;
        }
    }
    return false;
}

typedef struct {
    size_t case_index;
    CpLoadMode mode;
    const char *resolution_source;
} TraceSpec;

static void build_trace(const CpRequirement *requirement,
                        const TraceSpec *spec, CpResolutionTrace *trace)
{
    trace_zero(trace, sizeof *trace);
    trace_copy_text(trace->requirement_id, sizeof trace->requirement_id,
                    requirement->id);
    trace_copy_text(trace->subject, sizeof trace->subject,
                    requirement->subject);
    const CpOperatingCase *operating_case =
        &requirement->cases[spec->case_index];
    trace->point = operating_case->point;
    AmbiguityInfo info;
    describe_ambiguity(operating_case, &info);
    trace_copy_text(trace->condition_name, sizeof trace->condition_name,
                    info.condition_name);
    trace->min = info.min;
    trace->max = info.max;
    const CpSourceClause *source = select_source(requirement,
                                                 trace->condition_name);
    if (source != NULL) {
        trace_copy_text(trace->source_reference,
                        sizeof trace->source_reference, source->reference);
        trace_copy_text(trace->source_excerpt,
                        sizeof trace->source_excerpt, source->excerpt);
    }
    trace->resolved_mode = spec->mode;
    trace_copy_text(trace->resolution_source, sizeof trace->resolution_source,
                    spec->resolution_source);
}

/* The bits that explain a different bound. */
static const unsigned trace_min_bits =
    (unsigned)CP_OMIT_UNIT | (unsigned)CP_OMIT_VALUE | (unsigned)CP_OMIT_MIN
    | (unsigned)CP_OMIT_MIN_VALUE | (unsigned)CP_OMIT_MIN_UNIT;
static const unsigned trace_max_bits =
    (unsigned)CP_OMIT_UNIT | (unsigned)CP_OMIT_VALUE | (unsigned)CP_OMIT_MAX
    | (unsigned)CP_OMIT_MAX_VALUE | (unsigned)CP_OMIT_MAX_UNIT;

static bool trace_bound_matches(const CpQuantity *stored,
                                const CpQuantity *expected)
{
    if (stored->unit == CP_UNIT_NONE || expected->unit == CP_UNIT_NONE) {
        return (bool)(stored->unit == expected->unit);
    }
    int order = 0;
    return (bool)(cp_quantity_compare(stored, expected, &order)
                  && order == 0);
}

/* A case without a selected mode does not conflict. Its question stays open
 * and the stored trace does not answer it. */
static bool trace_mode_matches(const CpOperatingCase *operating_case,
                               CpLoadMode mode)
{
    size_t index = 0U;
    if (!find_mode_condition(operating_case, &index)) {
        return true;
    }
    CpLoadMode selected = operating_case->conditions[index].load_mode;
    return (bool)(selected == CP_LOAD_MODE_UNSPECIFIED || selected == mode);
}

/* A case with a load current requires the bounds that it states. Absent bounds
 * are missing information and other bounds are a conflict. The omission of one
 * bound does not hide a conflict in the other. */
static void validate_trace_bounds(const CpResolutionTrace *trace,
                                  const CpResolutionTrace *expected,
                                  size_t trace_index,
                                  CpRequirementReport *report)
{
    bool min_ok = (bool)((trace->omitted & trace_min_bits) != 0U
                         || trace_bound_matches(&trace->min, &expected->min));
    bool max_ok = (bool)((trace->omitted & trace_max_bits) != 0U
                         || trace_bound_matches(&trace->max, &expected->max));
    if (min_ok && max_ok) {
        return;
    }
    bool absent = (bool)(trace->min.unit == CP_UNIT_NONE
                         && trace->max.unit == CP_UNIT_NONE);
    cp_requirement_report_add(report,
                              absent ? CP_REQ_ISSUE_MISSING_BOUND
                                     : CP_REQ_ISSUE_CONFLICTING_RESOLUTION,
                              trace_index, trace->requirement_id,
                              "resolution.bounds");
}

/* Build the trace that a resolution of this case would give and report each
 * field of the stored trace that differs. An omitted field cannot differ. */
static void validate_trace_fields(const CpRequirement *requirement,
                                  size_t case_index, size_t trace_index, // NOLINT(bugprone-easily-swappable-parameters)
                                  const CpResolutionTrace *trace,
                                  CpRequirementReport *report)
{
    const TraceSpec spec = {case_index, trace->resolved_mode,
                            trace->resolution_source};
    CpResolutionTrace expected;
    build_trace(requirement, &spec, &expected);
    const struct {
        bool matches;
        unsigned members;
        const char *detail;
    } checks[] = {
        {trace_text_equal(trace->subject, expected.subject,
                          CP_REQ_SUBJECT_CAP), CP_OMIT_SUBJECT,
         "resolution.subject"},
        {trace_text_equal(trace->condition_name, expected.condition_name,
                          CP_REQ_CONDITION_CAP), CP_OMIT_CONDITION_NAME,
         "resolution.condition_name"},
        {trace_text_equal(trace->source_reference, expected.source_reference,
                          CP_REQ_SOURCE_CAP), CP_OMIT_SOURCE_REFERENCE,
         "resolution.source_reference"},
        {trace_text_equal(trace->source_excerpt, expected.source_excerpt,
                          CP_REQ_EXCERPT_CAP), CP_OMIT_SOURCE_EXCERPT,
         "resolution.source_excerpt"},
        {trace_mode_matches(&requirement->cases[case_index],
                            trace->resolved_mode), CP_OMIT_MODE,
         "resolution.resolved_mode"}
    };
    for (size_t i = 0U; i < sizeof checks / sizeof checks[0]; ++i) {
        if (!checks[i].matches
            && (trace->omitted & checks[i].members) == 0U) {
            cp_requirement_report_add(report,
                                      CP_REQ_ISSUE_CONFLICTING_RESOLUTION,
                                      trace_index, trace->requirement_id,
                                      checks[i].detail);
        }
    }
    validate_trace_bounds(trace, &expected, trace_index, report);
}

static const CpRequirement *find_traced_requirement(
    const CpRequirementSet *set, const char *requirement_id)
{
    for (size_t i = 0U; i < set->requirement_count
                        && i < CP_REQ_MAX_REQUIREMENTS; ++i) {
        if (trace_text_equal(set->requirements[i].id, requirement_id,
                             CP_REQ_ID_CAP)) {
            return &set->requirements[i];
        }
    }
    return NULL;
}

/* A trace that omits its ID or its point does not claim a case. */
static bool trace_case_seen_earlier(const CpResolutionTrace *traces,
                                    size_t index)
{
    const unsigned identity = (unsigned)CP_OMIT_ID | (unsigned)CP_OMIT_POINT;
    for (size_t i = 0U; i < index; ++i) {
        if ((traces[i].omitted & identity) == 0U
            && traces[i].point == traces[index].point
            && trace_text_equal(traces[i].requirement_id,
                                traces[index].requirement_id,
                                CP_REQ_ID_CAP)) {
            return true;
        }
    }
    return false;
}

bool cp_resolution_traces_validate(const CpRequirementSet *set,
                                   const CpResolutionTrace *traces,
                                   size_t trace_count,
                                   CpRequirementReport *report)
{
    if (report == NULL) {
        return false;
    }
    cp_requirement_report_init(report);
    if (set == NULL || traces == NULL
        || trace_count > CP_REQ_MAX_RESOLUTIONS) {
        trace_diagnostic(report, CP_REQ_ISSUE_INVALID_ARGUMENT, "",
                         "resolutions");
        return false;
    }
    cp_resolution_traces_omissions(traces, trace_count, report);
    for (size_t i = 0U; i < trace_count && i < CP_REQ_MAX_RESOLUTIONS; ++i) {
        const CpResolutionTrace *trace = &traces[i];
        if ((trace->omitted & (unsigned)CP_OMIT_ID) != 0U) {
            continue;
        }
        const CpRequirement *requirement =
            find_traced_requirement(set, trace->requirement_id);
        size_t case_index = 0U;
        if (requirement == NULL) {
            cp_requirement_report_add(report,
                                      CP_REQ_ISSUE_UNKNOWN_REQUIREMENT, i,
                                      trace->requirement_id,
                                      "resolution.requirement_id");
            continue;
        }
        if ((trace->omitted & (unsigned)CP_OMIT_POINT) != 0U) {
            continue;
        }
        if (!find_case_index(requirement, trace->point, &case_index)) {
            cp_requirement_report_add(report, CP_REQ_ISSUE_UNKNOWN_CASE, i,
                                      trace->requirement_id,
                                      "resolution.point");
            continue;
        }
        if (trace_case_seen_earlier(traces, i)) {
            cp_requirement_report_add(report,
                                      CP_REQ_ISSUE_DUPLICATE_RESOLUTION, i,
                                      trace->requirement_id,
                                      "resolution.point");
        }
        validate_trace_fields(requirement, case_index, i, trace, report);
    }
    return report->ok;
}

static bool condition_name_in_use(const CpOperatingCase *operating_case,
                                  const char *name)
{
    if (operating_case == NULL || name == NULL) {
        return false;
    }
    size_t limit = operating_case->condition_count < CP_REQ_MAX_CONDITIONS
        ? operating_case->condition_count : CP_REQ_MAX_CONDITIONS;
    for (size_t i = 0U; i < limit; ++i) {
        if (trace_text_equal(operating_case->conditions[i].name, name,
                             CP_REQ_CONDITION_CAP)) {
            return true;
        }
    }
    return false;
}

static bool add_mode_condition(CpOperatingCase *operating_case, CpLoadMode mode)
{
    if (operating_case == NULL
        || operating_case->condition_count >= CP_REQ_MAX_CONDITIONS) {
        return false;
    }
    CpCondition *condition =
        &operating_case->conditions[operating_case->condition_count];
    trace_zero(condition, sizeof *condition);
    trace_copy_text(condition->name, sizeof condition->name,
                    default_mode_condition_name);
    condition->kind = CP_CONDITION_LOAD_MODE;
    condition->load_mode = mode;
    condition->min.unit = CP_UNIT_NONE;
    condition->max.unit = CP_UNIT_NONE;
    operating_case->condition_count++;
    return true;
}

static bool condition_source_binding_ok(const CpRequirement *requirement,
                                        const char *condition_name,
                                        CpRequirementReport *report)
{
    if (cp_requirement_source_match_count(requirement, condition_name) > 1U) {
        trace_diagnostic(report, CP_REQ_ISSUE_AMBIGUOUS_SOURCE,
                         requirement->id, "condition.name");
        return false;
    }
    return true;
}

typedef struct {
    size_t case_index;
    size_t mode_index;
    bool has_mode;
} ResolveTarget;

static bool resolution_target_ready(const CpRequirement *requirement,
                                    CpOperatingPoint point,
                                    CpRequirementReport *report,
                                    ResolveTarget *target)
{
    if (!find_case_index(requirement, point, &target->case_index)) {
        trace_diagnostic(report, CP_REQ_ISSUE_UNKNOWN_CASE, requirement->id,
                         "case.point");
        return false;
    }
    const CpOperatingCase *operating_case =
        &requirement->cases[target->case_index];
    if (!cp_requirement_case_is_stated(requirement, target->case_index,
                                       report)) {
        return false;
    }
    if (cp_requirement_case_mode_count(operating_case) > 1U) {
        trace_diagnostic(report, CP_REQ_ISSUE_MULTIPLE_LOAD_MODE,
                         requirement->id, "condition.load_mode");
        return false;
    }
    if (!cp_requirement_case_is_load_ambiguous(operating_case)) {
        trace_diagnostic(report, CP_REQ_ISSUE_NOT_AMBIGUOUS, requirement->id,
                         "load_mode");
        return false;
    }
    AmbiguityInfo info;
    describe_ambiguity(operating_case, &info);
    if (!condition_source_binding_ok(requirement, info.condition_name,
                                     report)) {
        return false;
    }
    target->has_mode = find_mode_condition(operating_case, &target->mode_index);
    if (target->has_mode) {
        return true;
    }
    if (condition_name_in_use(operating_case, default_mode_condition_name)) {
        trace_diagnostic(report, CP_REQ_ISSUE_DUPLICATE_CONDITION,
                         requirement->id, "load_mode name collision");
        return false;
    }
    if (operating_case->condition_count >= CP_REQ_MAX_CONDITIONS) {
        trace_diagnostic(report, CP_REQ_ISSUE_LIMIT_EXCEEDED, requirement->id,
                         "condition capacity");
        return false;
    }
    return condition_source_binding_ok(requirement,
                                       default_mode_condition_name, report);
}

bool cp_requirement_resolve_load_mode(CpRequirement *requirement,
                                      CpOperatingPoint point, CpLoadMode mode,
                                      const char *resolution_source,
                                      CpRequirementReport *report,
                                      CpResolutionTrace *trace)
{
    if (report == NULL) {
        return false;
    }
    cp_requirement_report_init(report);
    if (requirement == NULL) {
        trace_diagnostic(report, CP_REQ_ISSUE_INVALID_ARGUMENT, "",
                         "null requirement");
        return false;
    }
    if (!resolution_source_ok(resolution_source)) {
        trace_diagnostic(report, CP_REQ_ISSUE_MISSING_RESOLUTION_SOURCE,
                         requirement->id, "resolution_source");
        return false;
    }
    if (mode != CP_LOAD_MODE_CONTINUOUS && mode != CP_LOAD_MODE_PEAK) {
        trace_diagnostic(report, CP_REQ_ISSUE_INVALID_LOAD_MODE,
                         requirement->id, "load_mode");
        return false;
    }
    ResolveTarget target = {0U, 0U, false};
    if (!resolution_target_ready(requirement, point, report, &target)) {
        return false;
    }
    TraceSpec spec = {target.case_index, mode, resolution_source};
    CpResolutionTrace local_trace;
    build_trace(requirement, &spec, &local_trace);
    if (target.has_mode) {
        CpCondition *condition = &requirement->cases[target.case_index]
                                      .conditions[target.mode_index];
        condition->load_mode = mode;
        condition->omitted &= ~(unsigned)CP_OMIT_MODE;
    } else if (!add_mode_condition(&requirement->cases[target.case_index],
                                   mode)) {
        trace_diagnostic(report, CP_REQ_ISSUE_LIMIT_EXCEEDED, requirement->id,
                         "condition capacity");
        return false;
    }
    if (trace != NULL) {
        *trace = local_trace;
    }
    return true;
}
