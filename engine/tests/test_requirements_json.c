#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/requirements.h"

typedef struct {
    int failures;
} TestState;

static void check_cond(TestState *state, int condition, const char *label)
{
    if (condition == 0) {
        state->failures++;
        if (fputs("FAIL ", stderr) == EOF || fputs(label, stderr) == EOF
            || fputc('\n', stderr) == EOF) {
            state->failures++;
        }
    }
}

static bool append_text(char *out, size_t cap, size_t *used,
                        const char *text)
{
    if (out == NULL || used == NULL || text == NULL || cap == 0U
        || *used >= cap) {
        return false;
    }
    for (size_t i = 0U; i < cap; ++i) {
        if (text[i] == '\0') {
            return true;
        }
        if (*used + 1U >= cap) {
            return false;
        }
        out[*used] = text[i];
        *used = *used + 1U;
        out[*used] = '\0';
    }
    return false;
}

static bool build_document(char *out, size_t cap, size_t *len,
                           const char *requirements,
                           const char *resolutions)
{
    size_t used = 0U;
    if (out == NULL || len == NULL || requirements == NULL || cap == 0U) {
        return false;
    }
    out[0] = '\0';
    bool ok = (bool)(
        append_text(out, cap, &used,
                    "{\"schema\":\"copperline.requirements/1\","
                    "\"requirements\":[")
        && append_text(out, cap, &used, requirements)
        && append_text(out, cap, &used, "]"));
    if (ok && resolutions != NULL) {
        ok = (bool)(append_text(out, cap, &used, ",\"resolutions\":[")
                    && append_text(out, cap, &used, resolutions)
                    && append_text(out, cap, &used, "]"));
    }
    if (ok) {
        ok = append_text(out, cap, &used, "}");
    }
    if (ok) {
        *len = used;
    }
    return ok;
}

static bool read_file(const char *dir, const char *name, char *out,
                      size_t cap, size_t *len)
{
    char path[512] = {0};
    size_t used_path = 0U;
    if (!append_text(path, sizeof path, &used_path, dir)
        || !append_text(path, sizeof path, &used_path, "/")
        || !append_text(path, sizeof path, &used_path, name)) {
        return false;
    }
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    size_t used = fread(out, 1U, cap, file);
    bool ok = (bool)(!ferror(file) && used > 0U && used < cap);
    if (fclose(file) != 0) {
        ok = false;
    }
    if (ok) {
        *len = used;
    }
    return ok;
}

static void set_sentinel(CpRequirementsDocument *document)
{
    cp_requirements_document_init(document);
    document->has_brief = true;
    document->brief[0] = 'S';
    document->brief[1] = '\0';
    document->requirements.requirement_count = 1U;
    document->requirements.requirements[0].id[0] = 'S';
    document->requirements.requirements[0].id[1] = '\0';
    document->resolution_count = 1U;
    document->resolutions[0].requirement_id[0] = 'S';
    document->resolutions[0].requirement_id[1] = '\0';
}

static bool document_is_empty(const CpRequirementsDocument *document)
{
    return (bool)(!document->has_brief
                  && document->brief[0] == '\0'
                  && document->requirements.requirement_count == 0U
                  && document->requirements.requirements[0].id[0] == '\0'
                  && document->resolution_count == 0U
                  && document->resolutions[0].requirement_id[0] == '\0');
}

static void expect_status(TestState *state, const char *json,
                          CpRequirementsLoadStatus expected,
                          const char *label)
{
    CpRequirementsDocument document;
    set_sentinel(&document);
    CpRequirementsLoadStatus status = cp_requirements_load(
        json, strlen(json), &document);
    check_cond(state, status == expected ? 1 : 0, label);
    if (status != CP_REQ_LOAD_OK) {
        check_cond(state, document_is_empty(&document) ? 1 : 0,
                   "failed load clears partial output");
    }
}

static bool quantity_is(CpQuantity quantity, int64_t value_micro,
                        CpUnit unit)
{
    return (bool)(quantity.value_micro == value_micro
                  && quantity.unit == unit);
}

static bool condition_is(const CpCondition *condition, const char *name,
                         int64_t min_micro, int64_t max_micro, CpUnit unit)
{
    return (bool)(strcmp(condition->name, name) == 0
                  && condition->kind == CP_CONDITION_QUANTITY
                  && quantity_is(condition->min, min_micro, unit)
                  && quantity_is(condition->max, max_micro, unit));
}

static const char TRACE_PREFIX[] =
    "{\"requirement_id\":\"R-1\",\"source_reference\":\"brief#load\","
    "\"source_excerpt\":\"e\",\"subject\":\"X\",\"point\":\"nominal\","
    "\"condition_name\":\"load\"";
static const char TRACE_SUFFIX[] =
    ",\"resolved_mode\":\"continuous\","
    "\"resolution_source\":\"engineer:r\"}";
static const char TRACED_PREFIX[] =
    "{\"id\":\"R-1\",\"sources\":[{\"reference\":\"brief#load\","
    "\"excerpt\":\"e\"}],\"subject\":\"X\",\"measurement\":\"voltage\","
    "\"limits\":{\"min\":{\"value\":2,\"unit\":\"V\"}},"
    "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":[";
static const char TRACED_SUFFIX[] =
    "]}],\"verification\":[{\"name\":\"v\",\"kind\":\"bench\","
    "\"required_at\":[\"schematic\"]}],\"mandatory\":true}";

/* Build the requirement that a trace with these bounds describes. */
static bool build_traced_requirement(char *out, size_t cap,
                                     const char *fields)
{
    if (out == NULL || cap == 0U || fields == NULL) {
        return false;
    }
    size_t used = 0U;
    out[0] = '\0';
    bool ok = append_text(out, cap, &used, TRACED_PREFIX);
    if (ok && fields[0] != '\0') {
        ok = (bool)(append_text(out, cap, &used, "{\"name\":\"load\"")
                    && append_text(out, cap, &used, fields)
                    && append_text(out, cap, &used,
                                   "},{\"name\":\"load_mode\","));
    } else if (ok) {
        ok = append_text(out, cap, &used, "{\"name\":\"load\",");
    }
    return (bool)(ok && append_text(out, cap, &used,
                                    "\"kind\":\"load_mode\","
                                    "\"mode\":\"continuous\"}")
                  && append_text(out, cap, &used, TRACED_SUFFIX));
}

static bool build_trace_document(char *out, size_t cap, size_t *len,
                                 const char *fields)
{
    if (out == NULL || cap == 0U || len == NULL || fields == NULL) {
        return false;
    }
    size_t used = 0U;
    out[0] = '\0';
    bool ok = (bool)(append_text(out, cap, &used, TRACE_PREFIX)
                     && append_text(out, cap, &used, fields)
                     && append_text(out, cap, &used, TRACE_SUFFIX));
    if (ok) {
        *len = used;
    }
    return ok;
}

/* The loader stops at a malformed trace and gives no diagnostic. An omitted
 * trace member gives one diagnostic. */
static void expect_trace_status(TestState *state, const char *fields,
                                CpRequirementsLoadStatus expected,
                                const char *label)
{
    char trace[1024] = {0};
    char requirement[1024] = {0};
    size_t trace_len = 0U;
    char json[4096] = {0};
    size_t len = 0U;
    bool built = (bool)(
        build_trace_document(trace, sizeof trace, &trace_len, fields)
        && build_traced_requirement(requirement, sizeof requirement,
                                    ",\"min\":1,\"max\":2,\"unit\":\"A\"")
        && build_document(json, sizeof json, &len, requirement, trace));
    check_cond(state, built ? 1 : 0, "trace document builds");
    expect_status(state, json, expected, label);
    CpRequirementsDocument document;
    CpRequirementReport report;
    check_cond(state, cp_requirements_load_report(json, len, &document,
                                                  &report) == expected
               && report.count
                    == (expected == CP_REQ_LOAD_MISSING_INFORMATION ? 1U : 0U)
               ? 1 : 0, label);
}

/* One bound is omitted and the other bound contradicts the requirement. */
static void expect_trace_conflict(TestState *state, const char *fields)
{
    char trace[1024] = {0};
    char requirement[1024] = {0};
    size_t trace_len = 0U;
    char json[4096] = {0};
    size_t len = 0U;
    CpRequirementsDocument document;
    CpRequirementReport report;
    check_cond(state, build_trace_document(trace, sizeof trace, &trace_len,
                                           fields)
               && build_traced_requirement(requirement, sizeof requirement,
                                           ",\"min\":1,\"max\":2,\"unit\":\"A\"")
               && build_document(json, sizeof json, &len, requirement, trace)
               && cp_requirements_load_report(json, len, &document, &report)
                   == CP_REQ_LOAD_INVALID_RESOLUTION
               && report.count == 2U && report.has_missing
               && report.items[0].issue == CP_REQ_ISSUE_MISSING_BOUND
               && report.items[1].issue == CP_REQ_ISSUE_CONFLICTING_RESOLUTION
               ? 1 : 0, "trace conflict is reported beside an omitted bound");
}

static void expect_trace_ok(TestState *state, const char *fields,
                            CpRequirementsDocument *document,
                            const char *label)
{
    char trace[1024] = {0};
    char requirement[1024] = {0};
    size_t trace_len = 0U;
    char json[4096] = {0};
    size_t len = 0U;
    set_sentinel(document);
    bool built = (bool)(
        build_trace_document(trace, sizeof trace, &trace_len, fields)
        && build_traced_requirement(requirement, sizeof requirement, fields)
        && build_document(json, sizeof json, &len, requirement, trace));
    check_cond(state, built ? 1 : 0, "trace document builds");
    if (!built) {
        return;
    }
    CpRequirementsLoadStatus status = cp_requirements_load(json, len,
                                                           document);
    check_cond(state, status == CP_REQ_LOAD_OK
               && document->resolution_count == 1U ? 1 : 0, label);
}

typedef struct {
    const char *fields;
    int64_t min_micro;
    int64_t max_micro;
    const char *label;
    CpUnit min_unit;
    CpUnit max_unit;
} TraceControl;

static void test_trace_quantity_controls(TestState *state)
{
    static const TraceControl cases[] = {
        {",\"min\":{\"value\":1,\"unit\":\"A\"},"
         "\"max\":{\"value\":2,\"unit\":\"A\"}",
         INT64_C(1000000), INT64_C(2000000), "trace ordered range loads",
         CP_UNIT_A, CP_UNIT_A},
        {",\"min\":{\"value\":2,\"unit\":\"A\"},"
         "\"max\":{\"value\":2,\"unit\":\"A\"}",
         INT64_C(2000000), INT64_C(2000000), "trace equal bounds load",
         CP_UNIT_A, CP_UNIT_A},
        {",\"min\":{\"value\":1000,\"unit\":\"mA\"},"
         "\"max\":{\"value\":2,\"unit\":\"A\"}",
         INT64_C(1000000000), INT64_C(2000000), "trace compatible scaled range loads",
         CP_UNIT_MA, CP_UNIT_A},
        {",\"min\":{\"value\":1000,\"unit\":\"mA\"},"
         "\"max\":{\"value\":1,\"unit\":\"A\"}",
         INT64_C(1000000000), INT64_C(1000000), "trace compatible scaled equal bounds load",
         CP_UNIT_MA, CP_UNIT_A},
        {",\"max\":{\"value\":2,\"unit\":\"A\"},"
         "\"min\":{\"value\":1,\"unit\":\"A\"}",
         INT64_C(1000000), INT64_C(2000000), "trace max-before-min permutation loads",
         CP_UNIT_A, CP_UNIT_A},
        {",\"min\":{\"unit\":\"mA\",\"value\":1000},"
         "\"max\":{\"unit\":\"A\",\"value\":2}",
         INT64_C(1000000000), INT64_C(2000000),
         "trace endpoint key-order permutation loads", CP_UNIT_MA, CP_UNIT_A}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpRequirementsDocument document;
        expect_trace_ok(state, cases[i].fields, &document, cases[i].label);
        check_cond(state, document.resolution_count == 1U
                   && quantity_is(document.resolutions[0].min,
                                  cases[i].min_micro, cases[i].min_unit)
                   && quantity_is(document.resolutions[0].max,
                                  cases[i].max_micro, cases[i].max_unit) ? 1 : 0,
                   cases[i].label);
    }
}

static void test_trace_scalar_and_absent_controls(TestState *state)
{
    static const TraceControl cases[] = {
        {",\"unit\":\"A\",\"min\":1,\"max\":2",
         INT64_C(1000000), INT64_C(2000000), "trace scalar bounds with parent unit load",
         CP_UNIT_A, CP_UNIT_A},
        {",\"min\":1,\"max\":2,\"unit\":\"A\"",
         INT64_C(1000000), INT64_C(2000000), "trace scalar bounds with unit-last permutation load",
         CP_UNIT_A, CP_UNIT_A},
        {",\"unit\":\"A\",\"min\":{\"value\":1,\"unit\":\"A\"},"
         "\"max\":{\"value\":2,\"unit\":\"A\"}",
         INT64_C(1000000), INT64_C(2000000), "trace matching parent and object units load",
         CP_UNIT_A, CP_UNIT_A},
        {",\"unit\":\"A\",\"min\":1,"
         "\"max\":{\"value\":2,\"unit\":\"A\"}",
         INT64_C(1000000), INT64_C(2000000), "trace scalar min with matching object max loads",
         CP_UNIT_A, CP_UNIT_A},
        {",\"unit\":\"A\",\"min\":{\"value\":1,\"unit\":\"A\"},"
         "\"max\":2",
         INT64_C(1000000), INT64_C(2000000), "trace object min with matching scalar max loads",
         CP_UNIT_A, CP_UNIT_A},
        {"", 0, 0, "trace absent bounds load",
         CP_UNIT_NONE, CP_UNIT_NONE}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpRequirementsDocument document;
        expect_trace_ok(state, cases[i].fields, &document, cases[i].label);
        check_cond(state, document.resolution_count == 1U
                   && quantity_is(document.resolutions[0].min,
                                  cases[i].min_micro, cases[i].min_unit)
                   && quantity_is(document.resolutions[0].max,
                                  cases[i].max_micro, cases[i].max_unit) ? 1 : 0,
                   cases[i].label);
    }
}

typedef struct {
    const char *fields;
    const char *label;
} TraceReject;

static void run_trace_rejections(TestState *state, const TraceReject *cases,
                                 size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        expect_trace_status(state, cases[i].fields,
                            CP_REQ_LOAD_INVALID_RESOLUTION,
                            cases[i].label);
    }
}

static void test_trace_quantity_rejections(TestState *state)
{
    static const TraceReject cases[] = {
        {",\"min\":{\"value\":3,\"unit\":\"A\"},"
         "\"max\":{\"value\":1,\"unit\":\"A\"}",
         "trace rejected reversed 3A..1A"},
        {",\"max\":{\"value\":1,\"unit\":\"A\"},"
         "\"min\":{\"value\":3,\"unit\":\"A\"}",
         "trace rejected reversed max-before-min permutation"},
        {",\"min\":{\"value\":2,\"unit\":\"A\"},"
         "\"max\":{\"value\":1500,\"unit\":\"mA\"}",
         "trace rejected reversed scaled units"},
        {",\"unit\":\"A\",\"min\":3,\"max\":1",
         "trace rejected reversed scalar bounds"},
        {",\"min\":{\"value\":1,\"unit\":\"A\"},"
         "\"max\":{\"value\":2,\"unit\":\"V\"}",
         "trace rejected incompatible A..V units"},
        {",\"min\":{\"value\":2,\"unit\":\"V\"},"
         "\"max\":{\"value\":1,\"unit\":\"A\"}",
         "trace rejected incompatible V..A units"},
        {",\"min\":{\"value\":1,\"unit\":\"V\"},"
         "\"max\":{\"value\":2,\"unit\":\"V\"}",
         "trace rejected ordered non-current voltage bounds"},
        {",\"unit\":\"V\",\"min\":1,\"max\":2",
         "trace rejected scalar non-current voltage bounds"},
        {",\"min\":{\"value\":9223372.036855,\"unit\":\"A\"},"
         "\"max\":{\"value\":9223372.036855,\"unit\":\"A\"}",
         "trace rejected canonical overflow bounds"}
    };
    run_trace_rejections(state, cases, sizeof cases / sizeof cases[0]);
}

static void test_trace_unit_rejections(TestState *state)
{
    static const TraceReject cases[] = {
        {",\"unit\":\"A\",\"min\":{\"value\":1,\"unit\":\"mA\"},"
         "\"max\":{\"value\":2,\"unit\":\"A\"}",
         "trace rejected parent unit conflicting with object unit"},
        {",\"min\":{\"value\":1,\"unit\":\"mA\"},"
         "\"max\":{\"value\":2,\"unit\":\"A\"},\"unit\":\"A\"",
         "trace rejected parent unit conflict with unit-last permutation"},
        {",\"unit\":\"A\",\"min\":{\"value\":1,\"unit\":\"V\"},"
         "\"max\":{\"value\":2,\"unit\":\"V\"}",
         "trace rejected parent unit conflict across dimensions"},
        {",\"unit\":\"A\",\"min\":1,"
         "\"max\":{\"value\":2,\"unit\":\"mA\"}",
         "trace rejected scalar parent conflicting with object max"},
        {",\"unit\":\"A\",\"min\":{\"value\":1,\"unit\":\"mA\"},"
         "\"max\":2",
         "trace rejected object min conflicting with scalar parent"},
        {",\"unit\":\"V\",\"min\":{\"value\":1,\"unit\":\"A\"},"
         "\"max\":{\"value\":2,\"unit\":\"A\"}",
         "trace rejected parent voltage with current bounds"}
    };
    run_trace_rejections(state, cases, sizeof cases / sizeof cases[0]);
}

static void test_trace_omissions(TestState *state)
{
    static const TraceReject cases[] = {
        {",\"min\":{\"value\":1,\"unit\":\"A\"}",
         "trace rejected missing maximum bound"},
        {",\"max\":{\"value\":2,\"unit\":\"A\"}",
         "trace rejected missing minimum bound"},
        {",\"unit\":\"A\"",
         "trace rejected unit with no bounds"},
        {",\"min\":1,\"max\":2",
         "trace rejected scalar bounds without parent unit"}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        expect_trace_status(state, cases[i].fields,
                            CP_REQ_LOAD_MISSING_INFORMATION, cases[i].label);
    }
    /* The omission of one bound does not hide a wrong value in the other. */
    static const char *const conflicts[] = {
        ",\"min\":{\"value\":3,\"unit\":\"A\"}",
        ",\"max\":{\"value\":3,\"unit\":\"A\"}"
    };
    for (size_t i = 0U; i < sizeof conflicts / sizeof conflicts[0]; ++i) {
        expect_trace_conflict(state, conflicts[i]);
    }
}

static const char UNIT_LIMITS_OK[] =
    "{\"min\":{\"value\":4.75,\"unit\":\"V\"},"
    "\"max\":{\"value\":5.25,\"unit\":\"V\"}}";
static const char UNIT_CONDITION_OK[] =
    "{\"name\":\"input\",\"min\":1,\"max\":2,\"unit\":\"V\"}";

static bool build_unit_document(char *out, size_t cap, size_t *len,
                                const char *limits, const char *conditions)
{
    if (out == NULL || len == NULL || limits == NULL || conditions == NULL
        || cap == 0U) {
        return false;
    }
    char requirement[2048] = {0};
    size_t used = 0U;
    bool ok = (bool)(
        append_text(requirement, sizeof requirement, &used,
                    "{\"id\":\"R-1\",\"sources\":[{\"reference\":"
                    "\"brief#x\"}],\"subject\":\"X\",\"measurement\":"
                    "\"voltage\",\"limits\":")
        && append_text(requirement, sizeof requirement, &used, limits)
        && append_text(requirement, sizeof requirement, &used,
                       ",\"operating_points\":[{\"point\":\"nominal\","
                       "\"conditions\":[")
        && append_text(requirement, sizeof requirement, &used, conditions)
        && append_text(requirement, sizeof requirement, &used,
                       "]}],\"verification\":[{\"name\":\"v\","
                       "\"kind\":\"bench\",\"required_at\":"
                       "[\"schematic\"]}],\"mandatory\":false}"));
    if (!ok) {
        return false;
    }
    return build_document(out, cap, len, requirement, NULL);
}

static void expect_unit_status(TestState *state, const char *limits,
                               const char *conditions,
                               CpRequirementsLoadStatus expected,
                               const char *label)
{
    char json[4096] = {0};
    size_t len = 0U;
    bool built = build_unit_document(json, sizeof json, &len, limits,
                                     conditions);
    check_cond(state, built ? 1 : 0, "unit document builds");
    expect_status(state, json, expected, label);
}

typedef struct {
    const char *limits;
    const char *conditions;
    CpRequirementsLoadStatus expected;
    const char *label;
} UnitCase;

static void run_unit_cases(TestState *state, const UnitCase *cases,
                           size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        expect_unit_status(state, cases[i].limits, cases[i].conditions,
                           cases[i].expected, cases[i].label);
    }
}

static void test_limit_unit_controls(TestState *state)
{
    static const UnitCase cases[] = {
        {"{\"min\":4.75,\"max\":5.25,\"unit\":\"V\"}",
         UNIT_CONDITION_OK, CP_REQ_LOAD_OK,
         "limit scalar bounds with parent unit load"},
        {"{\"unit\":\"V\",\"min\":4.75,\"max\":5.25}",
         UNIT_CONDITION_OK, CP_REQ_LOAD_OK,
         "limit scalar bounds with unit-first permutation load"},
        {"{\"unit\":\"V\",\"min\":{\"value\":4.75,\"unit\":\"V\"},"
         "\"max\":5.25}", UNIT_CONDITION_OK, CP_REQ_LOAD_OK,
         "limit matching parent and object min load"},
        {"{\"unit\":\"V\",\"min\":4.75,"
         "\"max\":{\"value\":5.25,\"unit\":\"V\"}}",
         UNIT_CONDITION_OK, CP_REQ_LOAD_OK,
         "limit matching parent and object max load"},
        {"{\"unit\":\"V\",\"min\":{\"value\":4.75,\"unit\":\"V\"},"
         "\"max\":{\"value\":5.25,\"unit\":\"V\"}}",
         UNIT_CONDITION_OK, CP_REQ_LOAD_OK,
         "limit matching parent and object bounds load"},
        {"{\"min\":{\"value\":4.75,\"unit\":\"V\"},"
         "\"max\":{\"value\":5250,\"unit\":\"mV\"}}",
         UNIT_CONDITION_OK, CP_REQ_LOAD_OK,
         "limit compatible scaled units load"}
    };
    run_unit_cases(state, cases, sizeof cases / sizeof cases[0]);
}

static void test_limit_unit_values(TestState *state)
{
    CpRequirementsDocument document;
    char json[4096] = {0};
    size_t len = 0U;
    bool built = build_unit_document(
        json, sizeof json, &len,
        "{\"unit\":\"V\",\"min\":4.75,"
        "\"max\":{\"value\":5.25,\"unit\":\"V\"}}",
        UNIT_CONDITION_OK);
    check_cond(state, built ? 1 : 0, "limit mixed parent control builds");
    set_sentinel(&document);
    check_cond(state, built && cp_requirements_load(json, len, &document)
               == CP_REQ_LOAD_OK
               && quantity_is(document.requirements.requirements[0].limits.min,
                              INT64_C(4750000), CP_UNIT_V)
               && quantity_is(document.requirements.requirements[0].limits.max,
                              INT64_C(5250000), CP_UNIT_V) ? 1 : 0,
               "limit mixed parent scalar and object values preserved");
    built = build_unit_document(
        json, sizeof json, &len,
        "{\"min\":{\"value\":4.75,\"unit\":\"V\"},"
        "\"max\":{\"value\":5250,\"unit\":\"mV\"}}",
        UNIT_CONDITION_OK);
    check_cond(state, built ? 1 : 0, "limit scaled control builds");
    set_sentinel(&document);
    check_cond(state, built && cp_requirements_load(json, len, &document)
               == CP_REQ_LOAD_OK
               && quantity_is(document.requirements.requirements[0].limits.min,
                              INT64_C(4750000), CP_UNIT_V)
               && quantity_is(document.requirements.requirements[0].limits.max,
                              INT64_C(5250000000), CP_UNIT_MV) ? 1 : 0,
               "limit compatible scaled units preserved");
}

static void test_limit_unit_rejections(TestState *state)
{
    static const UnitCase cases[] = {
        {"{\"unit\":\"V\"}", UNIT_CONDITION_OK,
         CP_REQ_LOAD_MISSING_INFORMATION, "limit rejected unit with no bounds"},
        {"{\"unit\":\"V\",\"min\":{\"value\":4750,\"unit\":\"mV\"},"
         "\"max\":{\"value\":5.25,\"unit\":\"V\"}}", UNIT_CONDITION_OK,
         CP_REQ_LOAD_INVALID_VALUE,
         "limit rejected parent conflict with object unit"},
        {"{\"min\":{\"value\":4750,\"unit\":\"mV\"},"
         "\"max\":{\"value\":5.25,\"unit\":\"V\"},\"unit\":\"V\"}",
         UNIT_CONDITION_OK, CP_REQ_LOAD_INVALID_VALUE,
         "limit rejected parent conflict with unit-last permutation"},
        {"{\"unit\":\"V\",\"min\":4.75,"
         "\"max\":{\"value\":5250,\"unit\":\"mV\"}}", UNIT_CONDITION_OK,
         CP_REQ_LOAD_INVALID_VALUE,
         "limit rejected scalar parent conflict with object max"},
        {"{\"unit\":\"A\",\"min\":{\"value\":4.75,\"unit\":\"V\"},"
         "\"max\":{\"value\":5.25,\"unit\":\"V\"}}", UNIT_CONDITION_OK,
         CP_REQ_LOAD_INVALID_VALUE,
         "limit rejected parent conflict across dimensions"}
    };
    run_unit_cases(state, cases, sizeof cases / sizeof cases[0]);
}

static void test_condition_unit_controls(TestState *state)
{
    static const UnitCase cases[] = {
        {UNIT_LIMITS_OK,
         "{\"name\":\"input\",\"min\":1,\"max\":2,\"unit\":\"V\"}",
         CP_REQ_LOAD_OK, "condition scalar bounds with parent unit load"},
        {UNIT_LIMITS_OK,
         "{\"name\":\"input\",\"unit\":\"V\",\"min\":1,\"max\":2}",
         CP_REQ_LOAD_OK,
         "condition scalar bounds with unit-first permutation load"},
        {UNIT_LIMITS_OK,
         "{\"name\":\"input\",\"min\":{\"value\":1,\"unit\":\"V\"},"
         "\"max\":{\"value\":2,\"unit\":\"V\"},\"unit\":\"V\"}",
         CP_REQ_LOAD_OK, "condition matching parent and object bounds load"},
        {UNIT_LIMITS_OK,
         "{\"name\":\"input\",\"value\":2,\"unit\":\"V\"}",
         CP_REQ_LOAD_OK, "condition scalar value with parent unit load"},
        {UNIT_LIMITS_OK,
         "{\"name\":\"input\",\"unit\":\"V\","
         "\"value\":{\"value\":2,\"unit\":\"V\"}}",
         CP_REQ_LOAD_OK, "condition value object matching parent unit load"},
        {UNIT_LIMITS_OK,
         "{\"name\":\"input\",\"unit\":\"V\",\"min\":1,"
         "\"max\":{\"value\":2,\"unit\":\"V\"}}",
         CP_REQ_LOAD_OK, "condition mixed scalar and matching object load"}
    };
    run_unit_cases(state, cases, sizeof cases / sizeof cases[0]);
}

static void test_condition_unit_value(TestState *state)
{
    CpRequirementsDocument document;
    char json[4096] = {0};
    size_t len = 0U;
    bool built = build_unit_document(
        json, sizeof json, &len, UNIT_LIMITS_OK,
        "{\"name\":\"input\",\"unit\":\"V\","
        "\"value\":{\"value\":2,\"unit\":\"V\"}}");
    check_cond(state, built ? 1 : 0, "condition single value control builds");
    set_sentinel(&document);
    check_cond(state, built && cp_requirements_load(json, len, &document)
               == CP_REQ_LOAD_OK
               && condition_is(&document.requirements.requirements[0]
                                    .cases[0].conditions[0],
                               "input", INT64_C(2000000),
                               INT64_C(2000000), CP_UNIT_V) ? 1 : 0,
               "condition single value object preserved");
}

static void test_condition_unit_rejections(TestState *state)
{
    static const UnitCase cases[] = {
        {UNIT_LIMITS_OK,
         "{\"name\":\"input\",\"min\":{\"value\":1,\"unit\":\"A\"},"
         "\"max\":{\"value\":2,\"unit\":\"A\"},\"unit\":\"mA\"}",
         CP_REQ_LOAD_INVALID_VALUE,
         "condition rejected parent conflict with object unit"},
        {UNIT_LIMITS_OK,
         "{\"name\":\"input\",\"unit\":\"mA\","
         "\"min\":{\"value\":1,\"unit\":\"A\"},"
         "\"max\":{\"value\":2,\"unit\":\"A\"}}",
         CP_REQ_LOAD_INVALID_VALUE,
         "condition rejected parent conflict with unit-first permutation"},
        {UNIT_LIMITS_OK,
         "{\"name\":\"input\",\"unit\":\"A\",\"min\":1,"
         "\"max\":{\"value\":2,\"unit\":\"mA\"}}",
         CP_REQ_LOAD_INVALID_VALUE,
         "condition rejected scalar parent conflict with object max"},
        {UNIT_LIMITS_OK, "{\"name\":\"input\",\"unit\":\"V\"}",
         CP_REQ_LOAD_MISSING_INFORMATION,
         "condition rejected unit with no bounds"},
        {UNIT_LIMITS_OK,
         "{\"name\":\"mode\",\"kind\":\"load_mode\","
         "\"mode\":\"continuous\",\"unit\":\"V\"}",
         CP_REQ_LOAD_INVALID_VALUE,
         "load-mode condition rejected with unit"},
        {UNIT_LIMITS_OK,
         "{\"name\":\"input\",\"value\":{\"value\":2,\"unit\":\"A\"},"
         "\"unit\":\"mA\"}", CP_REQ_LOAD_INVALID_VALUE,
         "condition rejected single value parent conflict"}
    };
    run_unit_cases(state, cases, sizeof cases / sizeof cases[0]);
}

static void test_trace_quantity_rules(TestState *state)
{
    test_trace_quantity_controls(state);
    test_trace_scalar_and_absent_controls(state);
    test_trace_quantity_rejections(state);
    test_trace_unit_rejections(state);
    test_trace_omissions(state);
}

static void test_unit_resolution_rules(TestState *state)
{
    test_limit_unit_controls(state);
    test_limit_unit_values(state);
    test_limit_unit_rejections(state);
    test_condition_unit_controls(state);
    test_condition_unit_value(state);
    test_condition_unit_rejections(state);
}

static void check_ambiguous_fields(TestState *state,
                                   const CpRequirement *requirement)
{
    check_cond(state, strcmp(requirement->id, "PWR-01") == 0
               && requirement->source_count == 2U
               && strcmp(requirement->sources[0].reference,
                         "brief#output") == 0
               && strcmp(requirement->sources[0].excerpt,
                         "The 24 V input supply shall produce 5 V for the panel controller.")
                    == 0
               && strcmp(requirement->sources[1].reference,
                         "brief#load") == 0
               && strcmp(requirement->sources[1].excerpt,
                         "The supply shall deliver 2 A.") == 0
               && strcmp(requirement->subject, "+5V") == 0
               && requirement->measurement
                    == CP_MEASUREMENT_STEADY_STATE_VOLTAGE
               && requirement->mandatory ? 1 : 0,
               "ambiguous fixture identity and sources decoded");
    check_cond(state, requirement->limits.has_min
               && requirement->limits.has_max
               && quantity_is(requirement->limits.min,
                              INT64_C(4750000), CP_UNIT_V)
               && quantity_is(requirement->limits.max,
                              INT64_C(5250000), CP_UNIT_V) ? 1 : 0,
               "ambiguous fixture voltage limits decoded exactly");
}

static void check_ambiguous_conditions(TestState *state,
                                       const CpRequirement *requirement)
{
    check_cond(state, requirement->case_count == 1U
               && requirement->cases[0].point == CP_OPERATING_NOMINAL
               && requirement->cases[0].condition_count == 3U
               && condition_is(&requirement->cases[0].conditions[0],
                               "input", INT64_C(24000000),
                               INT64_C(24000000), CP_UNIT_V)
               && condition_is(&requirement->cases[0].conditions[1],
                               "load", INT64_C(2000000),
                               INT64_C(2000000), CP_UNIT_A)
               && condition_is(&requirement->cases[0].conditions[2],
                               "ambient", INT64_C(25000000),
                               INT64_C(25000000), CP_UNIT_DEGC) ? 1 : 0,
               "ambiguous fixture conditions decoded");
    check_cond(state, requirement->verification_count == 2U
               && strcmp(requirement->verifications[0].name,
                         "ngspice:dc-load") == 0
               && requirement->verifications[0].kind
                    == CP_VERIFICATION_SIMULATION
               && requirement->verifications[0].stages
                    == (unsigned)CP_STAGE_SCHEMATIC
               && strcmp(requirement->verifications[1].name,
                         "bench:dc-load") == 0
               && requirement->verifications[1].kind == CP_VERIFICATION_BENCH
               && requirement->verifications[1].stages
                    == (unsigned)CP_STAGE_PRODUCTION ? 1 : 0,
               "ambiguous fixture verification stages decoded");
}

static void check_ambiguous_question(TestState *state,
                                     const CpRequirement *requirement)
{
    CpQuestionList questions;
    check_cond(state, cp_requirement_questions(requirement, &questions)
               && questions.count == 1U && !questions.truncated
               && questions.items[0].kind
                    == CP_QUESTION_AMBIGUOUS_LOAD_MODE
               && strcmp(questions.items[0].requirement_id, "PWR-01") == 0
               && strcmp(questions.items[0].source_reference,
                         "brief#load") == 0
               && strcmp(questions.items[0].source_excerpt,
                         "The supply shall deliver 2 A.") == 0
               && strcmp(questions.items[0].subject, "+5V") == 0
               && questions.items[0].point == CP_OPERATING_NOMINAL
               && strcmp(questions.items[0].condition_name, "load") == 0
               && quantity_is(questions.items[0].min, INT64_C(2000000),
                              CP_UNIT_A)
               && quantity_is(questions.items[0].max, INT64_C(2000000),
                              CP_UNIT_A)
               && strcmp(questions.items[0].prompt,
                         "PWR-01 (brief#load): is the 2 A load continuous or peak?")
                    == 0 ? 1 : 0,
               "ambiguous fixture produces documented question");
    CpRequirementResult result;
    CpMeasuredPoint point = {CP_OPERATING_NOMINAL,
                             {INT64_C(5000000), CP_UNIT_V}};
    check_cond(state, cp_requirement_evaluate(requirement, &point, 1U,
                                              &result)
               && result.state == CP_EVIDENCE_NOT_CHECKED
               && result.reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE ? 1 : 0,
               "ambiguous fixture evaluation is NOT CHECKED");
}

static void test_ambiguous_fixture(TestState *state, const char *json,
                                   size_t len)
{
    CpRequirementsDocument document;
    set_sentinel(&document);
    check_cond(state, cp_requirements_load(json, len, &document)
               == CP_REQ_LOAD_OK ? 1 : 0,
               "ambiguous fixture loads");
    check_cond(state, document.has_brief
               && strcmp(document.brief, "fixtures/requirements/brief.md") == 0
               ? 1 : 0, "ambiguous fixture brief path decoded");
    check_cond(state, document.requirements.requirement_count == 1U
               && document.resolution_count == 0U ? 1 : 0,
               "ambiguous fixture counts");
    if (document.requirements.requirement_count != 1U) {
        return;
    }
    const CpRequirement *requirement =
        &document.requirements.requirements[0];
    check_ambiguous_fields(state, requirement);
    check_ambiguous_conditions(state, requirement);
    CpRequirementReport report;
    check_cond(state, !cp_requirement_validate_one(requirement, &report)
               && report.count == 1U && report.items[0].issue
                    == CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE ? 1 : 0,
               "ambiguous fixture is valid except ambiguous load mode");
    check_ambiguous_question(state, requirement);
}

static void check_resolved_cases(TestState *state,
                                 const CpRequirement *requirement)
{
    check_cond(state, requirement->case_count == 3U
               && requirement->cases[0].point == CP_OPERATING_NOMINAL
               && requirement->cases[1].point == CP_OPERATING_WORST_CASE
               && requirement->cases[2].point == CP_OPERATING_TRANSIENT
               ? 1 : 0, "resolved fixture operating points decoded");
    check_cond(state, requirement->cases[0].condition_count == 4U
               && condition_is(&requirement->cases[0].conditions[0],
                               "input", INT64_C(24000000),
                               INT64_C(24000000), CP_UNIT_V)
               && condition_is(&requirement->cases[0].conditions[1],
                               "load", INT64_C(2000000),
                               INT64_C(2000000), CP_UNIT_A)
               && condition_is(&requirement->cases[0].conditions[2],
                               "ambient", INT64_C(25000000),
                               INT64_C(25000000), CP_UNIT_DEGC)
               && requirement->cases[0].conditions[3].kind
                    == CP_CONDITION_LOAD_MODE
               && strcmp(requirement->cases[0].conditions[3].name,
                         "load_mode") == 0
               && requirement->cases[0].conditions[3].load_mode
                    == CP_LOAD_MODE_CONTINUOUS ? 1 : 0,
               "resolved nominal case decoded");
    check_cond(state, requirement->cases[1].condition_count == 4U
               && condition_is(&requirement->cases[1].conditions[0],
                               "input", INT64_C(22000000),
                               INT64_C(26000000), CP_UNIT_V)
               && condition_is(&requirement->cases[1].conditions[1],
                               "load", INT64_C(2500000),
                               INT64_C(2500000), CP_UNIT_A)
               && condition_is(&requirement->cases[1].conditions[2],
                               "ambient", INT64_C(85000000),
                               INT64_C(85000000), CP_UNIT_DEGC)
               && requirement->cases[1].conditions[3].load_mode
                    == CP_LOAD_MODE_CONTINUOUS ? 1 : 0,
               "resolved worst-case decoded");
    check_cond(state, requirement->cases[2].condition_count == 4U
               && condition_is(&requirement->cases[2].conditions[0],
                               "input", INT64_C(24000000),
                               INT64_C(24000000), CP_UNIT_V)
               && condition_is(&requirement->cases[2].conditions[1],
                               "load", INT64_C(3000000),
                               INT64_C(3000000), CP_UNIT_A)
               && condition_is(&requirement->cases[2].conditions[2],
                               "ambient", INT64_C(25000000),
                               INT64_C(25000000), CP_UNIT_DEGC)
               && requirement->cases[2].conditions[3].load_mode
                    == CP_LOAD_MODE_PEAK ? 1 : 0,
               "resolved transient decoded");
}

static void check_resolved_trace(TestState *state,
                                 const CpResolutionTrace *trace,
                                 const CpRequirement *requirement)
{
    check_cond(state, strcmp(trace->requirement_id, "PWR-01") == 0
               && strcmp(trace->source_reference, "brief#load") == 0
               && strcmp(trace->source_excerpt,
                         "The supply shall deliver 2 A.") == 0
               && strcmp(trace->subject, "+5V") == 0
               && trace->point == CP_OPERATING_NOMINAL
               && strcmp(trace->condition_name, "load") == 0
               && quantity_is(trace->min, INT64_C(2000000), CP_UNIT_A)
               && quantity_is(trace->max, INT64_C(2000000), CP_UNIT_A)
               && trace->resolved_mode == CP_LOAD_MODE_CONTINUOUS
               && strcmp(trace->resolution_source, "engineer:review-1") == 0
               ? 1 : 0,
               "resolved trace decoded exactly");
    check_cond(state, requirement->source_count == 2U
               && strcmp(requirement->sources[0].reference,
                         "brief#output") == 0
               && strcmp(requirement->sources[1].reference,
                         "brief#load") == 0 ? 1 : 0,
               "resolved trace keeps original sources");
}

static void check_resolved_evaluation(TestState *state,
                                      const CpRequirement *requirement)
{
    CpMeasuredPoint points[3] = {
        {CP_OPERATING_NOMINAL, {INT64_C(5000000), CP_UNIT_V}},
        {CP_OPERATING_WORST_CASE, {INT64_C(5400000), CP_UNIT_V}},
        {CP_OPERATING_TRANSIENT, {INT64_C(5100000), CP_UNIT_V}}
    };
    CpRequirementResult result;
    check_cond(state, cp_requirement_evaluate(requirement, points, 3U,
                                              &result)
               && result.state == CP_EVIDENCE_FAIL
               && result.reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && result.cases[0].state == CP_EVIDENCE_PASS
               && result.cases[1].state == CP_EVIDENCE_FAIL
               && result.cases[2].state == CP_EVIDENCE_PASS ? 1 : 0,
               "decoded three cases evaluate independently");
}

static void test_resolved_fixture(TestState *state, const char *json,
                                  size_t len)
{
    CpRequirementsDocument document;
    set_sentinel(&document);
    check_cond(state, cp_requirements_load(json, len, &document)
               == CP_REQ_LOAD_OK ? 1 : 0,
               "resolved fixture loads");
    check_cond(state, document.has_brief
               && strcmp(document.brief, "fixtures/requirements/brief.md") == 0
               && document.requirements.requirement_count == 1U
               && document.resolution_count == 1U ? 1 : 0,
               "resolved fixture counts");
    if (document.requirements.requirement_count != 1U
        || document.resolution_count != 1U) {
        return;
    }
    const CpRequirement *requirement =
        &document.requirements.requirements[0];
    check_resolved_cases(state, requirement);
    CpRequirementReport report;
    check_cond(state, cp_requirement_validate_one(requirement, &report)
               && report.ok && report.count == 0U ? 1 : 0,
               "resolved requirement validates");
    CpQuestionList questions;
    check_cond(state, cp_requirement_questions(requirement, &questions)
               && questions.count == 0U && !questions.truncated ? 1 : 0,
               "resolved requirement has no open question");
    check_resolved_trace(state, &document.resolutions[0], requirement);
    check_resolved_evaluation(state, requirement);
}

static void test_partial_fixture(TestState *state, const char *json,
                                 size_t len)
{
    CpRequirementsDocument document;
    set_sentinel(&document);
    check_cond(state, cp_requirements_load(json, len, &document)
               == CP_REQ_LOAD_OK ? 1 : 0,
               "partial fixture loads");
    check_cond(state, document.has_brief
               && strcmp(document.brief, "fixtures/requirements/brief.md") == 0
               && document.requirements.requirement_count == 1U
               && document.resolution_count == 0U ? 1 : 0,
               "partial fixture counts");
    if (document.requirements.requirement_count != 1U) {
        return;
    }
    const CpRequirement *requirement =
        &document.requirements.requirements[0];
    check_cond(state, requirement->case_count == 2U
               && requirement->cases[0].point == CP_OPERATING_NOMINAL
               && requirement->cases[1].point == CP_OPERATING_TRANSIENT
               && requirement->cases[0].condition_count == 4U
               && requirement->cases[0].conditions[3].load_mode
                    == CP_LOAD_MODE_CONTINUOUS
               && requirement->cases[1].condition_count == 3U ? 1 : 0,
               "partial fixture cases decoded");
    CpRequirementReport report;
    check_cond(state, !cp_requirement_validate_one(requirement, &report)
               && report.count == 1U
               && report.items[0].issue == CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE
               && report.items[0].requirement_index == 0U ? 1 : 0,
               "partial fixture keeps ambiguity");
    CpQuestionList questions;
    check_cond(state, cp_requirement_questions(requirement, &questions)
               && questions.count == 1U && !questions.truncated
               && questions.items[0].point == CP_OPERATING_TRANSIENT
               && strcmp(questions.items[0].source_reference,
                         "brief#load") == 0
               && strcmp(questions.items[0].prompt,
                         "PWR-01 (brief#load): is the 2 A load continuous or peak?")
                    == 0 ? 1 : 0,
               "partial fixture reports transient question");
    CpMeasuredPoint point = {CP_OPERATING_NOMINAL,
                             {INT64_C(5400000), CP_UNIT_V}};
    CpRequirementResult result;
    check_cond(state, cp_requirement_evaluate(requirement, &point, 1U,
                                              &result)
               && result.state == CP_EVIDENCE_FAIL
               && result.reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && result.cases[0].state == CP_EVIDENCE_FAIL
               && result.cases[1].state == CP_EVIDENCE_NOT_CHECKED
               && result.cases[1].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE ? 1 : 0,
               "partial fixture evaluation keeps fail beside ambiguity");
}

static void test_ambiguous_fixture_resolution(TestState *state,
                                              const char *json, size_t len)
{
    CpRequirementsDocument document;
    cp_requirements_document_init(&document);
    check_cond(state, cp_requirements_load(json, len, &document)
               == CP_REQ_LOAD_OK ? 1 : 0,
               "ambiguous fixture reloads for resolution");
    if (document.requirements.requirement_count != 1U) {
        return;
    }
    CpRequirement *requirement = &document.requirements.requirements[0];
    CpRequirementReport report;
    CpResolutionTrace trace;
    check_cond(state, cp_requirement_resolve_load_mode(
                          requirement, CP_OPERATING_NOMINAL,
                          CP_LOAD_MODE_CONTINUOUS, "engineer:review-1",
                          &report, &trace)
               && report.ok && cp_requirement_validate_one(requirement, &report)
               && report.ok ? 1 : 0,
               "ambiguous fixture resolves to valid requirement");
    check_cond(state, strcmp(trace.requirement_id, "PWR-01") == 0
               && strcmp(trace.source_reference, "brief#load") == 0
               && strcmp(trace.source_excerpt,
                         "The supply shall deliver 2 A.") == 0
               && strcmp(trace.subject, "+5V") == 0
               && trace.point == CP_OPERATING_NOMINAL
               && strcmp(trace.condition_name, "load") == 0
               && quantity_is(trace.min, INT64_C(2000000), CP_UNIT_A)
               && quantity_is(trace.max, INT64_C(2000000), CP_UNIT_A)
               && trace.resolved_mode == CP_LOAD_MODE_CONTINUOUS
               && strcmp(trace.resolution_source, "engineer:review-1") == 0
               ? 1 : 0, "fixture resolution trace matches question");
    check_cond(state, requirement->source_count == 2U
               && strcmp(requirement->sources[0].reference,
                         "brief#output") == 0
               && strcmp(requirement->sources[1].reference,
                         "brief#load") == 0
               && requirement->cases[0].condition_count == 4U
               && requirement->cases[0].conditions[3].load_mode
                    == CP_LOAD_MODE_CONTINUOUS ? 1 : 0,
               "fixture resolution keeps sources and updates case");
}

static void test_units_and_quantity_forms(TestState *state)
{
    static const char REQUIREMENT[] =
        "{\"id\":\"U-1\","
        "\"sources\":[{\"reference\":\"brief#x\"}],"
        "\"subject\":\"X\","
        "\"measurement\":\"voltage\","
        "\"limits\":{\"min\":{\"value\":4.7500000,\"unit\":\"V\"},"
        "\"max\":5.25,\"unit\":\"V\"},"
        "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":["
        "{\"name\":\"input\",\"value\":24,\"unit\":\"V\"},"
        "{\"name\":\"load\",\"min\":{\"value\":1e0,\"unit\":\"A\"},"
        "\"max\":{\"value\":2500e-3,\"unit\":\"A\"}},"
        "{\"name\":\"ambient\",\"min\":-40,\"max\":85,\"unit\":\"degC\"},"
        "{\"name\":\"load_mode\",\"kind\":\"load_mode\",\"mode\":\"peak\"}]}],"
        "\"verification\":[{\"name\":\"calc:1\",\"kind\":\"calculation\","
        "\"required_at\":[\"schematic\",\"production\"]}],"
        "\"mandatory\":false}";
    char json[4096] = {0};
    size_t len = 0U;
    check_cond(state, build_document(json, sizeof json, &len, REQUIREMENT,
                                     NULL) ? 1 : 0,
               "quantity forms document builds");
    CpRequirementsDocument document;
    set_sentinel(&document);
    CpRequirementsLoadStatus status = cp_requirements_load(json, len,
                                                           &document);
    check_cond(state, status == CP_REQ_LOAD_OK ? 1 : 0,
               "quantity forms document loads");
    if (status != CP_REQ_LOAD_OK) {
        return;
    }
    const CpRequirement *requirement =
        &document.requirements.requirements[0];
    check_cond(state, quantity_is(requirement->limits.min,
                                  INT64_C(4750000), CP_UNIT_V)
               && quantity_is(requirement->limits.max,
                              INT64_C(5250000), CP_UNIT_V)
               && condition_is(&requirement->cases[0].conditions[0],
                               "input", INT64_C(24000000),
                               INT64_C(24000000), CP_UNIT_V)
               && condition_is(&requirement->cases[0].conditions[1],
                               "load", INT64_C(1000000),
                               INT64_C(2500000), CP_UNIT_A)
               && condition_is(&requirement->cases[0].conditions[2],
                               "ambient", INT64_C(-40000000),
                               INT64_C(85000000), CP_UNIT_DEGC)
               && requirement->cases[0].conditions[3].load_mode
                    == CP_LOAD_MODE_PEAK ? 1 : 0,
               "scalar, object and exponent quantities decode exactly");
    check_cond(state, requirement->verifications[0].stages
               == ((unsigned)CP_STAGE_SCHEMATIC
                   | (unsigned)CP_STAGE_PRODUCTION)
               && !requirement->mandatory
               && strcmp(requirement->sources[0].excerpt, "") == 0 ? 1 : 0,
               "stages, optional excerpt and mandatory decoded");
    CpRequirementReport report;
    check_cond(state, cp_requirement_validate_one(requirement, &report)
               && report.ok ? 1 : 0, "quantity forms validate");
}

static void test_millivolt_units(TestState *state)
{
    static const char REQUIREMENT[] =
        "{\"id\":\"MV-1\",\"sources\":[{\"reference\":\"brief#x\"}],"
        "\"subject\":\"X\",\"measurement\":\"voltage\","
        "\"limits\":{\"min\":{\"value\":4750,\"unit\":\"mV\"},"
        "\"max\":{\"value\":5250,\"unit\":\"mV\"}},"
        "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":["
        "{\"name\":\"load_mode\",\"kind\":\"load_mode\","
        "\"mode\":\"continuous\"}]}],"
        "\"verification\":[{\"name\":\"v\",\"kind\":\"bench\","
        "\"required_at\":[\"schematic\"]}],\"mandatory\":false}";
    char json[2048] = {0};
    size_t len = 0U;
    check_cond(state, build_document(json, sizeof json, &len, REQUIREMENT,
                                     NULL) ? 1 : 0,
               "millivolt document builds");
    CpRequirementsDocument doc;
    set_sentinel(&doc);
    check_cond(state, cp_requirements_load(json, len, &doc) == CP_REQ_LOAD_OK
               && doc.requirements.requirement_count == 1U
               && quantity_is(doc.requirements.requirements[0].limits.min,
                              INT64_C(4750000000), CP_UNIT_MV)
               && quantity_is(doc.requirements.requirements[0].limits.max,
                              INT64_C(5250000000), CP_UNIT_MV)
               ? 1 : 0,
               "millivolt units preserve stated unit and micro value");
    CpRequirementReport report;
    CpMeasuredPoint point = {CP_OPERATING_NOMINAL,
                             {INT64_C(5000000), CP_UNIT_V}};
    CpRequirementResult result;
    check_cond(state, cp_requirement_validate_one(
                    &doc.requirements.requirements[0], &report)
               && report.ok
               && cp_requirement_evaluate(&doc.requirements.requirements[0],
                                          &point, 1U, &result)
               && result.state == CP_EVIDENCE_PASS ? 1 : 0,
               "millivolt limits compare with volt measurement");
}

static CpRequirementsLoadStatus load_number_doc(TestState *state,
                                                const char *literal,
                                                const char *unit,
                                                CpRequirementsDocument *doc)
{
    char requirement[1024] = {0};
    size_t used = 0U;
    bool ok = (bool)(
        append_text(requirement, sizeof requirement, &used,
                    "{\"id\":\"N-1\",\"sources\":[{\"reference\":"
                    "\"brief#x\"}],\"subject\":\"X\",\"measurement\":"
                    "\"voltage\",\"limits\":{\"min\":{\"value\":")
        && append_text(requirement, sizeof requirement, &used, literal)
        && append_text(requirement, sizeof requirement, &used,
                       ",\"unit\":\"")
        && append_text(requirement, sizeof requirement, &used, unit)
        && append_text(requirement, sizeof requirement, &used,
                       "\"}},\"operating_points\":[{\"point\":\"nominal\","
                       "\"conditions\":[{\"name\":\"load_mode\","
                       "\"kind\":\"load_mode\",\"mode\":\"continuous\"}]}],"
                       "\"verification\":[{\"name\":\"v\","
                       "\"kind\":\"bench\",\"required_at\":["
                       "\"schematic\"]}],\"mandatory\":false}"));
    if (!ok) {
        check_cond(state, 0, "number document formats");
        return CP_REQ_LOAD_INVALID_ARGUMENT;
    }
    char json[2048] = {0};
    size_t len = 0U;
    if (!build_document(json, sizeof json, &len, requirement, NULL)) {
        check_cond(state, 0, "number document builds");
        return CP_REQ_LOAD_INVALID_ARGUMENT;
    }
    return cp_requirements_load(json, len, doc);
}

static void test_number_boundaries(TestState *state)
{
    static const struct {
        const char *literal;
        const char *unit;
        CpRequirementsLoadStatus status;
        int64_t value_micro;
    } cases[] = {
        {"4.7500000", "V", CP_REQ_LOAD_OK, INT64_C(4750000)},
        {"0.0000000", "uV", CP_REQ_LOAD_OK, 0},
        {"-0", "uV", CP_REQ_LOAD_OK, 0},
        {"0e999999999999999999", "uV", CP_REQ_LOAD_OK, 0},
        {"1e-6", "uV", CP_REQ_LOAD_OK, 1},
        {"1e6", "uV", CP_REQ_LOAD_OK, INT64_C(1000000000000)},
        {"9223372036854.775807", "uV", CP_REQ_LOAD_OK, INT64_MAX},
        {"-9223372036854.775808", "uV", CP_REQ_LOAD_OK, INT64_MIN},
        {"9223372036854.775808", "uV", CP_REQ_LOAD_NUMBER_OVERFLOW, 0},
        {"-9223372036854.775809", "uV", CP_REQ_LOAD_NUMBER_OVERFLOW, 0},
        {"4.7500001", "V", CP_REQ_LOAD_NUMBER_PRECISION, 0},
        {"1e-7", "uV", CP_REQ_LOAD_NUMBER_PRECISION, 0},
        {"1e-30", "uV", CP_REQ_LOAD_NUMBER_PRECISION, 0},
        {"1e999999999999999999", "uV", CP_REQ_LOAD_NUMBER_OVERFLOW, 0}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpRequirementsDocument doc;
        set_sentinel(&doc);
        CpRequirementsLoadStatus status = load_number_doc(
            state, cases[i].literal, cases[i].unit, &doc);
        check_cond(state, status == cases[i].status ? 1 : 0,
                   "number boundary status matches");
        if (status == CP_REQ_LOAD_OK) {
            check_cond(state, doc.requirements.requirement_count == 1U
                       && doc.requirements.requirements[0].limits.has_min
                       && doc.requirements.requirements[0].limits.min.value_micro
                            == cases[i].value_micro
                       ? 1 : 0,
                       "number boundary value matches");
        } else {
            check_cond(state, document_is_empty(&doc) ? 1 : 0,
                       "number boundary failure clears document");
        }
    }
}

static void test_one_sided_limits(TestState *state)
{
    static const char REQUIREMENT[] =
        "{\"id\":\"L-1\",\"sources\":[{\"reference\":\"brief#x\"}],"
        "\"subject\":\"X\",\"measurement\":\"voltage\","
        "\"limits\":{\"max\":{\"value\":5.25,\"unit\":\"V\"}},"
        "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":["
        "{\"name\":\"load_mode\",\"kind\":\"load_mode\","
        "\"mode\":\"continuous\"}]}],"
        "\"verification\":[{\"name\":\"v\",\"kind\":\"bench\","
        "\"required_at\":[\"schematic\"]}],\"mandatory\":false}";
    char json[2048] = {0};
    size_t len = 0U;
    check_cond(state, build_document(json, sizeof json, &len, REQUIREMENT,
                                     NULL) ? 1 : 0,
               "max-only limit document builds");
    CpRequirementsDocument doc;
    set_sentinel(&doc);
    check_cond(state, cp_requirements_load(json, len, &doc) == CP_REQ_LOAD_OK
               && doc.requirements.requirement_count == 1U
               && !doc.requirements.requirements[0].limits.has_min
               && doc.requirements.requirements[0].limits.has_max
               && quantity_is(doc.requirements.requirements[0].limits.max,
                              INT64_C(5250000), CP_UNIT_V)
               && doc.requirements.requirements[0].limits.min.unit
                    == CP_UNIT_NONE ? 1 : 0,
               "max-only limit decodes with absent min");
}

static void test_invalid_documents(TestState *state)
{
    expect_status(state, "{\"schema\":\"copperline.requirements/1\","
                  "\"schema\":\"copperline.requirements/1\"}",
                  CP_REQ_LOAD_DUPLICATE_KEY, "duplicate top-level key");
    expect_status(state, "{\"schema\":\"copperline.requirements/1\","
                  "\"requirements\":[],\"\\u0073chema\":"
                  "\"copperline.requirements/1\"}",
                  CP_REQ_LOAD_DUPLICATE_KEY, "escaped duplicate key");
    expect_status(state, "{\"extra\":1}", CP_REQ_LOAD_UNKNOWN_FIELD,
                  "unknown top-level field");
    expect_status(state, "{\"schema\":\"bad\",\"requirements\":[]}",
                  CP_REQ_LOAD_INVALID_SCHEMA, "wrong schema version");
    expect_status(state, "{\"requirements\":[]}",
                  CP_REQ_LOAD_MISSING_INFORMATION, "missing schema");
    expect_status(state, "{\"schema\":\"copperline.requirements/1\"}",
                  CP_REQ_LOAD_MISSING_INFORMATION, "missing requirements array");
    expect_status(state, "{\"schema\":\"copperline.requirements/1\","
                  "\"requirements\":{}}", CP_REQ_LOAD_INVALID_VALUE,
                  "requirements wrong type");
    expect_status(state, "{\"schema\":\"copperline.requirements/1\","
                  "\"requirements\":[]}x", CP_REQ_LOAD_SYNTAX,
                  "trailing data rejected");
    expect_status(state, "{\"schema\":\"copperline.requirements/1\","
                  "\"requirements\":[}", CP_REQ_LOAD_SYNTAX,
                  "malformed array rejected");
    expect_status(state, "{\"schema\":\"copperline.requirements/1\","
                  "\"requirements\":[],\"brief\":\"\xFF\"}",
                  CP_REQ_LOAD_ENCODING, "invalid utf8 rejected");
    expect_status(state, "{\"schema\":\"copperline.requirements/1\","
                  "\"requirements\":[],\"brief\":\"\\uD800\"}",
                  CP_REQ_LOAD_ENCODING, "lone surrogate rejected");
    expect_status(state, "{\"schema\":\"copperline.requirements/1\","
                  "\"requirements\":[],\"\\u0000\":1}",
                  CP_REQ_LOAD_INVALID_VALUE, "embedded nul key rejected");
    expect_status(state, "{\"schema\":\"copperline.requirements/1\","
                  "\"requirements\":[],\"brief\":\"a\\u0000b\"}",
                  CP_REQ_LOAD_INVALID_VALUE, "embedded nul string rejected");
    {
        CpRequirementsDocument empty_doc;
        set_sentinel(&empty_doc);
        const char *empty = "{\"schema\":\"copperline.requirements/1\","
                            "\"requirements\":[]}";
        check_cond(state, cp_requirements_load(empty, strlen(empty),
                                               &empty_doc)
                   == CP_REQ_LOAD_OK && document_is_empty(&empty_doc) ? 1 : 0,
                   "empty requirements array accepted and clears old state");
    }
}

typedef struct {
    const char *json;
    CpRequirementsLoadStatus expected;
    const char *label;
} InvalidCase;

static void run_invalid_cases(TestState *state, const InvalidCase *cases,
                              size_t count)
{
    char json[4096] = {0};
    size_t len = 0U;
    for (size_t i = 0U; i < count; ++i) {
        check_cond(state, build_document(json, sizeof json, &len,
                                         cases[i].json, NULL) ? 1 : 0,
                   "invalid requirement document builds");
        expect_status(state, json, cases[i].expected, cases[i].label);
    }
}

static void test_invalid_requirement_keys(TestState *state)
{
    static const InvalidCase cases[] = {
        {"{\"id\":\"R-1\",\"id\":\"R-2\",\"sources\":[],"
         "\"subject\":\"X\",\"measurement\":\"voltage\","
         "\"limits\":{}, \"operating_points\":[],\"verification\":[]}",
         CP_REQ_LOAD_DUPLICATE_KEY, "duplicate requirement key"},
        {"{\"id\":\"R-1\",\"\\u0069d\":\"R-2\",\"sources\":[],"
         "\"subject\":\"X\",\"measurement\":\"voltage\","
         "\"limits\":{}, \"operating_points\":[],\"verification\":[]}",
         CP_REQ_LOAD_DUPLICATE_KEY, "escaped duplicate requirement key"},
        {"{\"id\":\"R-1\",\"sources\":[{\"reference\":\"brief#x\","
         "\"excerpt\":\"e\",\"extra\":1}],\"subject\":\"X\","
         "\"measurement\":\"voltage\",\"limits\":{},"
         "\"operating_points\":[],\"verification\":[]}",
         CP_REQ_LOAD_UNKNOWN_FIELD, "unknown source field"},
        {"{\"id\":\"R-1\",\"sources\":[],\"subject\":\"X\","
         "\"measurement\":\"voltage\",\"limits\":{\"min\":{"
         "\"value\":2,\"unit\":\"V\",\"extra\":1}},"
         "\"operating_points\":[],\"verification\":[]}",
         CP_REQ_LOAD_UNKNOWN_FIELD, "unknown limit field"},
        {"{\"id\":\"R-1\",\"sources\":[],\"subject\":\"X\","
         "\"measurement\":\"voltage\",\"limits\":{},"
         "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":["
         "{\"name\":\"load\",\"min\":2,\"max\":2,\"unit\":\"A\","
         "\"extra\":1}]}],\"verification\":[]}",
         CP_REQ_LOAD_UNKNOWN_FIELD, "unknown condition field"}
    };
    run_invalid_cases(state, cases, sizeof cases / sizeof cases[0]);
}

static void test_invalid_requirement_fields(TestState *state)
{
    static const InvalidCase cases[] = {
        {"{\"id\":\"R-1\",\"sources\":[{\"reference\":\"brief#x\"}],"
         "\"subject\":\"X\",\"measurement\":\"furlong\","
         "\"limits\":{},\"operating_points\":[],\"verification\":[]}",
         CP_REQ_LOAD_INVALID_VALUE, "unknown measurement"},
        {"{\"id\":\"R-1\",\"sources\":[{\"reference\":\"brief#x\"}],"
         "\"subject\":\"X\",\"measurement\":\"voltage\","
         "\"limits\":{\"min\":{\"value\":1,\"unit\":\"furlong\"}},"
         "\"operating_points\":[],\"verification\":[]}",
         CP_REQ_LOAD_INVALID_VALUE, "unsupported unit"},
        {"{\"id\":\"R-1\",\"sources\":[{\"reference\":\"brief#x\"}],"
         "\"subject\":\"X\",\"measurement\":\"voltage\","
         "\"limits\":{\"min\":1},\"operating_points\":[],"
         "\"verification\":[]}",
         CP_REQ_LOAD_MISSING_INFORMATION, "scalar limit without unit"},
        {"{\"id\":\"R-1\",\"sources\":[],\"subject\":\"X\","
         "\"measurement\":\"voltage\",\"limits\":{},"
         "\"operating_points\":[{\"point\":\"peak\",\"conditions\":[]}"
         "],\"verification\":[]}",
         CP_REQ_LOAD_INVALID_VALUE, "unknown operating point"},
        {"{\"id\":\"R-1\",\"sources\":[],\"subject\":\"X\","
         "\"measurement\":\"voltage\",\"limits\":{},"
         "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":["
         "{\"name\":\"load\",\"kind\":\"magic\",\"mode\":\"peak\"}]}],"
         "\"verification\":[]}",
         CP_REQ_LOAD_INVALID_VALUE, "unknown condition kind"}
    };
    run_invalid_cases(state, cases, sizeof cases / sizeof cases[0]);
}

static void test_invalid_requirement_modes(TestState *state)
{
    static const InvalidCase cases[] = {
        {"{\"id\":\"R-1\",\"sources\":[],\"subject\":\"X\","
         "\"measurement\":\"voltage\",\"limits\":{},"
         "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":["
         "{\"name\":\"load_mode\",\"kind\":\"load_mode\","
         "\"mode\":\"magic\"}]}],\"verification\":[]}",
         CP_REQ_LOAD_INVALID_VALUE, "unknown load mode"},
        {"{\"id\":\"R-1\",\"sources\":[],\"subject\":\"X\","
         "\"measurement\":\"voltage\",\"limits\":{},"
         "\"operating_points\":[],\"verification\":[{\"name\":\"v\","
         "\"kind\":\"magic\",\"required_at\":[\"schematic\"]}]}",
         CP_REQ_LOAD_INVALID_VALUE, "unknown verification kind"},
        {"{\"id\":\"R-1\",\"sources\":[],\"subject\":\"X\","
         "\"measurement\":\"voltage\",\"limits\":{},"
         "\"operating_points\":[],\"verification\":[{\"name\":\"v\","
         "\"kind\":\"bench\",\"required_at\":[\"prototype\"]}]}",
         CP_REQ_LOAD_INVALID_VALUE, "unknown approval stage"},
        {"{\"id\":\"R-1\",\"sources\":[],\"subject\":\"X\","
         "\"measurement\":\"voltage\",\"limits\":{},"
         "\"operating_points\":[],\"verification\":[{\"name\":\"v\","
         "\"kind\":\"bench\",\"required_at\":[\"production\","
         "\"schematic\",\"production\"]}]}",
         CP_REQ_LOAD_INVALID_VALUE, "duplicate approval stage"},
        {"{\"id\":\"R-1\",\"sources\":[],\"subject\":\"X\","
         "\"measurement\":\"voltage\",\"limits\":{},"
         "\"operating_points\":[],\"verification\":[{\"name\":\"v\","
         "\"required_at\":[\"schematic\"]}]}",
         CP_REQ_LOAD_MISSING_INFORMATION, "missing verification kind"},
        {"{\"id\":\"R-1\",\"sources\":[],\"subject\":\"X\","
         "\"measurement\":\"voltage\",\"limits\":{},"
         "\"operating_points\":[{\"conditions\":[{\"name\":\"load\","
         "\"min\":2,\"max\":2,\"unit\":\"A\"}]}],"
         "\"verification\":[]}",
         CP_REQ_LOAD_MISSING_INFORMATION, "missing operating point"}
    };
    run_invalid_cases(state, cases, sizeof cases / sizeof cases[0]);
}

static void test_invalid_requirement_numbers(TestState *state)
{
    static const InvalidCase cases[] = {
        {"{\"id\":\"R-1\",\"sources\":[{\"reference\":\"brief#x\"}],"
         "\"subject\":\"X\",\"measurement\":\"voltage\","
         "\"limits\":{\"min\":{\"value\":4.7500001,\"unit\":\"V\"}},"
         "\"operating_points\":[],\"verification\":[]}",
         CP_REQ_LOAD_NUMBER_PRECISION, "requirement excess precision"},
        {"{\"id\":\"R-1\",\"sources\":[],\"subject\":\"X\","
         "\"measurement\":\"voltage\",\"limits\":{\"min\":{"
         "\"value\":4.75e-7,\"unit\":\"V\"}},"
         "\"operating_points\":[],\"verification\":[]}",
         CP_REQ_LOAD_NUMBER_PRECISION, "exponent below micro precision"},
        {"{\"id\":\"R-1\",\"sources\":[],\"subject\":\"X\","
         "\"measurement\":\"voltage\",\"limits\":{\"min\":{"
         "\"value\":9223372036854.775808,\"unit\":\"V\"}},"
         "\"operating_points\":[],\"verification\":[]}",
         CP_REQ_LOAD_NUMBER_OVERFLOW, "requirement number overflow"},
        {"{\"id\":\"R-1\",\"sources\":[],\"subject\":\"X\","
         "\"measurement\":\"voltage\",\"limits\":{\"min\":1e30,"
         "\"unit\":\"V\"},\"operating_points\":[],"
         "\"verification\":[]}",
         CP_REQ_LOAD_NUMBER_OVERFLOW, "huge exponent overflow"},
        {"{\"id\":123,\"sources\":[],\"subject\":\"X\","
         "\"measurement\":\"voltage\",\"limits\":{},"
         "\"operating_points\":[],\"verification\":[]}",
         CP_REQ_LOAD_INVALID_VALUE, "wrong field type"}
    };
    run_invalid_cases(state, cases, sizeof cases / sizeof cases[0]);
}

static void test_invalid_requirement_validation(TestState *state)
{
    static const InvalidCase cases[] = {
        {"{\"id\":\"R-1\",\"sources\":[],\"subject\":\"X\","
         "\"measurement\":\"voltage\",\"limits\":{},"
         "\"operating_points\":[],\"verification\":[]}",
         CP_REQ_LOAD_MISSING_INFORMATION, "missing information status"},
        {"{\"id\":\"R-1\",\"sources\":[],\"subject\":\"X\","
         "\"measurement\":\"voltage\",\"limits\":{},"
         "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":["
         "{\"name\":\"input\",\"min\":24,\"max\":24}]}],"
         "\"verification\":[]}",
         CP_REQ_LOAD_MISSING_INFORMATION, "condition scalar missing unit"}
    };
    run_invalid_cases(state, cases, sizeof cases / sizeof cases[0]);
}

static void test_duplicate_requirement_ids(TestState *state)
{
    char json[4096] = {0};
    size_t len = 0U;
    static const char REQUIREMENT[] =
        "{\"id\":\"R-1\",\"sources\":[{\"reference\":\"brief#x\"}],"
        "\"subject\":\"X\",\"measurement\":\"voltage\","
        "\"limits\":{\"min\":{\"value\":2,\"unit\":\"V\"}},"
        "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":["
        "{\"name\":\"load_mode\",\"kind\":\"load_mode\","
        "\"mode\":\"continuous\"}]}],"
        "\"verification\":[{\"name\":\"v\",\"kind\":\"bench\","
        "\"required_at\":[\"schematic\"]}],\"mandatory\":true}";
    char both[2048] = {0};
    size_t used = 0U;
    check_cond(state, append_text(both, sizeof both, &used, REQUIREMENT)
               && append_text(both, sizeof both, &used, ",")
               && append_text(both, sizeof both, &used, REQUIREMENT) ? 1 : 0,
               "duplicate ID document builds");
    check_cond(state, build_document(json, sizeof json, &len, both, NULL)
               ? 1 : 0, "duplicate ID wrapper builds");
    expect_status(state, json, CP_REQ_LOAD_INVALID_REQUIREMENT,
                  "duplicate requirement ID rejected");
}

static void test_incompatible_and_range_requirements(TestState *state)
{
    char json[4096] = {0};
    size_t len = 0U;
    static const char BAD_UNIT[] =
        "{\"id\":\"R-1\",\"sources\":[{\"reference\":\"brief#x\"}],"
        "\"subject\":\"X\",\"measurement\":\"voltage\","
        "\"limits\":{\"min\":{\"value\":2,\"unit\":\"V\"},"
        "\"max\":{\"value\":3,\"unit\":\"A\"}},"
        "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":["
        "{\"name\":\"load_mode\",\"kind\":\"load_mode\","
        "\"mode\":\"continuous\"}]}],"
        "\"verification\":[{\"name\":\"v\",\"kind\":\"bench\","
        "\"required_at\":[\"schematic\"]}],\"mandatory\":false}";
    static const char BAD_RANGE[] =
        "{\"id\":\"R-1\",\"sources\":[{\"reference\":\"brief#x\"}],"
        "\"subject\":\"X\",\"measurement\":\"voltage\","
        "\"limits\":{\"min\":{\"value\":3,\"unit\":\"V\"},"
        "\"max\":{\"value\":2,\"unit\":\"V\"}},"
        "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":["
        "{\"name\":\"load_mode\",\"kind\":\"load_mode\","
        "\"mode\":\"continuous\"}]}],"
        "\"verification\":[{\"name\":\"v\",\"kind\":\"bench\","
        "\"required_at\":[\"schematic\"]}],\"mandatory\":false}";
    check_cond(state, build_document(json, sizeof json, &len, BAD_UNIT, NULL)
               ? 1 : 0, "bad unit document builds");
    expect_status(state, json, CP_REQ_LOAD_INVALID_REQUIREMENT,
                  "incompatible units rejected");
    check_cond(state, build_document(json, sizeof json, &len, BAD_RANGE, NULL)
               ? 1 : 0, "bad range document builds");
    expect_status(state, json, CP_REQ_LOAD_INVALID_REQUIREMENT,
                  "contradictory range rejected");
}

static void test_invalid_resolution(TestState *state)
{
    char json[4096] = {0};
    size_t len = 0U;
    static const char TRACE[] =
        "{\"requirement_id\":\"R-1\",\"source_reference\":\"brief#load\","
        "\"source_excerpt\":\"e\",\"subject\":\"X\",\"point\":\"nominal\","
        "\"condition_name\":\"load\",\"min\":{\"value\":1,\"unit\":\"A\"},"
        "\"max\":{\"value\":2,\"unit\":\"A\"},"
        "\"resolved_mode\":\"continuous\","
        "\"resolution_source\":\"engineer:r\"}";
    check_cond(state, build_document(json, sizeof json, &len, "", TRACE)
               ? 1 : 0, "orphan trace document builds");
    expect_status(state, json, CP_REQ_LOAD_INVALID_RESOLUTION,
                  "trace without its requirement rejected");
    char requirement[1024] = {0};
    check_cond(state, build_traced_requirement(requirement,
                   sizeof requirement, ",\"min\":1,\"max\":2,\"unit\":\"A\"")
               && build_document(json, sizeof json, &len, requirement, TRACE)
               ? 1 : 0, "valid trace document builds");
    CpRequirementsDocument document;
    set_sentinel(&document);
    check_cond(state, cp_requirements_load(json, len, &document)
               == CP_REQ_LOAD_OK && document.resolution_count == 1U
               && strcmp(document.resolutions[0].condition_name, "load") == 0
               && document.resolutions[0].resolved_mode
                    == CP_LOAD_MODE_CONTINUOUS ? 1 : 0,
               "valid resolution decodes with its requirement");
    static const char BAD_TRACE[] =
        "{\"requirement_id\":\"R-1\",\"source_reference\":\"brief#load\","
        "\"source_excerpt\":\"e\",\"subject\":\"X\",\"point\":\"nominal\","
        "\"condition_name\":\"load\",\"min\":{\"value\":1,\"unit\":\"A\"},"
        "\"max\":{\"value\":2,\"unit\":\"A\"},"
        "\"resolved_mode\":\"unspecified\","
        "\"resolution_source\":\"engineer:r\"}";
    check_cond(state, build_document(json, sizeof json, &len, "", BAD_TRACE)
               ? 1 : 0, "bad trace document builds");
    expect_status(state, json, CP_REQ_LOAD_INVALID_RESOLUTION,
                  "unspecified trace mode rejected");
    static const char UNKNOWN_TRACE[] =
        "{\"requirement_id\":\"R-1\",\"extra\":1}";
    check_cond(state, build_document(json, sizeof json, &len, "",
                                     UNKNOWN_TRACE) ? 1 : 0,
               "unknown trace field document builds");
    expect_status(state, json, CP_REQ_LOAD_UNKNOWN_FIELD,
                  "unknown trace field rejected");
    static const char MISSING_TRACE[] =
        "{\"requirement_id\":\"R-1\"}";
    check_cond(state, build_document(json, sizeof json, &len, "",
                                     MISSING_TRACE) ? 1 : 0,
               "missing trace fields document builds");
    expect_status(state, json, CP_REQ_LOAD_INVALID_RESOLUTION,
                  "missing trace fields rejected");
}

static bool append_numbered_requirement(char *out, size_t cap, size_t *used,
                                        unsigned number)
{
    char id[4] = {0};
    id[0] = (char)('0' + (int)((number / 10U) % 10U));
    id[1] = (char)('0' + (int)(number % 10U));
    id[2] = '\0';
    return (bool)(
        append_text(out, cap, used, "{\"id\":\"R-")
        && append_text(out, cap, used, id)
        && append_text(out, cap, used,
                       "\",\"sources\":[{\"reference\":\"brief#x\"}],"
                       "\"subject\":\"X\",\"measurement\":\"voltage\","
                       "\"limits\":{\"min\":{\"value\":2,\"unit\":\"V\"}},"
                       "\"operating_points\":[{\"point\":\"nominal\","
                       "\"conditions\":[{\"name\":\"load_mode\","
                       "\"kind\":\"load_mode\",\"mode\":\"continuous\"}]}],"
                       "\"verification\":[{\"name\":\"v\","
                       "\"kind\":\"bench\",\"required_at\":["
                       "\"schematic\"]}],\"mandatory\":false}"));
}

static bool append_requirement_item(char *out, size_t cap, size_t *used,
                                    unsigned number, bool comma)
{
    return (bool)((!comma || append_text(out, cap, used, ","))
                  && append_numbered_requirement(out, cap, used, number));
}

static bool append_repeat(char *out, size_t cap, size_t *used,
                          char value, size_t count) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (out == NULL || used == NULL || cap == 0U || *used >= cap) {
        return false;
    }
    for (size_t i = 0U; i < count; ++i) {
        if (*used + 1U >= cap) {
            return false;
        }
        out[*used] = value;
        *used = *used + 1U;
        out[*used] = '\0';
    }
    return true;
}

typedef struct {
    size_t id_len;
    size_t ref_len;
    size_t excerpt_len;
    size_t subject_len;
    size_t cond_len;
    size_t method_len;
} LengthSpec;

static bool build_length_requirement(char *out, size_t cap, size_t *used,
                                     const LengthSpec *spec)
{
    return (bool)(
        append_text(out, cap, used, "{\"id\":\"")
        && append_repeat(out, cap, used, 'R', spec->id_len)
        && append_text(out, cap, used,
            "\",\"sources\":[{\"reference\":\"")
        && append_repeat(out, cap, used, 'a', spec->ref_len)
        && append_text(out, cap, used, "\",\"excerpt\":\"")
        && append_repeat(out, cap, used, 'b', spec->excerpt_len)
        && append_text(out, cap, used, "\"}],\"subject\":\"")
        && append_repeat(out, cap, used, 'S', spec->subject_len)
        && append_text(out, cap, used,
            "\",\"measurement\":\"voltage\",\"limits\":{\"min\":1,"
            "\"max\":2,\"unit\":\"V\"},\"operating_points\":[{"
            "\"point\":\"nominal\",\"conditions\":[{\"name\":\"")
        && append_repeat(out, cap, used, 'c', spec->cond_len)
        && append_text(out, cap, used,
            "\",\"value\":1,\"unit\":\"V\"}]}],\"verification\":[{"
            "\"name\":\"")
        && append_repeat(out, cap, used, 'm', spec->method_len)
        && append_text(out, cap, used,
            "\",\"kind\":\"bench\",\"required_at\":[\"schematic\"]}],\"mandatory\":false}"));
}

static void expect_length_status(TestState *state, const LengthSpec *spec,
                                 CpRequirementsLoadStatus expected,
                                 const char *label)
{
    char req[2048] = {0};
    size_t used = 0U;
    char doc[4096] = {0};
    size_t len = 0U;
    bool built = (bool)(build_length_requirement(req, sizeof req, &used, spec)
                        && build_document(doc, sizeof doc, &len, req, NULL));
    check_cond(state, built ? 1 : 0, "length document builds");
    expect_status(state, doc, expected, label);
}
typedef struct {
    size_t id_len;
    size_t ref_len;
    size_t excerpt_len;
    size_t subject_len;
    size_t cond_len;
    size_t source_len;
} TraceLengths;

/* A trace reference must end with the condition name. Pad a longer reference
 * in front of that name. */
static bool append_reference(char *out, size_t cap, size_t *used,
                             const TraceLengths *lens)
{
    if (lens->ref_len <= lens->cond_len) {
        return append_repeat(out, cap, used, 'c', lens->ref_len);
    }
    return (bool)(append_repeat(out, cap, used, 'a',
                                lens->ref_len - lens->cond_len - 1U)
                  && append_text(out, cap, used, "#")
                  && append_repeat(out, cap, used, 'c', lens->cond_len));
}

static bool build_length_trace(char *out, size_t cap, size_t *used,
                               const TraceLengths *lens)
{
    return (bool)(
        append_text(out, cap, used, "{\"requirement_id\":\"")
        && append_repeat(out, cap, used, 'R', lens->id_len)
        && append_text(out, cap, used,
            "\",\"source_reference\":\"")
        && append_reference(out, cap, used, lens)
        && append_text(out, cap, used, "\",\"source_excerpt\":\"")
        && append_repeat(out, cap, used, 'b', lens->excerpt_len)
        && append_text(out, cap, used, "\",\"subject\":\"")
        && append_repeat(out, cap, used, 'S', lens->subject_len)
        && append_text(out, cap, used,
            "\",\"point\":\"nominal\",\"condition_name\":\"")
        && append_repeat(out, cap, used, 'c', lens->cond_len)
        && append_text(out, cap, used,
            "\",\"resolved_mode\":\"continuous\",\"resolution_source\":\"")
        && append_repeat(out, cap, used, 'e', lens->source_len)
        && append_text(out, cap, used, "\"}"));
}

static bool append_length_traced(char *out, size_t cap, size_t *used,
                                 const TraceLengths *lens)
{
    return (bool)(
        append_text(out, cap, used, "{\"id\":\"")
        && append_repeat(out, cap, used, 'R', lens->id_len)
        && append_text(out, cap, used, "\",\"sources\":[{\"reference\":\"")
        && append_reference(out, cap, used, lens)
        && append_text(out, cap, used, "\",\"excerpt\":\"")
        && append_repeat(out, cap, used, 'b', lens->excerpt_len)
        && append_text(out, cap, used, "\"}],\"subject\":\"")
        && append_repeat(out, cap, used, 'S', lens->subject_len)
        && append_text(out, cap, used,
            "\",\"measurement\":\"voltage\",\"limits\":{\"min\":1,"
            "\"unit\":\"V\"},\"operating_points\":[{\"point\":\"nominal\","
            "\"conditions\":[{\"name\":\"")
        && append_repeat(out, cap, used, 'c', lens->cond_len)
        && append_text(out, cap, used,
            "\",\"kind\":\"load_mode\",\"mode\":\"continuous\"")
        && append_text(out, cap, used, "}")
        && append_text(out, cap, used, TRACED_SUFFIX));
}

/* Put the trace first, so an overlong trace field is the first error. */
static void expect_trace_length_status(TestState *state,
                                       const TraceLengths *lens,
                                       CpRequirementsLoadStatus expected,
                                       const char *label)
{
    char doc[4096] = {0};
    size_t used = 0U;
    bool built = (bool)(
        append_text(doc, sizeof doc, &used,
                    "{\"schema\":\"copperline.requirements/1\","
                    "\"resolutions\":[")
        && build_length_trace(doc, sizeof doc, &used, lens)
        && append_text(doc, sizeof doc, &used, "],\"requirements\":[")
        && append_length_traced(doc, sizeof doc, &used, lens)
        && append_text(doc, sizeof doc, &used, "]}"));
    check_cond(state, built ? 1 : 0, "trace length document builds");
    expect_status(state, doc, expected, label);
}

static void test_string_capacity_boundaries(TestState *state)
{
    LengthSpec spec = {3U, 3U, 3U, 3U, 3U, 3U};
    spec.id_len = 31U;
    expect_length_status(state, &spec, CP_REQ_LOAD_OK, "ID 31 bytes accepted");
    spec.id_len = 32U;
    expect_length_status(state, &spec, CP_REQ_LOAD_LIMIT_EXCEEDED,
                         "ID 32 bytes rejected");
    spec.id_len = 3U;
    spec.ref_len = 63U;
    expect_length_status(state, &spec, CP_REQ_LOAD_OK,
                         "reference 63 bytes accepted");
    spec.ref_len = 64U;
    expect_length_status(state, &spec, CP_REQ_LOAD_LIMIT_EXCEEDED,
                         "reference 64 bytes rejected");
    spec.ref_len = 3U;
    spec.excerpt_len = 159U;
    expect_length_status(state, &spec, CP_REQ_LOAD_OK,
                         "excerpt 159 bytes accepted");
    spec.excerpt_len = 160U;
    expect_length_status(state, &spec, CP_REQ_LOAD_LIMIT_EXCEEDED,
                         "excerpt 160 bytes rejected");
    spec.excerpt_len = 3U;
    spec.subject_len = 47U;
    expect_length_status(state, &spec, CP_REQ_LOAD_OK,
                         "subject 47 bytes accepted");
    spec.subject_len = 48U;
    expect_length_status(state, &spec, CP_REQ_LOAD_LIMIT_EXCEEDED,
                         "subject 48 bytes rejected");
    spec.subject_len = 3U;
    spec.cond_len = 31U;
    expect_length_status(state, &spec, CP_REQ_LOAD_OK,
                         "condition name 31 bytes accepted");
    spec.cond_len = 32U;
    expect_length_status(state, &spec, CP_REQ_LOAD_LIMIT_EXCEEDED,
                         "condition name 32 bytes rejected");
    spec.cond_len = 3U;
    spec.method_len = 47U;
    expect_length_status(state, &spec, CP_REQ_LOAD_OK,
                         "method name 47 bytes accepted");
    spec.method_len = 48U;
    expect_length_status(state, &spec, CP_REQ_LOAD_LIMIT_EXCEEDED,
                         "method name 48 bytes rejected");
}

static void test_trace_string_capacity_boundaries(TestState *state)
{
    TraceLengths lens = {3U, 3U, 3U, 3U, 3U, 3U};
    lens.id_len = 31U;
    expect_trace_length_status(state, &lens, CP_REQ_LOAD_OK,
                               "trace ID 31 bytes accepted");
    lens.id_len = 32U;
    expect_trace_length_status(state, &lens, CP_REQ_LOAD_LIMIT_EXCEEDED,
                               "trace ID 32 bytes rejected");
    lens.id_len = 3U;
    lens.ref_len = 63U;
    expect_trace_length_status(state, &lens, CP_REQ_LOAD_OK,
                               "trace reference 63 bytes accepted");
    lens.ref_len = 64U;
    expect_trace_length_status(state, &lens, CP_REQ_LOAD_LIMIT_EXCEEDED,
                               "trace reference 64 bytes rejected");
    lens.ref_len = 3U;
    lens.excerpt_len = 159U;
    expect_trace_length_status(state, &lens, CP_REQ_LOAD_OK,
                               "trace excerpt 159 bytes accepted");
    lens.excerpt_len = 160U;
    expect_trace_length_status(state, &lens, CP_REQ_LOAD_LIMIT_EXCEEDED,
                               "trace excerpt 160 bytes rejected");
    lens.excerpt_len = 3U;
    lens.subject_len = 47U;
    expect_trace_length_status(state, &lens, CP_REQ_LOAD_OK,
                               "trace subject 47 bytes accepted");
    lens.subject_len = 48U;
    expect_trace_length_status(state, &lens, CP_REQ_LOAD_LIMIT_EXCEEDED,
                               "trace subject 48 bytes rejected");
    lens.subject_len = 3U;
    lens.cond_len = 31U;
    lens.ref_len = 31U;
    expect_trace_length_status(state, &lens, CP_REQ_LOAD_OK,
                               "trace condition 31 bytes accepted");
    lens.cond_len = 32U;
    expect_trace_length_status(state, &lens, CP_REQ_LOAD_LIMIT_EXCEEDED,
                               "trace condition 32 bytes rejected");
    lens.cond_len = 3U;
    lens.ref_len = 3U;
    lens.source_len = 63U;
    expect_trace_length_status(state, &lens, CP_REQ_LOAD_OK,
                               "trace source 63 bytes accepted");
    lens.source_len = 64U;
    expect_trace_length_status(state, &lens, CP_REQ_LOAD_LIMIT_EXCEEDED,
                               "trace source 64 bytes rejected");
}

static bool append_scalar_condition(char *out, size_t cap, size_t *used,
                                    size_t index)
{
    char name[8] = {0};
    name[0] = 'c';
    name[1] = (char)('0' + (int)(index / 10U));
    name[2] = (char)('0' + (int)(index % 10U));
    return (bool)(append_text(out, cap, used, index == 0U ? "" : ",")
                  && append_text(out, cap, used, "{\"name\":\"")
                  && append_text(out, cap, used, name)
                  && append_text(out, cap, used,
                      "\",\"min\":{\"value\":1,\"unit\":\"V\"},"
                      "\"max\":{\"value\":1,\"unit\":\"V\"}}"));
}

static bool append_token_case(char *out, size_t cap, size_t *used,
                              const char *point)
{
    if (!append_text(out, cap, used, "{\"point\":\"")
        || !append_text(out, cap, used, point)
        || !append_text(out, cap, used, "\",\"conditions\":[")) {
        return false;
    }
    for (size_t i = 0U; i < CP_REQ_MAX_CONDITIONS; ++i) {
        if (!append_scalar_condition(out, cap, used, i)) {
            return false;
        }
    }
    return append_text(out, cap, used, "]}");
}

static bool append_token_requirement(char *out, size_t cap, size_t *used,
                                     size_t index, bool comma)
{
    char id[8] = {0};
    id[0] = 'R';
    id[1] = (char)('0' + (int)(index / 10U));
    id[2] = (char)('0' + (int)(index % 10U));
    bool ok = (bool)(
        (!comma || append_text(out, cap, used, ","))
        && append_text(out, cap, used, "{\"id\":\"")
        && append_text(out, cap, used, id)
        && append_text(out, cap, used,
            "\",\"sources\":[{\"reference\":\"brief#x\"}],"
            "\"subject\":\"X\",\"measurement\":\"voltage\","
            "\"limits\":{\"min\":1,\"max\":2,\"unit\":\"V\"},"
            "\"operating_points\":["));
    if (!ok) {
        return false;
    }
    static const char *const points[] = {"nominal", "worst_case", "transient"};
    for (size_t i = 0U; i < CP_REQ_MAX_CASES; ++i) {
        if (i > 0U && !append_text(out, cap, used, ",")) {
            return false;
        }
        if (!append_token_case(out, cap, used, points[i])) {
            return false;
        }
    }
    return (bool)(
        append_text(out, cap, used,
            "],\"verification\":[{\"name\":\"v\",\"kind\":\"bench\","
            "\"required_at\":[\"schematic\"]}],\"mandatory\":false}"));
}

static bool build_max_condition_document(char *out, size_t cap, size_t *len,
                                         size_t requirement_count)
{
    size_t used = 0U;
    out[0] = '\0';
    bool ok = (bool)(
        append_text(out, cap, &used,
            "{\"schema\":\"copperline.requirements/1\",\"requirements\":["));
    for (size_t i = 0U; ok && i < requirement_count; ++i) {
        ok = append_token_requirement(out, cap, &used, i, i > 0U);
    }
    if (ok) {
        ok = append_text(out, cap, &used, "]}");
    }
    if (ok) {
        *len = used;
    }
    return ok;
}

static void test_loader_token_budget(TestState *state)
{
    static char many[CP_REQ_JSON_MAX_BYTES + 2U];
    size_t many_len = 0U;
    check_cond(state, build_max_condition_document(many, sizeof many,
                                                   &many_len,
                                                   CP_REQ_MAX_REQUIREMENTS)
               && many_len < CP_REQ_JSON_MAX_BYTES ? 1 : 0,
               "max-condition document fits byte budget");
    expect_status(state, many, CP_REQ_LOAD_LIMIT_EXCEEDED,
                  "token budget rejects max-condition overflow");
    char one[4096] = {0};
    size_t one_len = 0U;
    check_cond(state, build_max_condition_document(one, sizeof one, &one_len,
                                                   1U) ? 1 : 0,
               "single max-condition control builds");
    expect_status(state, one, CP_REQ_LOAD_OK,
                  "single max-condition control loads");
}

static void test_byte_boundaries(TestState *state)
{
    static char big[CP_REQ_JSON_MAX_BYTES + 2U];
    static const char MIN_DOC[] =
        "{\"schema\":\"copperline.requirements/1\",\"requirements\":[]}";
    const size_t min_len = sizeof MIN_DOC - 1U;
    for (size_t i = 0U; i < (size_t)CP_REQ_JSON_MAX_BYTES - min_len; ++i) {
        big[i] = ' ';
    }
    for (size_t i = 0U; i < min_len; ++i) {
        big[(size_t)CP_REQ_JSON_MAX_BYTES - min_len + i] = MIN_DOC[i];
    }
    CpRequirementsDocument document;
    set_sentinel(&document);
    check_cond(state, cp_requirements_load(big, (size_t)CP_REQ_JSON_MAX_BYTES,
                                          &document) == CP_REQ_LOAD_OK
               && document.requirements.requirement_count == 0U ? 1 : 0,
               "maximum document byte length accepted");
    big[(size_t)CP_REQ_JSON_MAX_BYTES] = ' ';
    set_sentinel(&document);
    check_cond(state, cp_requirements_load(big,
                                          (size_t)CP_REQ_JSON_MAX_BYTES + 1U,
                                          &document)
               == CP_REQ_LOAD_LIMIT_EXCEEDED
               && document_is_empty(&document) ? 1 : 0,
               "document one byte over limit rejected and cleared");
    expect_status(state, " ", CP_REQ_LOAD_SYNTAX, "single whitespace syntax");
}

static void test_requirement_capacity_boundary(TestState *state)
{
    char many[16384] = {0};
    size_t used = 0U;
    bool built = true;
    for (size_t i = 0U; i < CP_REQ_MAX_REQUIREMENTS; ++i) {
        if (!append_requirement_item(many, sizeof many, &used,
                                     (unsigned)(i + 1U), i > 0U)) {
            built = false;
            break;
        }
    }
    check_cond(state, built ? 1 : 0, "thirty-two requirements build");
    char json[16384] = {0};
    size_t len = 0U;
    check_cond(state, build_document(json, sizeof json, &len, many, NULL)
               ? 1 : 0, "thirty-two requirement document builds");
    CpRequirementsDocument document;
    set_sentinel(&document);
    check_cond(state, cp_requirements_load(json, len, &document)
               == CP_REQ_LOAD_OK
               && document.requirements.requirement_count
                    == CP_REQ_MAX_REQUIREMENTS ? 1 : 0,
               "requirement capacity boundary accepted");
    check_cond(state, append_requirement_item(many, sizeof many, &used,
                                              CP_REQ_MAX_REQUIREMENTS + 1U,
                                              true) ? 1 : 0,
               "thirty-third requirement builds");
    check_cond(state, build_document(json, sizeof json, &len, many, NULL)
               ? 1 : 0, "thirty-three requirement document builds");
    expect_status(state, json, CP_REQ_LOAD_LIMIT_EXCEEDED,
                  "requirement cap one over rejected");
}

static bool append_trace_item(char *out, size_t cap, size_t *used,
                              unsigned number, bool comma)
{
    char id[4] = {0};
    id[0] = (char)('0' + (int)((number / 10U) % 10U));
    id[1] = (char)('0' + (int)(number % 10U));
    return (bool)((!comma || append_text(out, cap, used, ","))
                  && append_text(out, cap, used, "{\"requirement_id\":\"R-")
                  && append_text(out, cap, used, id)
                  && append_text(out, cap, used,
                      "\",\"source_reference\":\"\",\"source_excerpt\":\"\","
                      "\"subject\":\"X\",\"point\":\"nominal\","
                      "\"condition_name\":\"load_mode\","
                      "\"resolved_mode\":\"continuous\","
                      "\"resolution_source\":\"engineer:r\"}"));
}

static void test_resolution_capacity_boundary(TestState *state)
{
    char traces[12000] = {0};
    char many[16384] = {0};
    size_t used = 0U;
    size_t many_used = 0U;
    bool built = true;
    for (size_t i = 0U; built && i < CP_REQ_MAX_RESOLUTIONS; ++i) {
        built = (bool)(append_trace_item(traces, sizeof traces, &used,
                                         (unsigned)(i + 1U), i > 0U)
                       && append_requirement_item(many, sizeof many,
                                                  &many_used,
                                                  (unsigned)(i + 1U),
                                                  i > 0U));
    }
    check_cond(state, built ? 1 : 0, "thirty-two resolutions build");
    static char json[32768];
    size_t len = 0U;
    check_cond(state, build_document(json, sizeof json, &len, many, traces)
               ? 1 : 0, "thirty-two resolution document builds");
    CpRequirementsDocument document;
    set_sentinel(&document);
    check_cond(state, cp_requirements_load(json, len, &document)
               == CP_REQ_LOAD_OK
               && document.resolution_count == CP_REQ_MAX_RESOLUTIONS ? 1 : 0,
               "resolution capacity boundary accepted");
    check_cond(state, append_trace_item(traces, sizeof traces, &used, 1U,
                                        true)
               ? 1 : 0, "thirty-third resolution builds");
    check_cond(state, build_document(json, sizeof json, &len, many, traces)
               ? 1 : 0, "thirty-three resolution document builds");
    expect_status(state, json, CP_REQ_LOAD_LIMIT_EXCEEDED,
                  "resolution cap one over rejected");
}

static bool build_brief_document(char *out, size_t cap, size_t *len,
                                 size_t count)
{
    static const char PREFIX[] =
        "{\"schema\":\"copperline.requirements/1\",\"brief\":\"";
    size_t used = 0U;
    if (!append_text(out, cap, &used, PREFIX)) {
        return false;
    }
    for (size_t i = 0U; i < count; ++i) {
        if (!append_text(out, cap, &used, "a")) {
            return false;
        }
    }
    if (!append_text(out, cap, &used, "\",\"requirements\":[]}")) {
        return false;
    }
    *len = used;
    return true;
}

static void test_brief_capacity_boundary(TestState *state)
{
    char brief_doc[1024] = {0};
    size_t doc_len = 0U;
    CpRequirementsDocument document;
    set_sentinel(&document);
    check_cond(state, build_brief_document(brief_doc, sizeof brief_doc,
                                           &doc_len,
                                           CP_REQ_BRIEF_CAP - 1U)
               && cp_requirements_load(brief_doc, doc_len, &document)
                    == CP_REQ_LOAD_OK
               && document.has_brief
               && strlen(document.brief) == CP_REQ_BRIEF_CAP - 1U ? 1 : 0,
               "brief capacity boundary accepted");
    set_sentinel(&document);
    check_cond(state, build_brief_document(brief_doc, sizeof brief_doc,
                                           &doc_len, CP_REQ_BRIEF_CAP)
               && cp_requirements_load(brief_doc, doc_len, &document)
                    == CP_REQ_LOAD_LIMIT_EXCEEDED
               && document_is_empty(&document) ? 1 : 0,
               "brief one byte over capacity rejected and cleared");
}

static void test_arguments_and_status_names(TestState *state)
{
    CpRequirementsDocument document;
    set_sentinel(&document);
    check_cond(state, cp_requirements_load(NULL, 0U, &document)
               == CP_REQ_LOAD_INVALID_ARGUMENT
               && document_is_empty(&document) ? 1 : 0,
               "null text rejected and document cleared");
    check_cond(state, cp_requirements_load("{}", 2U, NULL)
               == CP_REQ_LOAD_INVALID_ARGUMENT ? 1 : 0,
               "null document rejected");
    check_cond(state, cp_requirements_load("", 0U, &document)
               == CP_REQ_LOAD_SYNTAX
               && document_is_empty(&document) ? 1 : 0,
               "empty text is syntax error");
    const char *prefix = "{\"schema\":\"copperline.requirements/1\","
                         "\"requirements\":[]} trailing";
    set_sentinel(&document);
    check_cond(state, cp_requirements_load(prefix, 56U, &document)
               == CP_REQ_LOAD_OK && document.requirements.requirement_count == 0U
               ? 1 : 0, "explicit length accepts trailing buffer bytes");
    set_sentinel(&document);
    check_cond(state, cp_requirements_load(prefix, strlen(prefix), &document)
               == CP_REQ_LOAD_SYNTAX && document_is_empty(&document) ? 1 : 0,
               "trailing buffer bytes inside length reject");
    cp_requirements_document_init(NULL);
    CpRequirementReport report;
    check_cond(state, cp_requirements_load_report("{}", 2U, &document, NULL)
               == CP_REQ_LOAD_INVALID_ARGUMENT
               && document_is_empty(&document)
               && cp_requirements_load_report("{}", 2U, NULL, &report)
                    == CP_REQ_LOAD_INVALID_ARGUMENT
               && report.count == 0U ? 1 : 0,
               "null report and null document rejected");
    check_cond(state, strcmp(cp_requirements_load_status_name(
                                 CP_REQ_LOAD_MISSING_INFORMATION),
                             "missing_information") == 0 ? 1 : 0,
               "missing information status name is stable");
    check_cond(state, strcmp(cp_requirements_load_status_name(
                                 CP_REQ_LOAD_OK), "ok") == 0
               && strcmp(cp_requirements_load_status_name(
                             CP_REQ_LOAD_DUPLICATE_KEY), "duplicate_key") == 0
               && strcmp(cp_requirements_load_status_name(
                             CP_REQ_LOAD_NUMBER_PRECISION), "number_precision")
                    == 0
               && strcmp(cp_requirements_load_status_name(
                             CP_REQ_LOAD_INVALID_RESOLUTION),
                         "invalid_resolution") == 0 ? 1 : 0,
               "load status names are stable");
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "fixtures/requirements";
    static char ambiguous[CP_REQ_JSON_MAX_BYTES + 1U];
    static char resolved[CP_REQ_JSON_MAX_BYTES + 1U];
    static char partial[CP_REQ_JSON_MAX_BYTES + 1U];
    size_t ambiguous_len = 0U;
    size_t resolved_len = 0U;
    size_t partial_len = 0U;
    TestState state = {0};
    bool have_ambiguous = read_file(dir, "requirements-ambiguous.json",
                                    ambiguous, sizeof ambiguous,
                                    &ambiguous_len);
    bool have_resolved = read_file(dir, "requirements-resolved.json",
                                   resolved, sizeof resolved, &resolved_len);
    bool have_partial = read_file(dir, "requirements-partial.json",
                                  partial, sizeof partial, &partial_len);
    check_cond(&state, have_ambiguous ? 1 : 0, "ambiguous fixture read");
    check_cond(&state, have_resolved ? 1 : 0, "resolved fixture read");
    check_cond(&state, have_partial ? 1 : 0, "partial fixture read");
    if (have_ambiguous) {
        test_ambiguous_fixture(&state, ambiguous, ambiguous_len);
        test_ambiguous_fixture_resolution(&state, ambiguous, ambiguous_len);
    }
    if (have_resolved) {
        test_resolved_fixture(&state, resolved, resolved_len);
    }
    if (have_partial) {
        test_partial_fixture(&state, partial, partial_len);
    }
    test_units_and_quantity_forms(&state);
    test_millivolt_units(&state);
    test_number_boundaries(&state);
    test_one_sided_limits(&state);
    test_invalid_documents(&state);
    test_invalid_requirement_keys(&state);
    test_invalid_requirement_fields(&state);
    test_invalid_requirement_modes(&state);
    test_invalid_requirement_numbers(&state);
    test_invalid_requirement_validation(&state);
    test_duplicate_requirement_ids(&state);
    test_incompatible_and_range_requirements(&state);
    test_invalid_resolution(&state);
    test_trace_quantity_rules(&state);
    test_unit_resolution_rules(&state);
    test_string_capacity_boundaries(&state);
    test_trace_string_capacity_boundaries(&state);
    test_loader_token_budget(&state);
    test_byte_boundaries(&state);
    test_requirement_capacity_boundary(&state);
    test_resolution_capacity_boundary(&state);
    test_brief_capacity_boundary(&state);
    test_arguments_and_status_names(&state);
    if (state.failures != 0) {
        return 1;
    }
    if (puts("PASS requirements json") == EOF) {
        return 1;
    }
    return 0;
}
