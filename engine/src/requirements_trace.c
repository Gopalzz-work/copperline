#include "requirements.h"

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

static void trace_diagnostic(CpRequirementReport *report,
                             CpRequirementIssue issue, const char *requirement_id,
                             const char *detail) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (report == NULL) {
        return;
    }
    if (report->count >= CP_REQ_MAX_DIAGNOSTICS) {
        report->truncated = true;
        report->ok = false;
        return;
    }
    CpRequirementDiagnostic *item = &report->items[report->count];
    item->issue = issue;
    item->requirement_index = 0U;
    trace_copy_text(item->requirement_id, sizeof item->requirement_id,
                    requirement_id);
    trace_copy_text(item->detail, sizeof item->detail, detail);
    report->count++;
    report->ok = false;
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

static void build_prompt(const CpRequirement *requirement,
                         const CpCondition *load, char out[CP_REQ_PROMPT_CAP])
{
    char id[CP_REQ_ID_CAP] = {0};
    char source[CP_REQ_SOURCE_CAP] = {0};
    trace_copy_text(id, sizeof id, requirement->id);
    if (requirement->source_count > 0U) {
        trace_copy_text(source, sizeof source,
                        requirement->sources[0].reference);
    }
    if (source[0] == '\0') {
        trace_copy_text(source, sizeof source, "brief");
    }
    size_t used = 0U;
    out[0] = '\0';
    bool ok = (bool)(prompt_append(out, CP_REQ_PROMPT_CAP, &used, id)
        && prompt_append(out, CP_REQ_PROMPT_CAP, &used, " (")
        && prompt_append(out, CP_REQ_PROMPT_CAP, &used, source)
        && prompt_append(out, CP_REQ_PROMPT_CAP, &used, "): is the "));
    char min_text[48] = {0};
    char max_text[48] = {0};
    int order = 0;
    bool formatted = false;
    if (load != NULL) {
        formatted = (bool)(cp_quantity_format(&load->min, min_text,
                                              sizeof min_text)
            && cp_quantity_format(&load->max, max_text, sizeof max_text)
            && cp_quantity_compare(&load->min, &load->max, &order));
    }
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
    if (requirement->source_count > 0U) {
        trace_copy_text(question->source_reference,
                        sizeof question->source_reference,
                        requirement->sources[0].reference);
        trace_copy_text(question->source_excerpt,
                        sizeof question->source_excerpt,
                        requirement->sources[0].excerpt);
    }
    trace_copy_text(question->subject, sizeof question->subject,
                    requirement->subject);
    const CpOperatingCase *operating_case = &requirement->cases[case_index];
    question->point = operating_case->point;
    size_t load_index = 0U;
    if (find_load_condition(operating_case, &load_index)) {
        const CpCondition *load = &operating_case->conditions[load_index];
        trace_copy_text(question->condition_name,
                        sizeof question->condition_name, load->name);
        question->min = load->min;
        question->max = load->max;
        build_prompt(requirement, load, question->prompt);
    } else {
        trace_copy_text(question->condition_name,
                        sizeof question->condition_name, "load_mode");
        question->min.unit = CP_UNIT_NONE;
        question->max.unit = CP_UNIT_NONE;
        build_prompt(requirement, NULL, question->prompt);
    }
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
        if (!cp_requirement_case_is_load_ambiguous(operating_case)) {
            continue;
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

static bool find_case_index(const CpRequirement *requirement,
                            CpOperatingPoint point, size_t *index)
{
    size_t limit = requirement->case_count < CP_REQ_MAX_CASES
        ? requirement->case_count : CP_REQ_MAX_CASES;
    for (size_t i = 0U; i < limit; ++i) {
        if (requirement->cases[i].point == point) {
            *index = i;
            return true;
        }
    }
    return false;
}

static void build_trace(const CpRequirement *requirement,
                        size_t case_index, bool has_load, size_t load_index, // NOLINT(bugprone-easily-swappable-parameters)
                        CpLoadMode mode, const char *resolution_source,
                        CpResolutionTrace *trace)
{
    trace_zero(trace, sizeof *trace);
    trace_copy_text(trace->requirement_id, sizeof trace->requirement_id,
                    requirement->id);
    if (requirement->source_count > 0U) {
        trace_copy_text(trace->source_reference,
                        sizeof trace->source_reference,
                        requirement->sources[0].reference);
        trace_copy_text(trace->source_excerpt,
                        sizeof trace->source_excerpt,
                        requirement->sources[0].excerpt);
    }
    trace_copy_text(trace->subject, sizeof trace->subject,
                    requirement->subject);
    trace->point = requirement->cases[case_index].point;
    if (has_load) {
        const CpCondition *load =
            &requirement->cases[case_index].conditions[load_index];
        trace_copy_text(trace->condition_name, sizeof trace->condition_name,
                        load->name);
        trace->min = load->min;
        trace->max = load->max;
    } else {
        trace_copy_text(trace->condition_name, sizeof trace->condition_name,
                        "load_mode");
        trace->min.unit = CP_UNIT_NONE;
        trace->max.unit = CP_UNIT_NONE;
    }
    trace->resolved_mode = mode;
    trace_copy_text(trace->resolution_source, sizeof trace->resolution_source,
                    resolution_source);
}

static void add_mode_condition(CpRequirement *requirement,
                               size_t case_index, CpLoadMode mode) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpOperatingCase *operating_case = &requirement->cases[case_index];
    CpCondition *condition = &operating_case->conditions[operating_case->condition_count];
    trace_zero(condition, sizeof *condition);
    trace_copy_text(condition->name, sizeof condition->name, "load_mode");
    condition->kind = CP_CONDITION_LOAD_MODE;
    condition->load_mode = mode;
    condition->min.unit = CP_UNIT_NONE;
    condition->max.unit = CP_UNIT_NONE;
    operating_case->condition_count++;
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
    size_t case_index = 0U;
    if (!find_case_index(requirement, point, &case_index)) {
        trace_diagnostic(report, CP_REQ_ISSUE_UNKNOWN_CASE, requirement->id,
                         "case.point");
        return false;
    }
    const CpOperatingCase *operating_case = &requirement->cases[case_index];
    if (!cp_requirement_case_is_load_ambiguous(operating_case)) {
        trace_diagnostic(report, CP_REQ_ISSUE_NOT_AMBIGUOUS, requirement->id,
                         "load_mode");
        return false;
    }
    size_t load_index = 0U;
    bool has_load = find_load_condition(operating_case, &load_index);
    size_t mode_index = 0U;
    bool has_mode = find_mode_condition(operating_case, &mode_index);
    if (!has_mode
        && operating_case->condition_count >= CP_REQ_MAX_CONDITIONS) {
        trace_diagnostic(report, CP_REQ_ISSUE_LIMIT_EXCEEDED, requirement->id,
                         "condition capacity");
        return false;
    }
    CpResolutionTrace local_trace;
    build_trace(requirement, case_index, has_load, load_index, mode,
                resolution_source, &local_trace);
    if (has_mode) {
        requirement->cases[case_index].conditions[mode_index].load_mode = mode;
    } else {
        add_mode_condition(requirement, case_index, mode);
    }
    if (trace != NULL) {
        *trace = local_trace;
    }
    return true;
}
