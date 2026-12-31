#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/requirements_operation.h"

typedef struct {
    int failures;
    CpRequirementsCheckResult result;
    char text[CP_REQ_JSON_MAX_BYTES + 1U];
    char text2[CP_REQ_JSON_MAX_BYTES + 1U];
    char copy[CP_REQ_JSON_MAX_BYTES + 1U];
    char build[65536];
    char json[CP_REQ_OP_JSON_CAP];
    char json2[CP_REQ_OP_JSON_CAP];
    bool id_last;
    size_t amb_len;
    size_t res_len;
    CpRequirementEvidence batch[CP_REQ_OP_MAX_EVIDENCE + 1U];
} TestEnv;

static void check_cond(TestEnv *env, int condition, const char *label)
{
    if (condition == 0) {
        env->failures++;
        if (fputs("FAIL ", stderr) == EOF || fputs(label, stderr) == EOF
            || fputc('\n', stderr) == EOF) {
            env->failures++;
        }
    }
}

static void check_contains(TestEnv *env, const char *haystack,
                           const char *needle, const char *label)
{
    check_cond(env, strstr(haystack, needle) != NULL ? 1 : 0, label);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void fill_bytes(void *object, size_t size, unsigned char value)
{
    unsigned char *bytes = (unsigned char *)object;
    for (size_t i = 0U; i < size; ++i) {
        bytes[i] = value;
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

static void copy_text(char *dst, size_t cap, const char *src)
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

static bool read_file(const char *dir, const char *name, char *out,
                      size_t cap, size_t *len)
{
    char path[512] = {0};
    size_t used = 0U;
    if (!append_text(path, sizeof path, &used, dir)
        || !append_text(path, sizeof path, &used, "/")
        || !append_text(path, sizeof path, &used, name)) {
        return false;
    }
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    size_t count = fread(out, 1U, cap, file);
    bool ok = (bool)(!ferror(file) && count > 0U && count < cap);
    if (fclose(file) != 0) {
        ok = false;
    }
    if (ok) {
        *len = count;
    }
    return ok;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool write_file(const char *dir, const char *name, const char *data,
                       size_t len)
{
    char path[512] = {0};
    size_t used = 0U;
    if (!append_text(path, sizeof path, &used, dir)
        || !append_text(path, sizeof path, &used, "/")
        || !append_text(path, sizeof path, &used, name)) {
        return false;
    }
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    bool ok = (bool)(fwrite(data, 1U, len, file) == len);
    if (fclose(file) != 0) {
        ok = false;
    }
    return ok;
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

static void init_request(CpRequirementsCheckRequest *request,
                         const char *text, size_t len)
{
    fill_bytes(request, sizeof *request, 0U);
    request->text = text;
    request->len = len;
}

static CpRequirementsOperationStatus run_request(TestEnv *env,
                                                 const CpRequirementsCheckRequest *request)
{
    fill_bytes(&env->result, sizeof env->result, 0xA5U);
    return cp_requirements_check_run(request, &env->result);
}

static CpRequirementsOperationStatus run_text(TestEnv *env, const char *text,
                                              size_t len)
{
    CpRequirementsCheckRequest request;
    init_request(&request, text, len);
    return run_request(env, &request);
}

static void set_evidence(CpRequirementEvidence *item, const char *id,
                         CpOperatingPoint point, int64_t micro, CpUnit unit) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (item == NULL) {
        return;
    }
    fill_bytes(item, sizeof *item, 0U);
    copy_text(item->requirement_id, sizeof item->requirement_id, id);
    item->point = point;
    item->measured.value_micro = micro;
    item->measured.unit = unit;
}

static CpRequirementsOperationStatus run_with_evidence(
    TestEnv *env, const char *text, size_t len,
    const CpRequirementEvidence *items, size_t count)
{
    CpRequirementsCheckRequest request;
    init_request(&request, text, len);
    request.evidence = items;
    request.evidence_count = count;
    return run_request(env, &request);
}

static bool document_is_empty(const CpRequirementsDocument *document)
{
    return (bool)(!document->has_brief && document->brief[0] == '\0'
                  && document->requirements.requirement_count == 0U
                  && document->requirements.requirements[0].id[0] == '\0'
                  && document->resolution_count == 0U
                  && document->resolutions[0].requirement_id[0] == '\0');
}

static bool result_body_empty(const CpRequirementsCheckResult *result)
{
    return (bool)(document_is_empty(&result->document)
                  && result->validation.count == 0U
                  && result->questions.count == 0U
                  && result->evaluation_count == 0U
                  && !result->resolution_applied
                  && result->counts.requirements == 0U);
}

/* A rejected document gives diagnostics but no design result. */
static bool rejected_body_empty(const CpRequirementsCheckResult *result)
{
    return (bool)(document_is_empty(&result->document)
                  && result->questions.count == 0U
                  && result->evaluation_count == 0U
                  && !result->resolution_applied
                  && result->counts.requirements == 0U
                  && !result->complete);
}

static void write_report(TestEnv *env)
{
    size_t len = 0U;
    bool ok = cp_requirements_check_write_json(&env->result, env->json,
                                               sizeof env->json, &len);
    check_cond(env, ok && len == strlen(env->json) && len > 0U ? 1 : 0,
               "report serializes");
}

static void check_question_fields(TestEnv *env)
{
    const CpQuestion *question = &env->result.questions.items[0];
    check_cond(env, env->result.questions.count == 1U
               && !env->result.questions.truncated
               && strcmp(question->requirement_id, "PWR-01") == 0
               && strcmp(question->subject, "+5V") == 0
               && question->point == CP_OPERATING_NOMINAL
               && strcmp(question->condition_name, "load") == 0
               && strcmp(question->source_reference, "brief#load") == 0
               && strcmp(question->source_excerpt,
                         "The supply shall deliver 2 A.") == 0
               && question->min.value_micro == INT64_C(2000000)
               && question->min.unit == CP_UNIT_A
               && question->max.value_micro == INT64_C(2000000)
               && question->max.unit == CP_UNIT_A ? 1 : 0,
               "question fields match exact source clause");
}

static void check_ambiguous_json(TestEnv *env)
{
    check_contains(env, env->json,
        "\"schema\":\"copperline.requirements.v1\","
        "\"operation\":\"check_requirements\",\"ok\":false,"
        "\"complete\":false,\"truncated\":false,\"changed\":false,"
        "\"incomplete_reason\":\"open_questions\"",
        "ambiguous JSON header");
    check_contains(env, env->json,
        "\"summary\":\"Requirements check: 1 requirement, 0 pass, 0 fail, "
        "1 not checked, 1 question, 0 resolutions, 1 validation issue.\"",
        "ambiguous JSON summary");
    check_contains(env, env->json,
                   "\"brief\":\"fixtures/requirements/brief.md\"",
                   "ambiguous JSON brief");
    check_contains(env, env->json,
        "\"counts\":{\"requirements\":1,\"pass\":0,\"fail\":0,"
        "\"not_checked\":1,\"cases_pass\":0,\"cases_fail\":0,"
        "\"cases_not_checked\":1,\"questions\":1,\"resolutions\":0,"
        "\"validation_issues\":1}",
        "ambiguous JSON counts");
    check_contains(env, env->json,
        "\"requirements\":[{\"id\":\"PWR-01\",\"subject\":\"+5V\","
        "\"measurement\":\"steady_state_voltage\",\"mandatory\":true,"
        "\"state\":\"not_checked\",\"reason\":\"ambiguous_load_mode\","
        "\"cases\":[{\"point\":\"nominal\",\"state\":\"not_checked\","
        "\"reason\":\"ambiguous_load_mode\",\"measured\":null}]}]",
        "ambiguous JSON requirement");
    check_contains(env, env->json,
        "\"questions\":[{\"kind\":\"ambiguous_load_mode\","
        "\"requirement_id\":\"PWR-01\",\"subject\":\"+5V\","
        "\"point\":\"nominal\",\"condition_name\":\"load\","
        "\"source_reference\":\"brief#load\","
        "\"source_excerpt\":\"The supply shall deliver 2 A.\","
        "\"min\":\"2 A\",\"max\":\"2 A\","
        "\"prompt\":\"PWR-01 (brief#load): is the 2 A load continuous or "
        "peak?\"}]",
        "ambiguous JSON question");
    check_contains(env, env->json,
        "\"resolutions\":[],\"validation\":[{\"issue\":\"ambiguous_load_mode\","
        "\"requirement_id\":\"PWR-01\",\"index\":0,\"detail\":\"load_mode\",\"class\":\"missing\"}]}",
        "ambiguous JSON validation tail");
}

static void test_ambiguous_fixture_check(TestEnv *env, const char *json,
                                         size_t len)
{
    check_cond(env, run_text(env, json, len) == CP_REQ_OP_OK ? 1 : 0,
               "ambiguous fixture check succeeds");
    check_cond(env, !env->result.complete && !env->result.passed
               && env->result.incomplete == CP_REQ_INCOMPLETE_OPEN_QUESTIONS
               && !env->result.resolution_applied
               && strcmp(env->result.summary,
                    "Requirements check: 1 requirement, 0 pass, 0 fail, "
                    "1 not checked, 1 question, 0 resolutions, "
                    "1 validation issue.") == 0 ? 1 : 0,
               "ambiguous result summary and complete");
    check_question_fields(env);
    check_cond(env, env->result.document.requirements.requirement_count == 1U
               && env->result.document.resolution_count == 0U
               && env->result.validation.count == 1U
               && env->result.validation.items[0].issue
                    == CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE
               && env->result.evaluation_count == 1U
               && env->result.evaluations[0].state == CP_EVIDENCE_NOT_CHECKED
               && env->result.evaluations[0].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && env->result.evaluations[0].case_count == 1U
               && env->result.evaluations[0].cases[0].point
                    == CP_OPERATING_NOMINAL
               && env->result.evaluations[0].cases[0].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && !env->result.evaluations[0].cases[0].has_measured ? 1 : 0,
               "ambiguous result validation and evaluation");
    write_report(env);
    check_ambiguous_json(env);
    check_cond(env, run_text(env, json, len) == CP_REQ_OP_OK ? 1 : 0,
               "second ambiguous check succeeds");
    size_t json_len = 0U;
    check_cond(env, cp_requirements_check_write_json(
                        &env->result, env->json2, sizeof env->json2,
                        &json_len)
               && strcmp(env->json, env->json2) == 0 ? 1 : 0,
               "requirements check report is deterministic");
}

static void check_resolved_json(TestEnv *env)
{
    check_contains(env, env->json,
        "\"summary\":\"Requirements check: 1 requirement, 0 pass, 0 fail, "
        "1 not checked, 0 questions, 1 resolution, 0 validation issues.\"",
        "resolved JSON summary");
    check_contains(env, env->json,
        "\"counts\":{\"requirements\":1,\"pass\":0,\"fail\":0,"
        "\"not_checked\":1,\"cases_pass\":0,\"cases_fail\":0,"
        "\"cases_not_checked\":3,\"questions\":0,\"resolutions\":1,"
        "\"validation_issues\":0}",
        "resolved JSON counts");
    check_contains(env, env->json,
        "\"cases\":[{\"point\":\"nominal\",\"state\":\"not_checked\","
        "\"reason\":\"missing_measurement\",\"measured\":null},"
        "{\"point\":\"worst_case\",\"state\":\"not_checked\","
        "\"reason\":\"missing_measurement\",\"measured\":null},"
        "{\"point\":\"transient\",\"state\":\"not_checked\","
        "\"reason\":\"missing_measurement\",\"measured\":null}]",
        "resolved JSON independent cases");
    check_contains(env, env->json,
        "\"resolutions\":[{\"requirement_id\":\"PWR-01\",\"subject\":\"+5V\","
        "\"point\":\"nominal\",\"condition_name\":\"load\","
        "\"source_reference\":\"brief#load\","
        "\"source_excerpt\":\"The supply shall deliver 2 A.\","
        "\"min\":\"2 A\",\"max\":\"2 A\","
        "\"resolved_mode\":\"continuous\","
        "\"resolution_source\":\"engineer:review-1\"}]",
        "resolved JSON trace");
}

/* complete needs at least one requirement and a result for each point. Vary the
 * number of measured points, the failure and an empty document. */
static void test_completion_rule(TestEnv *env, const char *json, size_t len)
{
    static const CpOperatingPoint points[] = {CP_OPERATING_NOMINAL,
        CP_OPERATING_WORST_CASE, CP_OPERATING_TRANSIENT};
    static const char empty[] =
        "{\"schema\":\"copperline.requirements/1\",\"requirements\":[]}";
    CpRequirementEvidence evidence[3];
    memset(evidence, 0, sizeof evidence);
    for (size_t i = 0U; i < 3U; ++i) {
        memcpy(evidence[i].requirement_id, "PWR-01", sizeof "PWR-01");
        evidence[i].point = points[i];
        evidence[i].measured.unit = CP_UNIT_V;
    }
    for (size_t count = 0U; count <= 3U; ++count) {
        for (size_t bad = 0U; bad <= count; ++bad) {
            CpRequirementsCheckRequest request;
            memset(&request, 0, sizeof request);
            request.text = json;
            request.len = len;
            request.evidence = count > 0U ? evidence : NULL;
            request.evidence_count = count;
            for (size_t i = 0U; i < 3U; ++i) {
                evidence[i].measured.value_micro =
                    i + 1U == bad ? INT64_C(9000000) : INT64_C(5000000);
            }
            bool complete = (bool)(count == 3U);
            bool passed = (bool)(complete && bad == 0U);
            check_cond(env, cp_requirements_check_run(&request, &env->result)
                       == CP_REQ_OP_OK
                       && env->result.complete == complete
                       && env->result.passed == passed
                       && env->result.incomplete
                          == (complete ? CP_REQ_INCOMPLETE_NONE
                                       : CP_REQ_INCOMPLETE_NOT_CHECKED) ? 1 : 0,
                       "completion follows the measured points");
            write_report(env);
            check_contains(env, env->json, passed ? "\"ok\":true,"
                           : "\"ok\":false,", "ok follows passed");
            check_contains(env, env->json, complete
                ? "\"complete\":true,\"truncated\":false,\"changed\":false,\"incomplete_reason\":null,"
                : "\"complete\":false,\"truncated\":false,\"changed\":false,\"incomplete_reason\":\"not_checked\",",
                "report completion");
        }
    }
    check_cond(env, run_text(env, empty, sizeof empty - 1U) == CP_REQ_OP_OK
               && !env->result.complete && !env->result.passed
               && env->result.incomplete == CP_REQ_INCOMPLETE_NO_REQUIREMENTS
               ? 1 : 0, "an empty document is not complete");
    write_report(env);
    check_contains(env, env->json,
                   "\"incomplete_reason\":\"no_requirements\"",
                   "empty document reason");
}

static void test_resolved_fixture_check(TestEnv *env, const char *json,
                                        size_t len)
{
    check_cond(env, run_text(env, json, len) == CP_REQ_OP_OK ? 1 : 0,
               "resolved fixture check succeeds");
    check_cond(env, !env->result.complete && !env->result.passed
               && env->result.incomplete == CP_REQ_INCOMPLETE_NOT_CHECKED
               && env->result.validation.count == 0U
               && env->result.questions.count == 0U
               && env->result.document.resolution_count == 1U
               && env->result.evaluation_count == 1U
               && env->result.evaluations[0].state == CP_EVIDENCE_NOT_CHECKED
               && env->result.evaluations[0].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && env->result.evaluations[0].case_count == 3U ? 1 : 0,
               "resolved result counts and aggregate");
    write_report(env);
    check_resolved_json(env);
}

static void test_evidence_states(TestEnv *env, const char *json, size_t len)
{
    CpRequirementsCheckRequest request;
    init_request(&request, json, len);
    CpRequirementEvidence points[2];
    set_evidence(&points[0], "PWR-01", CP_OPERATING_NOMINAL,
                 INT64_C(5000000), CP_UNIT_V);
    set_evidence(&points[1], "PWR-01", CP_OPERATING_WORST_CASE,
                 INT64_C(5400000), CP_UNIT_V);
    request.evidence = points;
    request.evidence_count = 2U;
    check_cond(env, run_request(env, &request) == CP_REQ_OP_OK ? 1 : 0,
               "evidence check succeeds");
    const CpRequirementResult *eval = &env->result.evaluations[0];
    check_cond(env, eval->state == CP_EVIDENCE_FAIL
               && eval->reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && eval->cases[0].state == CP_EVIDENCE_PASS
               && eval->cases[0].reason == CP_EVIDENCE_REASON_NONE
               && eval->cases[1].state == CP_EVIDENCE_FAIL
               && eval->cases[1].reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && eval->cases[2].state == CP_EVIDENCE_NOT_CHECKED
               && eval->cases[2].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT ? 1 : 0,
               "missing versus failed evidence cases");
    check_cond(env, env->result.counts.pass == 0U
               && env->result.counts.fail == 1U
               && env->result.counts.not_checked == 0U
               && env->result.counts.cases_pass == 1U
               && env->result.counts.cases_fail == 1U
               && env->result.counts.cases_not_checked == 1U ? 1 : 0,
               "missing versus failed evidence counts");
    write_report(env);
    check_contains(env, env->json,
        "\"state\":\"fail\",\"reason\":\"above_max\",\"cases\":["
        "{\"point\":\"nominal\",\"state\":\"pass\",\"reason\":\"none\","
        "\"measured\":\"5 V\"},"
        "{\"point\":\"worst_case\",\"state\":\"fail\",\"reason\":\"above_max\","
        "\"measured\":\"5.4 V\"},"
        "{\"point\":\"transient\",\"state\":\"not_checked\","
        "\"reason\":\"missing_measurement\",\"measured\":null}]",
        "evidence JSON distinct states");
    check_contains(env, env->json,
        "\"summary\":\"Requirements check: 1 requirement, 0 pass, 1 fail, "
        "0 not checked, 0 questions, 1 resolution, 0 validation issues.\"",
        "evidence JSON summary");
}

static void test_ambiguous_resolution(TestEnv *env, const char *json,
                                      size_t len)
{
    CpRequirementsCheckRequest request;
    init_request(&request, json, len);
    request.apply_resolution = true;
    copy_text(request.requirement_id, sizeof request.requirement_id, "PWR-01");
    request.point = CP_OPERATING_NOMINAL;
    request.mode = CP_LOAD_MODE_CONTINUOUS;
    copy_text(request.resolution_source, sizeof request.resolution_source,
              "engineer:review-1");
    check_cond(env, run_request(env, &request) == CP_REQ_OP_OK ? 1 : 0,
               "ambiguous fixture resolves through operation");
    const CpRequirement *requirement =
        &env->result.document.requirements.requirements[0];
    const CpResolutionTrace *trace = &env->result.resolution_trace;
    check_cond(env, env->result.resolution_applied
               && env->result.document.resolution_count == 1U
               && strcmp(trace->requirement_id, "PWR-01") == 0
               && strcmp(trace->source_reference, "brief#load") == 0
               && strcmp(trace->source_excerpt,
                         "The supply shall deliver 2 A.") == 0
               && strcmp(trace->subject, "+5V") == 0
               && trace->point == CP_OPERATING_NOMINAL
               && strcmp(trace->condition_name, "load") == 0
               && trace->min.unit == CP_UNIT_A
               && trace->min.value_micro == INT64_C(2000000)
               && trace->max.value_micro == INT64_C(2000000)
               && trace->resolved_mode == CP_LOAD_MODE_CONTINUOUS
               && strcmp(trace->resolution_source, "engineer:review-1") == 0
               ? 1 : 0,
               "operation resolution trace matches question");
    check_cond(env, requirement->cases[0].condition_count == 4U
               && requirement->cases[0].conditions[3].kind
                    == CP_CONDITION_LOAD_MODE
               && requirement->cases[0].conditions[3].load_mode
                    == CP_LOAD_MODE_CONTINUOUS
               && env->result.validation.count == 0U
               && env->result.questions.count == 0U
               && env->result.evaluations[0].state
                    == CP_EVIDENCE_NOT_CHECKED
               && env->result.evaluations[0].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && env->result.evaluations[0].case_count == 1U
               && env->result.counts.resolutions == 1U
               && env->result.counts.cases_not_checked == 1U ? 1 : 0,
               "resolved fixture requirement becomes valid");
    write_report(env);
    check_contains(env, env->json,
        "\"resolutions\":[{\"requirement_id\":\"PWR-01\",\"subject\":\"+5V\","
        "\"point\":\"nominal\",\"condition_name\":\"load\","
        "\"source_reference\":\"brief#load\","
        "\"source_excerpt\":\"The supply shall deliver 2 A.\","
        "\"min\":\"2 A\",\"max\":\"2 A\","
        "\"resolved_mode\":\"continuous\","
        "\"resolution_source\":\"engineer:review-1\"}]",
        "operation resolution JSON trace");
    check_contains(env, env->json,
        "\"summary\":\"Requirements check: 1 requirement, 0 pass, 0 fail, "
        "1 not checked, 0 questions, 1 resolution, 0 validation issues.\"",
        "operation resolution summary");
}

static const char CUSTOM_MODE_JSON[] =
    "{\"schema\":\"copperline.requirements/1\",\"requirements\":[{"
    "\"id\":\"CUST-1\",\"sources\":[{\"reference\":\"brief#load\","
    "\"excerpt\":\"The supply shall deliver 2 A.\"}],\"subject\":\"+5V\","
    "\"measurement\":\"steady_state_voltage\","
    "\"limits\":{\"min\":4.75,\"max\":5.25,\"unit\":\"V\"},"
    "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":["
    "{\"name\":\"load\",\"min\":2,\"max\":2,\"unit\":\"A\"},"
    "{\"name\":\"mode_sel\",\"kind\":\"load_mode\",\"mode\":\"unspecified\"}"
    "]}],\"verification\":[{\"name\":\"bench:dc\",\"kind\":\"bench\","
    "\"required_at\":[\"production\"]}],\"mandatory\":false}]}";

static void test_custom_mode_name_control(TestEnv *env)
{
    size_t len = strlen(CUSTOM_MODE_JSON);
    check_cond(env, run_text(env, CUSTOM_MODE_JSON, len) == CP_REQ_OP_OK
               ? 1 : 0, "custom mode document checks");
    check_cond(env, env->result.questions.count == 1U
               && strcmp(env->result.questions.items[0].condition_name,
                         "load") == 0
               && strcmp(env->result.questions.items[0].source_reference,
                         "brief#load") == 0
               && strcmp(env->result.questions.items[0].prompt,
                         "CUST-1 (brief#load): is the 2 A load continuous or "
                         "peak?") == 0 ? 1 : 0,
               "load current name wins beside custom load-mode name");
    CpRequirementsCheckRequest request;
    init_request(&request, CUSTOM_MODE_JSON, len);
    request.apply_resolution = true;
    copy_text(request.requirement_id, sizeof request.requirement_id, "CUST-1");
    request.point = CP_OPERATING_NOMINAL;
    request.mode = CP_LOAD_MODE_PEAK;
    copy_text(request.resolution_source, sizeof request.resolution_source,
              "engineer:custom");
    check_cond(env, run_request(env, &request) == CP_REQ_OP_OK ? 1 : 0,
               "custom mode resolution succeeds");
    const CpRequirement *req =
        &env->result.document.requirements.requirements[0];
    check_cond(env, env->result.resolution_applied
               && req->cases[0].condition_count == 2U
               && strcmp(req->cases[0].conditions[1].name, "mode_sel") == 0
               && req->cases[0].conditions[1].load_mode == CP_LOAD_MODE_PEAK
               && strcmp(env->result.resolution_trace.condition_name,
                         "load") == 0
               && env->result.resolution_trace.resolved_mode
                    == CP_LOAD_MODE_PEAK
               && env->result.validation.count == 0U
               && env->result.questions.count == 0U ? 1 : 0,
               "custom mode is updated in place with load trace name");
}

static void test_invalid_arguments(TestEnv *env)
{
    CpRequirementsCheckRequest request;
    fill_bytes(&env->result, sizeof env->result, 0xA5U);
    check_cond(env, cp_requirements_check_run(NULL, &env->result)
               == CP_REQ_OP_INVALID_ARGUMENT
               && strcmp(env->result.error.reason, "invalid_argument") == 0
               && result_body_empty(&env->result) ? 1 : 0,
               "null request rejected without partial result");
    init_request(&request, "{}", 2U);
    check_cond(env, cp_requirements_check_run(&request, NULL)
               == CP_REQ_OP_INVALID_ARGUMENT ? 1 : 0,
               "null result rejected");
    cp_requirements_check_init(NULL);
    request.text = NULL;
    request.len = 0U;
    check_cond(env, run_request(env, &request) == CP_REQ_OP_INVALID_ARGUMENT
               && strcmp(env->result.error.reason, "invalid_argument") == 0
               && strcmp(env->result.summary,
                         "Requirements check failed: invalid_argument.") == 0
               && result_body_empty(&env->result) ? 1 : 0,
               "null text rejected and cleared");
    CpRequirementEvidence point;
    set_evidence(&point, "PWR-01", CP_OPERATING_NOMINAL,
                 INT64_C(5000000), CP_UNIT_V);
    init_request(&request, "{}", 2U);
    request.evidence = NULL;
    request.evidence_count = 1U;
    check_cond(env, run_request(env, &request) == CP_REQ_OP_INVALID_ARGUMENT
               && result_body_empty(&env->result) ? 1 : 0,
               "null evidence with count rejected");
    request.evidence = &point;
    request.evidence_count = CP_REQ_OP_MAX_EVIDENCE + 1U;
    check_cond(env, run_request(env, &request) == CP_REQ_OP_INVALID_ARGUMENT
               && result_body_empty(&env->result) ? 1 : 0,
               "overfull evidence budget rejected");
}

static void check_error_json(TestEnv *env, const char *reason,
                             const char *message, // NOLINT(bugprone-easily-swappable-parameters)
                             const char *label)
{
    char expected[512] = {0};
    size_t used = 0U;
    bool built = (bool)(
        append_text(expected, sizeof expected, &used,
                    "\"ok\":false,\"complete\":false,\"truncated\":false,"
                    "\"changed\":false,\"summary\":\"Requirements check "
                    "failed: ")
        && append_text(expected, sizeof expected, &used, reason)
        && append_text(expected, sizeof expected, &used,
                    ".\",\"error\":{\"category\":\"invalid_input\","
                    "\"reason\":\"")
        && append_text(expected, sizeof expected, &used, reason)
        && append_text(expected, sizeof expected, &used, "\",\"message\":\"")
        && append_text(expected, sizeof expected, &used, message)
        && append_text(expected, sizeof expected, &used,
                    "\"},\"brief\":null,\"counts\":{\"requirements\":0,"
                    "\"pass\":0,\"fail\":0,\"not_checked\":0,\"cases_pass\":0,"
                    "\"cases_fail\":0,\"cases_not_checked\":0,\"questions\":0,"
                    "\"resolutions\":0,\"validation_issues\":0},"
                    "\"requirements\":[],\"questions\":[],"
                    "\"resolutions\":[],\"validation\":[]}"));
    check_cond(env, built ? 1 : 0, label);
    check_contains(env, env->json, expected, label);
}

static void test_load_failures(TestEnv *env)
{
    CpRequirementsCheckRequest request;
    init_request(&request, " ", CP_REQ_JSON_MAX_BYTES + 1U);
    check_cond(env, run_request(env, &request) == CP_REQ_OP_LOAD_FAILED
               && strcmp(env->result.error.reason, "limit_exceeded") == 0
               && strcmp(env->result.error.message,
                         "Requirements input rejected: limit_exceeded.") == 0
               && result_body_empty(&env->result) ? 1 : 0,
               "overlong input rejected as limit_exceeded");
    check_cond(env, run_text(env, "{", 1U) == CP_REQ_OP_LOAD_FAILED
               && env->result.load_status == CP_REQ_LOAD_SYNTAX
               && env->result.error.reason[0] != '\0'
               && result_body_empty(&env->result) ? 1 : 0,
               "syntax failure clears result");
    write_report(env);
    check_contains(env, env->json,
        "{\"schema\":\"copperline.requirements.v1\","
        "\"operation\":\"check_requirements\"",
        "error JSON header");
    check_error_json(env, "syntax", "Requirements input rejected: syntax.",
                     "syntax failure JSON");
    check_cond(env, run_text(env,
                   "{\"schema\":\"bad\",\"requirements\":[]}",
                   strlen("{\"schema\":\"bad\",\"requirements\":[]}"))
               == CP_REQ_OP_LOAD_FAILED
               && strcmp(env->result.error.reason, "invalid_schema") == 0
               ? 1 : 0, "invalid schema rejected");
    check_cond(env, run_text(env,
                   "{\"schema\":\"copperline.requirements/1\","
                   "\"requirements\":[{\"id\":\"R\"}]}",
                   strlen("{\"schema\":\"copperline.requirements/1\","
                          "\"requirements\":[{\"id\":\"R\"}]}"))
               == CP_REQ_OP_LOAD_FAILED
               && strcmp(env->result.error.reason, "missing_information") == 0
               && env->result.validation.items[0].issue
                    == CP_REQ_ISSUE_MISSING_SOURCE
               && strcmp(env->result.validation.items[0].requirement_id, "R")
                    == 0 ? 1 : 0, "requirement with only an ID rejected");
}

static bool build_excerpt_doc(TestEnv *env, const char *fragment,
                              size_t fragment_len, size_t *len)
{
    size_t used = 0U;
    env->build[0] = '\0';
    static const char PREFIX[] =
        "{\"schema\":\"copperline.requirements/1\",\"requirements\":[{"
        "\"id\":\"E-1\",\"sources\":[{\"reference\":\"brief#x\","
        "\"excerpt\":\"";
    static const char SUFFIX[] =
        "\"}],\"subject\":\"X\",\"measurement\":\"voltage\","
        "\"limits\":{\"min\":1,\"max\":2,\"unit\":\"V\"},"
        "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":[{"
        "\"name\":\"c\",\"value\":1,\"unit\":\"V\"}]}],"
        "\"verification\":[{\"name\":\"v\",\"kind\":\"bench\","
        "\"required_at\":[\"production\"]}],\"mandatory\":false}]}";
    if (!append_text(env->build, sizeof env->build, &used, PREFIX)
        || used + fragment_len >= sizeof env->build) {
        return false;
    }
    for (size_t i = 0U; i < fragment_len; ++i) {
        env->build[used] = fragment[i];
        used++;
    }
    env->build[used] = '\0';
    if (!append_text(env->build, sizeof env->build, &used, SUFFIX)) {
        return false;
    }
    *len = used;
    return true;
}

static bool load_fixtures(TestEnv *env, const char *dir)
{
    bool have_ambiguous = read_file(dir, "requirements-ambiguous.json",
                                    env->text, sizeof env->text,
                                    &env->amb_len);
    bool have_resolved = read_file(dir, "requirements-resolved.json",
                                   env->text2, sizeof env->text2,
                                   &env->res_len);
    return (bool)(have_ambiguous && have_resolved);
}

static void expect_excerpt_status(TestEnv *env, const char *fragment,
                                  size_t fragment_len, // NOLINT(bugprone-easily-swappable-parameters)
                                  CpRequirementsLoadStatus expected,
                                  const char *label)
{
    size_t len = 0U;
    bool built = build_excerpt_doc(env, fragment, fragment_len, &len);
    check_cond(env, built ? 1 : 0, "excerpt document builds");
    CpRequirementsOperationStatus status = built
        ? run_text(env, env->build, len) : CP_REQ_OP_NONE;
    if (expected == CP_REQ_LOAD_OK) {
        check_cond(env, status == CP_REQ_OP_OK ? 1 : 0, label);
    } else {
        check_cond(env, status == CP_REQ_OP_LOAD_FAILED
                   && env->result.load_status == expected
                   && env->result.validation.count
                        == (expected == CP_REQ_LOAD_INVALID_REQUIREMENT
                            ? 1U : 0U)
                   && rejected_body_empty(&env->result) ? 1 : 0, label);
    }
}

static const char ESCAPING_JSON[] =
    "{\"schema\":\"copperline.requirements/1\",\"requirements\":[{"
    "\"id\":\"ESC-1\",\"sources\":[{\"reference\":\"br\\\"ie\\\\f#load\","
    "\"excerpt\":\"The \\\"supply\\\" \\\\ path delivers 2 \\u0041.\"}],"
    "\"subject\":\"+5\\\"V\\\\\",\"measurement\":\"steady_state_voltage\","
    "\"limits\":{\"min\":4.75,\"max\":5.25,\"unit\":\"V\"},"
    "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":[{"
    "\"name\":\"load\",\"min\":2,\"max\":2,\"unit\":\"A\"}]}],"
    "\"verification\":[{\"name\":\"bench:dc\",\"kind\":\"bench\","
    "\"required_at\":[\"production\"]}],\"mandatory\":false}]}";

static void test_escaping_document(TestEnv *env)
{
    size_t len = strlen(ESCAPING_JSON);
    check_cond(env, run_text(env, ESCAPING_JSON, len) == CP_REQ_OP_OK ? 1 : 0,
               "escaped strings document loads and checks");
    const CpQuestion *q = &env->result.questions.items[0];
    check_cond(env, env->result.questions.count == 1U
               && strcmp(q->subject, "+5\"V\\") == 0
               && strcmp(q->source_reference, "br\"ie\\f#load") == 0
               && strcmp(q->source_excerpt,
                         "The \"supply\" \\ path delivers 2 A.") == 0 ? 1 : 0,
               "escaped input strings decode exactly");
    write_report(env);
    check_contains(env, env->json,
        "\"subject\":\"+5\\\"V\\\\\",\"measurement\":\"steady_state_voltage\"",
        "escaped subject JSON");
    check_contains(env, env->json,
        "\"source_reference\":\"br\\\"ie\\\\f#load\","
        "\"source_excerpt\":\"The \\\"supply\\\" \\\\ path delivers 2 A.\"",
        "escaped question JSON");
    check_contains(env, env->json,
        "\"prompt\":\"ESC-1 (br\\\"ie\\\\f#load): is the 2 A load continuous "
        "or peak?\"",
        "escaped prompt JSON");
}

static void test_utf8_and_control_inputs(TestEnv *env)
{
    static const char RAW_BAD[] = "a\xFF" "b";
    static const char RAW_UTF8[] = "a\xC3\xA9" "b";
    expect_excerpt_status(env, RAW_BAD, sizeof RAW_BAD - 1U,
                          CP_REQ_LOAD_ENCODING, "raw invalid UTF-8 rejected");
    expect_excerpt_status(env, RAW_UTF8, sizeof RAW_UTF8 - 1U,
                          CP_REQ_LOAD_INVALID_REQUIREMENT,
                          "raw non-ASCII UTF-8 rejected by field rule");
    expect_excerpt_status(env, "a\\u00e9b", 8U,
                          CP_REQ_LOAD_INVALID_REQUIREMENT,
                          "escaped non-ASCII rejected by field rule");
    expect_excerpt_status(env, "a\\uD800b", 8U, CP_REQ_LOAD_ENCODING,
                          "lone surrogate rejected as encoding");
    expect_excerpt_status(env, "a\\u0000b", 8U, CP_REQ_LOAD_INVALID_VALUE,
                          "escaped embedded NUL rejected");
    expect_excerpt_status(env, "a\\u0001b", 8U,
                          CP_REQ_LOAD_INVALID_REQUIREMENT,
                          "escaped control rejected by field rule");
    size_t len = 0U;
    check_cond(env, build_excerpt_doc(env, "a\\u0041b", 8U, &len)
               && run_text(env, env->build, len) == CP_REQ_OP_OK
               && strcmp(env->result.document.requirements.requirements[0]
                             .sources[0].excerpt, "aAb") == 0 ? 1 : 0,
               "escaped ASCII decodes through operation");
}

static bool build_many_ambiguous(TestEnv *env, size_t *len)
{
    size_t used = 0U;
    env->build[0] = '\0';
    for (size_t i = 0U; i < CP_REQ_MAX_REQUIREMENTS; ++i) {
        char id[8] = {0};
        id[0] = 'R';
        id[1] = '-';
        id[2] = (char)('0' + (int)(i / 10U));
        id[3] = (char)('0' + (int)(i % 10U));
        bool ok = (bool)(
            append_text(env->build, sizeof env->build, &used,
                        i > 0U ? "," : "")
            && append_text(env->build, sizeof env->build, &used,
                "{\"id\":\"")
            && append_text(env->build, sizeof env->build, &used, id)
            && append_text(env->build, sizeof env->build, &used,
                "\",\"sources\":[{\"reference\":\"brief#load\"}],"
                "\"subject\":\"X\",\"measurement\":\"steady_state_voltage\","
                "\"limits\":{\"min\":4,\"max\":6,\"unit\":\"V\"},"
                "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":["
                "{\"name\":\"load\",\"min\":1,\"max\":1,\"unit\":\"A\"}]}],"
                "\"verification\":[{\"name\":\"bench:dc\",\"kind\":\"bench\","
                "\"required_at\":[\"production\"]}],\"mandatory\":false}"));
        if (!ok) {
            return false;
        }
    }
    char json[65536] = {0};
    if (!build_document(json, sizeof json, len, env->build, NULL)) {
        return false;
    }
    copy_text(env->build, sizeof env->build, json);
    return true;
}

static bool append_condition(char *out, size_t cap, size_t *used, size_t index)
{
    char name[8] = {0};
    name[0] = 'c';
    name[1] = (char)('0' + (int)(index / 10U));
    name[2] = (char)('0' + (int)(index % 10U));
    return (bool)(
        append_text(out, cap, used, ",")
        && append_text(out, cap, used, "{\"name\":\"")
        && append_text(out, cap, used, name)
        && append_text(out, cap, used,
            "\",\"min\":1,\"max\":1,\"unit\":\"V\"}"));
}

static bool build_full_case_document(TestEnv *env, size_t *len)
{
    static const char PREFIX[] =
        "{\"schema\":\"copperline.requirements/1\",\"requirements\":[{"
        "\"id\":\"FULL-1\",\"sources\":[{\"reference\":\"brief#load\"}],"
        "\"subject\":\"X\",\"measurement\":\"voltage\","
        "\"limits\":{\"min\":4,\"max\":6,\"unit\":\"V\"},"
        "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":[{"
        "\"name\":\"load\",\"min\":2,\"max\":2,\"unit\":\"A\"}";
    static const char SUFFIX[] =
        "]}],\"verification\":[{\"name\":\"v\",\"kind\":\"bench\","
        "\"required_at\":[\"production\"]}],\"mandatory\":false}]}";
    size_t used = 0U;
    env->build[0] = '\0';
    if (!append_text(env->build, sizeof env->build, &used, PREFIX)) {
        return false;
    }
    for (size_t i = 1U; i < CP_REQ_MAX_CONDITIONS; ++i) {
        if (!append_condition(env->build, sizeof env->build, &used, i)) {
            return false;
        }
    }
    if (!append_text(env->build, sizeof env->build, &used, SUFFIX)) {
        return false;
    }
    *len = used;
    return true;
}

static void make_index_id(char out[8], char prefix, size_t index) // NOLINT(bugprone-easily-swappable-parameters)
{
    out[0] = prefix;
    out[1] = '-';
    out[2] = (char)('0' + (int)((index / 10U) % 10U));
    out[3] = (char)('0' + (int)(index % 10U));
    out[4] = '\0';
}

static bool append_capacity_requirement(char *out, size_t cap, size_t *used,
                                        size_t index)
{
    char id[8] = {0};
    make_index_id(id, 'R', index);
    return (bool)(
        append_text(out, cap, used, index > 0U ? "," : "")
        && append_text(out, cap, used, "{\"id\":\"")
        && append_text(out, cap, used, id)
        && append_text(out, cap, used,
            "\",\"sources\":[{\"reference\":\"brief#x\"}],"
            "\"subject\":\"X\",\"measurement\":\"voltage\","
            "\"limits\":{\"min\":1,\"max\":2,\"unit\":\"V\"},"
            "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":["
            "{\"name\":\"mode\",\"kind\":\"load_mode\","
            "\"mode\":\"continuous\"}]}")
        && append_text(out, cap, used, index > 0U ? "" :
            ",{\"point\":\"transient\",\"conditions\":["
            "{\"name\":\"mode\",\"kind\":\"load_mode\","
            "\"mode\":\"unspecified\"}]}")
        && append_text(out, cap, used,
            "],\"verification\":[{\"name\":\"v\",\"kind\":\"bench\","
            "\"required_at\":[\"production\"]}],\"mandatory\":false}"));
}

static bool append_trace(char *out, size_t cap, size_t *used, size_t index)
{
    char id[8] = {0};
    make_index_id(id, 'R', index);
    return (bool)(
        append_text(out, cap, used, index > 0U ? "," : "")
        && append_text(out, cap, used, "{\"requirement_id\":\"")
        && append_text(out, cap, used, id)
        && append_text(out, cap, used,
            "\",\"source_reference\":\"\",\"source_excerpt\":\"\","
            "\"subject\":\"X\",\"point\":\"nominal\","
            "\"condition_name\":\"mode\",\"resolved_mode\":\"continuous\","
            "\"resolution_source\":\"engineer:r\"}"));
}

static bool build_trace_capacity_document(TestEnv *env, size_t *len)
{
    char traces[16384] = {0};
    char reqs[32768] = {0};
    size_t used = 0U;
    size_t req_used = 0U;
    for (size_t i = 0U; i < CP_REQ_MAX_RESOLUTIONS; ++i) {
        if (!append_trace(traces, sizeof traces, &used, i)
            || !append_capacity_requirement(reqs, sizeof reqs, &req_used,
                                            i)) {
            return false;
        }
    }
    return build_document(env->build, sizeof env->build, len, reqs, traces);
}

static void test_capacity_truncation_and_writer(TestEnv *env)
{
    size_t len = 0U;
    check_cond(env, build_many_ambiguous(env, &len)
               && run_text(env, env->build, len) == CP_REQ_OP_OK ? 1 : 0,
               "thirty-two ambiguous requirements check");
    check_cond(env, !env->result.complete
               && env->result.questions.truncated
               && env->result.questions.count == CP_REQ_MAX_QUESTIONS
               && env->result.validation.count == CP_REQ_MAX_REQUIREMENTS
               && env->result.evaluation_count == CP_REQ_MAX_REQUIREMENTS
               && env->result.counts.requirements == CP_REQ_MAX_REQUIREMENTS
               && env->result.counts.not_checked == CP_REQ_MAX_REQUIREMENTS
               && env->result.counts.cases_not_checked == 32U
               && env->result.evaluations[0].case_count == 1U
               && env->result.evaluations[0].cases[0].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && env->result.counts.questions == CP_REQ_MAX_QUESTIONS
               && env->result.counts.validation_issues
                    == CP_REQ_MAX_REQUIREMENTS ? 1 : 0,
               "question truncation sets complete false");
    size_t json_len = 0U;
    check_cond(env, cp_requirements_check_write_json(&env->result, env->json,
                                                     sizeof env->json,
                                                     &json_len)
               && json_len == strlen(env->json) && json_len > 0U
               && json_len < sizeof env->json ? 1 : 0,
               "large report fits fixed output budget");
    check_contains(env, env->json,
        "\"ok\":false,\"complete\":false,\"truncated\":true,\"changed\":false,"
        "\"incomplete_reason\":\"question_limit\"",
        "truncated report header");
    check_contains(env, env->json,
        "\"summary\":\"Requirements check: 32 requirements, 0 pass, 0 fail, "
        "32 not checked, 16 questions, 0 resolutions, 32 validation issues.\"",
        "truncated report summary");
    fill_bytes(env->json2, sizeof env->json2, (unsigned char)'Z');
    size_t out_len = 1U;
    check_cond(env, !cp_requirements_check_write_json(
                        &env->result, env->json2, json_len, &out_len)
               && env->json2[0] == '\0' && out_len == 0U ? 1 : 0,
               "short output buffer fails and clears output");
    check_cond(env, cp_requirements_check_write_json(
                        &env->result, env->json2, json_len + 1U, &out_len)
               && out_len == json_len
               && strcmp(env->json, env->json2) == 0 ? 1 : 0,
               "exact output buffer succeeds deterministically");
    cp_requirements_check_init(&env->result);
    check_cond(env, !cp_requirements_check_write_json(
                        &env->result, env->json2, sizeof env->json2, &out_len)
               && env->json2[0] == '\0' && out_len == 0U ? 1 : 0,
               "unrun result does not serialize");
    check_cond(env, !cp_requirements_check_write_json(
                        NULL, env->json2, sizeof env->json2, &out_len)
               && !cp_requirements_check_write_json(
                        &env->result, NULL, sizeof env->json2, &out_len)
               && !cp_requirements_check_write_json(
                        &env->result, env->json2, sizeof env->json2, NULL)
               ? 1 : 0, "writer rejects null arguments");
}

static void test_writer_escaping(TestEnv *env)
{
    cp_requirements_check_init(&env->result);
    env->result.status = CP_REQ_OP_OK;
    env->result.complete = true;
    static const unsigned char summary[] = {
        'A', '"', 'B', '\\', 'C', '\n', 'D', 0x01U, 'E', 0xC3U, 0xA9U, 0U
    };
    for (size_t i = 0U; i < sizeof summary; ++i) {
        env->result.summary[i] = (char)summary[i];
    }
    size_t len = 0U;
    check_cond(env, cp_requirements_check_write_json(
                        &env->result, env->json, sizeof env->json, &len)
               && len == strlen(env->json) ? 1 : 0,
               "writer escapes manual summary");
    check_contains(env, env->json,
        "\"summary\":\"A\\\"B\\\\C\\u000aD\\u0001E\xC3\xA9\"",
        "writer control, quote, backslash and UTF-8 bytes");
    for (size_t i = 0U; i < CP_REQ_OP_SUMMARY_CAP; ++i) {
        env->result.summary[i] = 'a';
    }
    fill_bytes(env->json2, sizeof env->json2, (unsigned char)'Q');
    len = 7U;
    check_cond(env, !cp_requirements_check_write_json(
                        &env->result, env->json2, sizeof env->json2, &len)
               && env->json2[0] == '\0' && len == 0U ? 1 : 0,
               "unterminated string fails serialization without partial JSON");
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void expect_resolution_failure(TestEnv *env, const char *text,
                                      size_t len, const char *id,
                                      CpOperatingPoint point, CpLoadMode mode,
                                      const char *source,
                                      CpRequirementIssue issue,
                                      const char *label)
{
    CpRequirementsCheckRequest request;
    init_request(&request, text, len);
    request.apply_resolution = true;
    copy_text(request.requirement_id, sizeof request.requirement_id, id);
    request.point = point;
    request.mode = mode;
    copy_text(request.resolution_source, sizeof request.resolution_source,
              source);
    copy_text(env->copy, sizeof env->copy, text);
    CpRequirementsOperationStatus status = run_request(env, &request);
    check_cond(env, status == CP_REQ_OP_RESOLUTION_FAILED
               && env->result.resolution_issue == issue
               && strcmp(env->result.error.reason,
                         cp_requirement_issue_name(issue)) == 0
               && !env->result.resolution_applied
               && result_body_empty(&env->result)
               && memcmp(env->copy, text, len) == 0 ? 1 : 0, label);
}

static void test_resolution_failures(TestEnv *env, const char *ambiguous,
                                     size_t amb_len, const char *resolved,
                                     size_t res_len)
{
    expect_resolution_failure(env, ambiguous, amb_len, "NOPE",
        CP_OPERATING_NOMINAL, CP_LOAD_MODE_CONTINUOUS, "engineer:r",
        CP_REQ_ISSUE_UNKNOWN_REQUIREMENT, "unknown requirement refused");
    expect_resolution_failure(env, ambiguous, amb_len, "PWR-01",
        CP_OPERATING_WORST_CASE, CP_LOAD_MODE_CONTINUOUS, "engineer:r",
        CP_REQ_ISSUE_UNKNOWN_CASE, "unknown case refused");
    expect_resolution_failure(env, ambiguous, amb_len, "PWR-01",
        CP_OPERATING_NOMINAL, CP_LOAD_MODE_UNSPECIFIED, "engineer:r",
        CP_REQ_ISSUE_INVALID_LOAD_MODE, "invalid resolution mode refused");
    expect_resolution_failure(env, ambiguous, amb_len, "PWR-01",
        CP_OPERATING_NOMINAL, CP_LOAD_MODE_CONTINUOUS, "",
        CP_REQ_ISSUE_MISSING_RESOLUTION_SOURCE,
        "missing resolution source refused");
    expect_resolution_failure(env, resolved, res_len, "PWR-01",
        CP_OPERATING_NOMINAL, CP_LOAD_MODE_CONTINUOUS, "engineer:r",
        CP_REQ_ISSUE_NOT_AMBIGUOUS, "resolved case is not ambiguous");
    write_report(env);
    check_contains(env, env->json,
        "\"ok\":false,\"complete\":false,\"truncated\":false,"
        "\"changed\":false,\"summary\":\"Requirements check failed: "
        "not_ambiguous.\",\"error\":{\"category\":\"invalid_input\","
        "\"reason\":\"not_ambiguous\",\"message\":\"The load-mode resolution "
        "was rejected: not_ambiguous.\"}",
        "resolution failure JSON");
    check_cond(env, run_text(env, resolved, res_len) == CP_REQ_OP_OK ? 1 : 0,
               "resolved fixture checks after refusal");
}

static const char COLLISION_JSON[] =
    "{\"schema\":\"copperline.requirements/1\",\"requirements\":[{"
    "\"id\":\"COL-1\",\"sources\":[{\"reference\":\"brief#load\"}],"
    "\"subject\":\"X\",\"measurement\":\"voltage\","
    "\"limits\":{\"min\":1,\"max\":2,\"unit\":\"V\"},"
    "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":[{"
    "\"name\":\"load\",\"min\":2,\"max\":2,\"unit\":\"A\"},{"
    "\"name\":\"load_mode\",\"min\":1,\"max\":1,\"unit\":\"V\"}]}],"
    "\"verification\":[{\"name\":\"v\",\"kind\":\"bench\","
    "\"required_at\":[\"production\"]}],\"mandatory\":false}]}";

static void test_resolution_capacity_failures(TestEnv *env)
{
    size_t len = strlen(COLLISION_JSON);
    expect_resolution_failure(env, COLLISION_JSON, len, "COL-1",
        CP_OPERATING_NOMINAL, CP_LOAD_MODE_CONTINUOUS, "engineer:r",
        CP_REQ_ISSUE_DUPLICATE_CONDITION,
        "default load_mode name collision refused");
    check_cond(env, build_full_case_document(env, &len)
               ? 1 : 0, "full condition document builds");
    expect_resolution_failure(env, env->build, len, "FULL-1",
        CP_OPERATING_NOMINAL, CP_LOAD_MODE_CONTINUOUS, "engineer:r",
        CP_REQ_ISSUE_LIMIT_EXCEEDED, "full condition capacity refused");
    check_cond(env, build_trace_capacity_document(env, &len) ? 1 : 0,
               "full trace capacity document builds");
    expect_resolution_failure(env, env->build, len, "R-00",
        CP_OPERATING_TRANSIENT, CP_LOAD_MODE_CONTINUOUS, "engineer:r",
        CP_REQ_ISSUE_LIMIT_EXCEEDED, "full resolution capacity refused");
}

static bool emit_result(TestEnv *env, const char *dir, const char *name)
{
    size_t len = 0U;
    if (!cp_requirements_check_write_json(&env->result, env->json,
                                          sizeof env->json, &len)) {
        return false;
    }
    return write_file(dir, name, env->json, len);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static CpRequirementsOperationStatus emit_resolution_request(TestEnv *env,
    const char *json, size_t len, const char *id, CpOperatingPoint point,
    CpLoadMode mode, const char *source)
{
    CpRequirementsCheckRequest request;
    init_request(&request, json, len);
    request.apply_resolution = true;
    copy_text(request.requirement_id, sizeof request.requirement_id, id);
    request.point = point;
    request.mode = mode;
    copy_text(request.resolution_source, sizeof request.resolution_source,
              source);
    return run_request(env, &request);
}

static bool emit_fixture_reports(TestEnv *env, const char *dir)
{
    if (env->result.status != CP_REQ_OP_OK) {
        return false;
    }
    if (!emit_result(env, dir, "ambiguous-check.json")) {
        return false;
    }
    if (run_text(env, env->text2, env->res_len) != CP_REQ_OP_OK
        || !emit_result(env, dir, "resolved-check.json")) {
        return false;
    }
    CpRequirementEvidence points[2];
    set_evidence(&points[0], "PWR-01", CP_OPERATING_NOMINAL,
                 INT64_C(5000000), CP_UNIT_V);
    set_evidence(&points[1], "PWR-01", CP_OPERATING_WORST_CASE,
                 INT64_C(5400000), CP_UNIT_V);
    CpRequirementsCheckRequest request;
    init_request(&request, env->text2, env->res_len);
    request.evidence = points;
    request.evidence_count = 2U;
    if (run_request(env, &request) != CP_REQ_OP_OK
        || !emit_result(env, dir, "resolved-evidence.json")) {
        return false;
    }
    if (emit_resolution_request(env, env->text, env->amb_len, "PWR-01",
            CP_OPERATING_NOMINAL, CP_LOAD_MODE_CONTINUOUS,
            "engineer:review-1") != CP_REQ_OP_OK
        || !emit_result(env, dir, "ambiguous-resolution.json")) {
        return false;
    }
    return true;
}

static bool emit_error_reports(TestEnv *env, const char *dir)
{
    if (run_text(env, "{", 1U) != CP_REQ_OP_LOAD_FAILED
        || !emit_result(env, dir, "failure-syntax.json")) {
        return false;
    }
    if (emit_resolution_request(env, env->text2, env->res_len, "PWR-01",
            CP_OPERATING_NOMINAL, CP_LOAD_MODE_CONTINUOUS, "engineer:r")
        != CP_REQ_OP_RESOLUTION_FAILED
        || !emit_result(env, dir, "failure-resolution.json")) {
        return false;
    }
    size_t len = strlen(ESCAPING_JSON);
    if (run_text(env, ESCAPING_JSON, len) != CP_REQ_OP_OK
        || !emit_result(env, dir, "escaping.json")) {
        return false;
    }
    if (!build_many_ambiguous(env, &len)
        || run_text(env, env->build, len) != CP_REQ_OP_OK
        || !emit_result(env, dir, "truncated-questions.json")) {
        return false;
    }
    return true;
}

static int emit_reports(TestEnv *env, const char *dir, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *fixture_dir)
{
    if (!load_fixtures(env, fixture_dir)) {
        return 1;
    }
    if (run_text(env, env->text, env->amb_len) != CP_REQ_OP_OK) {
        return 1;
    }
    bool ok = (bool)(emit_fixture_reports(env, dir)
                     && emit_error_reports(env, dir));
    if (!ok) {
        return 1;
    }
    if (puts("PASS requirements operation emit") == EOF) {
        return 1;
    }
    return 0;
}

static const char TWO_LIMIT_JSON[] =
    "{\"schema\":\"copperline.requirements/1\",\"requirements\":[{"
    "\"id\":\"R-5V\",\"sources\":[{\"reference\":\"brief#input\"}],"
    "\"subject\":\"+5V\",\"measurement\":\"steady_state_voltage\","
    "\"limits\":{\"min\":4.75,\"max\":5.25,\"unit\":\"V\"},"
    "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":[{"
    "\"name\":\"input\",\"min\":24,\"max\":24,\"unit\":\"V\"}]}],"
    "\"verification\":[{\"name\":\"bench:dc\",\"kind\":\"bench\","
    "\"required_at\":[\"production\"]}],\"mandatory\":false},"
    "{\"id\":\"R-3V3\",\"sources\":[{\"reference\":\"brief#input\"}],"
    "\"subject\":\"+3V3\",\"measurement\":\"steady_state_voltage\","
    "\"limits\":{\"min\":3.135,\"max\":3.465,\"unit\":\"V\"},"
    "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":[{"
    "\"name\":\"input\",\"min\":24,\"max\":24,\"unit\":\"V\"}]}],"
    "\"verification\":[{\"name\":\"bench:dc\",\"kind\":\"bench\","
    "\"required_at\":[\"production\"]}],\"mandatory\":false}]}";

static const char TWO_AMBIGUOUS_CASE_JSON[] =
    "{\"schema\":\"copperline.requirements/1\","
    "\"brief\":\"fixtures/requirements/brief.md\",\"requirements\":[{"
    "\"id\":\"PWR-01\",\"sources\":[{\"reference\":\"brief#load\","
    "\"excerpt\":\"The supply shall deliver 2 A.\"}],\"subject\":\"+5V\","
    "\"measurement\":\"steady_state_voltage\","
    "\"limits\":{\"min\":4.75,\"max\":5.25,\"unit\":\"V\"},"
    "\"operating_points\":["
    "{\"point\":\"nominal\",\"conditions\":["
    "{\"name\":\"load\",\"min\":2,\"max\":2,\"unit\":\"A\"}]},"
    "{\"point\":\"transient\",\"conditions\":["
    "{\"name\":\"load\",\"min\":3,\"max\":3,\"unit\":\"A\"}]}],"
    "\"verification\":[{\"name\":\"bench:dc\",\"kind\":\"bench\","
    "\"required_at\":[\"production\"]}],\"mandatory\":false}]}";

static bool append_case_json(char *out, size_t cap, size_t *used, // NOLINT(bugprone-easily-swappable-parameters)
                             const char *point, const char *load,
                             const char *mode)
{
    if (!append_text(out, cap, used, "{\"point\":\"")
        || !append_text(out, cap, used, point)
        || !append_text(out, cap, used,
                        "\",\"conditions\":[{\"name\":\"load\",\"min\":")
        || !append_text(out, cap, used, load)
        || !append_text(out, cap, used, ",\"max\":")
        || !append_text(out, cap, used, load)
        || !append_text(out, cap, used, ",\"unit\":\"A\"}")) {
        return false;
    }
    if (mode != NULL) {
        if (!append_text(out, cap, used,
                         ",{\"name\":\"load_mode\","
                         "\"kind\":\"load_mode\",\"mode\":\"")
            || !append_text(out, cap, used, mode)
            || !append_text(out, cap, used, "\"}")) {
            return false;
        }
    }
    return append_text(out, cap, used, "]}");
}

static bool build_two_case_doc(TestEnv *env, bool nominal_resolved, // NOLINT(bugprone-easily-swappable-parameters)
                               bool transient_resolved, size_t *len)
{
    size_t used = 0U;
    env->build[0] = '\0';
    bool ok = append_text(env->build, sizeof env->build, &used,
        "{\"schema\":\"copperline.requirements/1\","
        "\"brief\":\"fixtures/requirements/brief.md\",\"requirements\":[{"
        "\"id\":\"PWR-01\",\"sources\":[{\"reference\":\"brief#load\","
        "\"excerpt\":\"The supply shall deliver 2 A.\"}],\"subject\":\"+5V\","
        "\"measurement\":\"steady_state_voltage\","
        "\"limits\":{\"min\":4.75,\"max\":5.25,\"unit\":\"V\"},"
        "\"operating_points\":[");
    if (!ok) {
        return false;
    }
    ok = (bool)(
        append_case_json(env->build, sizeof env->build, &used,
                         "nominal", "2",
                         nominal_resolved ? "continuous" : NULL)
        && append_text(env->build, sizeof env->build, &used, ",")
        && append_case_json(env->build, sizeof env->build, &used,
                            "transient", "3",
                            transient_resolved ? "peak" : NULL)
        && append_text(env->build, sizeof env->build, &used,
            "],\"verification\":[{\"name\":\"bench:dc\","
            "\"kind\":\"bench\",\"required_at\":[\"production\"]}],\"mandatory\":false}]}"));
    if (!ok) {
        return false;
    }
    *len = used;
    return true;
}

static bool build_many_simple_requirements(TestEnv *env, size_t count,
                                           size_t *len)
{
    if (count == 0U || count > CP_REQ_MAX_REQUIREMENTS) {
        return false;
    }
    size_t used = 0U;
    env->build[0] = '\0';
    bool ok = append_text(env->build, sizeof env->build, &used,
        "{\"schema\":\"copperline.requirements/1\",\"requirements\":[");
    for (size_t i = 0U; ok && i < count; ++i) {
        char id[8] = {0};
        make_index_id(id, 'R', i);
        ok = (bool)(
            append_text(env->build, sizeof env->build, &used,
                        i > 0U ? "," : "")
            && append_text(env->build, sizeof env->build, &used,
                           "{\"id\":\"")
            && append_text(env->build, sizeof env->build, &used, id)
            && append_text(env->build, sizeof env->build, &used,
                "\",\"sources\":[{\"reference\":\"brief#input\"}],"
                "\"subject\":\"X\",\"measurement\":\"voltage\","
                "\"limits\":{\"min\":4,\"max\":6,\"unit\":\"V\"},"
                "\"operating_points\":[{\"point\":\"nominal\","
                "\"conditions\":[{\"name\":\"input\",\"min\":24,"
                "\"max\":24,\"unit\":\"V\"}]}],"
                "\"verification\":[{\"name\":\"bench:dc\","
                "\"kind\":\"bench\",\"required_at\":[\"production\"]}],\"mandatory\":false}"));
    }
    if (ok) {
        ok = append_text(env->build, sizeof env->build, &used, "]}");
    }
    if (ok) {
        *len = used;
    }
    return ok;
}

static bool append_ambiguous_case(char *out, size_t cap, size_t *used,
                                  size_t case_index)
{
    static const char *const points[CP_REQ_MAX_CASES] = {
        "nominal", "worst_case", "transient"
    };
    if (case_index >= CP_REQ_MAX_CASES) {
        return false;
    }
    return (bool)(
        append_text(out, cap, used, "{\"point\":\"")
        && append_text(out, cap, used, points[case_index])
        && append_text(out, cap, used,
            "\",\"conditions\":[{\"name\":\"load\",\"min\":2,"
            "\"max\":2,\"unit\":\"A\"}]}"));
}

static bool build_ambiguous_grid(TestEnv *env, size_t req_count, // NOLINT(bugprone-easily-swappable-parameters)
                                 size_t case_count, size_t *len)
{
    if (req_count == 0U || req_count > CP_REQ_MAX_REQUIREMENTS
        || case_count == 0U || case_count > CP_REQ_MAX_CASES) {
        return false;
    }
    size_t used = 0U;
    env->build[0] = '\0';
    bool ok = append_text(env->build, sizeof env->build, &used,
        "{\"schema\":\"copperline.requirements/1\",\"requirements\":[");
    for (size_t i = 0U; ok && i < req_count; ++i) {
        char id[8] = {0};
        make_index_id(id, 'R', i);
        ok = (bool)(
            append_text(env->build, sizeof env->build, &used,
                        i > 0U ? "," : "")
            && append_text(env->build, sizeof env->build, &used,
                           "{\"id\":\"")
            && append_text(env->build, sizeof env->build, &used, id)
            && append_text(env->build, sizeof env->build, &used,
                "\",\"sources\":[{\"reference\":\"brief#load\","
                "\"excerpt\":\"The supply shall deliver 2 A.\"}],"
                "\"subject\":\"+5V\",\"measurement\":\"voltage\","
                "\"limits\":{\"min\":4,\"max\":6,\"unit\":\"V\"},"
                "\"operating_points\":["));
        for (size_t c = 0U; ok && c < case_count; ++c) {
            ok = (bool)(
                append_text(env->build, sizeof env->build, &used,
                            c > 0U ? "," : "")
                && append_ambiguous_case(env->build, sizeof env->build,
                                         &used, c));
        }
        if (ok) {
            ok = append_text(env->build, sizeof env->build, &used,
                "],\"verification\":[{\"name\":\"bench:dc\","
                "\"kind\":\"bench\",\"required_at\":[\"production\"]}],\"mandatory\":false}");
        }
    }
    if (ok) {
        ok = append_text(env->build, sizeof env->build, &used, "]}");
    }
    if (ok) {
        *len = used;
    }
    return ok;
}

static void test_evidence_binding_isolation(TestEnv *env)
{
    size_t len = strlen(TWO_LIMIT_JSON);
    CpRequirementEvidence items[2];
    set_evidence(&items[0], "R-5V", CP_OPERATING_NOMINAL,
                 INT64_C(5000000), CP_UNIT_V);
    set_evidence(&items[1], "R-3V3", CP_OPERATING_NOMINAL,
                 INT64_C(3300000), CP_UNIT_V);
    check_cond(env, run_with_evidence(env, TWO_LIMIT_JSON, len, NULL, 0U)
               == CP_REQ_OP_OK
               && env->result.evaluations[0].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && env->result.evaluations[1].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && env->result.counts.not_checked == 2U
               && env->result.counts.cases_not_checked == 2U ? 1 : 0,
               "no evidence leaves both requirements not checked");
    check_cond(env, run_with_evidence(env, TWO_LIMIT_JSON, len, items, 1U)
               == CP_REQ_OP_OK
               && env->result.evaluations[0].state == CP_EVIDENCE_PASS
               && env->result.evaluations[1].state
                    == CP_EVIDENCE_NOT_CHECKED
               && env->result.evaluations[1].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && !env->result.evaluations[1].cases[0].has_measured
               && env->result.counts.pass == 1U
               && env->result.counts.fail == 0U
               && env->result.counts.not_checked == 1U
               && env->result.counts.cases_not_checked == 1U ? 1 : 0,
               "R-5V evidence leaves R-3V3 missing_measurement");
    set_evidence(&items[0], "R-3V3", CP_OPERATING_NOMINAL,
                 INT64_C(5000000), CP_UNIT_V);
    check_cond(env, run_with_evidence(env, TWO_LIMIT_JSON, len, items, 1U)
               == CP_REQ_OP_OK
               && env->result.evaluations[0].state
                    == CP_EVIDENCE_NOT_CHECKED
               && env->result.evaluations[0].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && env->result.evaluations[1].state == CP_EVIDENCE_FAIL
               && env->result.evaluations[1].reason
                    == CP_EVIDENCE_REASON_ABOVE_MAX
               && env->result.counts.fail == 1U
               && env->result.counts.pass == 0U
               && env->result.counts.not_checked == 1U ? 1 : 0,
               "5 V bound to R-3V3 fails while R-5V stays missing");
}

static void test_evidence_binding_serialized(TestEnv *env)
{
    size_t len = strlen(TWO_LIMIT_JSON);
    CpRequirementEvidence items[2];
    set_evidence(&items[0], "R-5V", CP_OPERATING_NOMINAL,
                 INT64_C(5000000), CP_UNIT_V);
    set_evidence(&items[1], "R-3V3", CP_OPERATING_NOMINAL,
                 INT64_C(3300000), CP_UNIT_V);
    check_cond(env, run_with_evidence(env, TWO_LIMIT_JSON, len, items, 1U)
               == CP_REQ_OP_OK ? 1 : 0,
               "serialized evidence check succeeds");
    write_report(env);
    check_contains(env, env->json,
        "\"summary\":\"Requirements check: 2 requirements, 1 pass, 0 fail, "
        "1 not checked, 0 questions, 0 resolutions, 0 validation issues.\"",
        "binding JSON summary");
    check_contains(env, env->json,
        "\"brief\":null,\"counts\":{\"requirements\":2,\"pass\":1,"
        "\"fail\":0,\"not_checked\":1,\"cases_pass\":1,\"cases_fail\":0,"
        "\"cases_not_checked\":1,\"questions\":0,\"resolutions\":0,"
        "\"validation_issues\":0}", "binding JSON brief null and counts");
    check_contains(env, env->json,
        "\"requirements\":[{\"id\":\"R-5V\",\"subject\":\"+5V\","
        "\"measurement\":\"steady_state_voltage\",\"mandatory\":false,"
        "\"state\":\"pass\",\"reason\":\"none\",\"cases\":["
        "{\"point\":\"nominal\",\"state\":\"pass\","
        "\"reason\":\"none\",\"measured\":\"5 V\"}]},"
        "{\"id\":\"R-3V3\",\"subject\":\"+3V3\","
        "\"measurement\":\"steady_state_voltage\",\"mandatory\":false,"
        "\"state\":\"not_checked\",\"reason\":\"missing_measurement\","
        "\"cases\":[{\"point\":\"nominal\",\"state\":\"not_checked\","
        "\"reason\":\"missing_measurement\",\"measured\":null}]}]",
        "binding JSON requirement states and measured");
    check_cond(env, run_with_evidence(env, TWO_LIMIT_JSON, len, items, 2U)
               == CP_REQ_OP_OK
               && env->result.evaluations[0].state == CP_EVIDENCE_PASS
               && env->result.evaluations[1].state == CP_EVIDENCE_PASS
               && env->result.counts.pass == 2U
               && env->result.counts.cases_pass == 2U ? 1 : 0,
               "matching evidence passes both requirements");
}

static void test_evidence_case_selection(TestEnv *env)
{
    size_t len = 0U;
    check_cond(env, build_two_case_doc(env, true, true, &len) ? 1 : 0,
               "case selection document builds");
    CpRequirementEvidence item;
    set_evidence(&item, "PWR-01", CP_OPERATING_TRANSIENT,
                 INT64_C(5000000), CP_UNIT_V);
    check_cond(env, run_with_evidence(env, env->build, len, &item, 1U)
               == CP_REQ_OP_OK
               && env->result.evaluations[0].state
                    == CP_EVIDENCE_NOT_CHECKED
               && env->result.evaluations[0].cases[0].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && env->result.evaluations[0].cases[1].state
                    == CP_EVIDENCE_PASS ? 1 : 0,
               "evidence for one declared case is not applied to another");
}

static void test_evidence_limits_boundaries(TestEnv *env)
{
    typedef struct {
        const char *id;
        int64_t micro;
        CpEvidenceState state;
        CpEvidenceReason reason;
    } BoundCase;
    static const BoundCase cases[] = {
        {"R-5V", INT64_C(4749999), CP_EVIDENCE_FAIL,
         CP_EVIDENCE_REASON_BELOW_MIN},
        {"R-5V", INT64_C(4750000), CP_EVIDENCE_PASS,
         CP_EVIDENCE_REASON_NONE},
        {"R-5V", INT64_C(5250000), CP_EVIDENCE_PASS,
         CP_EVIDENCE_REASON_NONE},
        {"R-5V", INT64_C(5250001), CP_EVIDENCE_FAIL,
         CP_EVIDENCE_REASON_ABOVE_MAX},
        {"R-3V3", INT64_C(3134999), CP_EVIDENCE_FAIL,
         CP_EVIDENCE_REASON_BELOW_MIN},
        {"R-3V3", INT64_C(3135000), CP_EVIDENCE_PASS,
         CP_EVIDENCE_REASON_NONE},
        {"R-3V3", INT64_C(3465000), CP_EVIDENCE_PASS,
         CP_EVIDENCE_REASON_NONE},
        {"R-3V3", INT64_C(3465001), CP_EVIDENCE_FAIL,
         CP_EVIDENCE_REASON_ABOVE_MAX}
    };
    size_t len = strlen(TWO_LIMIT_JSON);
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpRequirementEvidence item;
        set_evidence(&item, cases[i].id, CP_OPERATING_NOMINAL,
                     cases[i].micro, CP_UNIT_V);
        size_t index = strcmp(cases[i].id, "R-5V") == 0 ? 0U : 1U;
        bool ok = (bool)(
            run_with_evidence(env, TWO_LIMIT_JSON, len, &item, 1U)
                == CP_REQ_OP_OK
            && env->result.evaluations[index].state == cases[i].state
            && env->result.evaluations[index].reason == cases[i].reason
            && env->result.evaluations[index].cases[0].state
                == cases[i].state
            && env->result.evaluations[1U - index].state
                == CP_EVIDENCE_NOT_CHECKED
            && env->result.evaluations[1U - index].reason
                == CP_EVIDENCE_REASON_MISSING_MEASUREMENT);
        check_cond(env, ok ? 1 : 0, "evidence limit boundary case");
    }
}

static void test_evidence_duplicate_isolation(TestEnv *env)
{
    size_t len = strlen(TWO_LIMIT_JSON);
    CpRequirementEvidence items[3];
    set_evidence(&items[0], "R-5V", CP_OPERATING_NOMINAL,
                 INT64_C(5000000), CP_UNIT_V);
    set_evidence(&items[1], "R-5V", CP_OPERATING_NOMINAL,
                 INT64_C(5200000), CP_UNIT_V);
    set_evidence(&items[2], "R-3V3", CP_OPERATING_NOMINAL,
                 INT64_C(3300000), CP_UNIT_V);
    check_cond(env, run_with_evidence(env, TWO_LIMIT_JSON, len, items, 3U)
               == CP_REQ_OP_OK
               && env->result.evaluations[0].state
                    == CP_EVIDENCE_NOT_CHECKED
               && env->result.evaluations[0].reason
                    == CP_EVIDENCE_REASON_DUPLICATE_MEASUREMENT
               && env->result.evaluations[0].case_count == 1U
               && env->result.evaluations[0].cases[0].reason
                    == CP_EVIDENCE_REASON_DUPLICATE_MEASUREMENT
               && env->result.evaluations[1].state == CP_EVIDENCE_PASS
               && env->result.counts.pass == 1U
               && env->result.counts.not_checked == 1U
               && env->result.counts.cases_pass == 1U
               && env->result.counts.cases_not_checked == 1U ? 1 : 0,
               "duplicate R-5V evidence does not affect R-3V3");
    write_report(env);
    check_contains(env, env->json,
        "{\"point\":\"nominal\",\"state\":\"not_checked\","
        "\"reason\":\"duplicate_measurement\",\"measured\":null}",
        "duplicate measurement JSON");
    set_evidence(&items[0], "R-5V", CP_OPERATING_NOMINAL,
                 INT64_C(5000000), CP_UNIT_V);
    set_evidence(&items[1], "R-3V3", CP_OPERATING_NOMINAL,
                 INT64_C(3300000), CP_UNIT_V);
    set_evidence(&items[2], "R-3V3", CP_OPERATING_NOMINAL,
                 INT64_C(3310000), CP_UNIT_V);
    check_cond(env, run_with_evidence(env, TWO_LIMIT_JSON, len, items, 3U)
               == CP_REQ_OP_OK
               && env->result.evaluations[0].state == CP_EVIDENCE_PASS
               && env->result.evaluations[1].reason
                    == CP_EVIDENCE_REASON_DUPLICATE_MEASUREMENT ? 1 : 0,
               "duplicate R-3V3 evidence does not affect R-5V");
}

static void test_evidence_unit_errors_json(TestEnv *env)
{
    size_t len = strlen(TWO_LIMIT_JSON);
    CpRequirementEvidence items[2];
    set_evidence(&items[0], "R-5V", CP_OPERATING_NOMINAL, INT64_C(0),
                 CP_UNIT_NONE);
    set_evidence(&items[1], "R-3V3", CP_OPERATING_NOMINAL,
                 INT64_C(3300000), CP_UNIT_V);
    check_cond(env, run_with_evidence(env, TWO_LIMIT_JSON, len, items, 2U)
               == CP_REQ_OP_OK
               && env->result.evaluations[0].state
                    == CP_EVIDENCE_NOT_CHECKED
               && env->result.evaluations[0].reason
                    == CP_EVIDENCE_REASON_MISSING_UNIT
               && env->result.evaluations[1].state == CP_EVIDENCE_PASS ? 1 : 0,
               "missing measured unit leaves only R-5V not checked");
    write_report(env);
    check_contains(env, env->json,
        "{\"point\":\"nominal\",\"state\":\"not_checked\","
        "\"reason\":\"missing_unit\",\"measured\":null}",
        "missing unit measured JSON is null");
    set_evidence(&items[0], "R-5V", CP_OPERATING_NOMINAL,
                 INT64_C(2000000), CP_UNIT_A);
    check_cond(env, run_with_evidence(env, TWO_LIMIT_JSON, len, items, 2U)
               == CP_REQ_OP_OK
               && env->result.evaluations[0].state
                    == CP_EVIDENCE_NOT_CHECKED
               && env->result.evaluations[0].reason
                    == CP_EVIDENCE_REASON_INCOMPATIBLE_UNIT
               && env->result.evaluations[1].state == CP_EVIDENCE_PASS ? 1 : 0,
               "incompatible measured unit leaves only R-5V not checked");
    write_report(env);
    check_contains(env, env->json,
        "{\"point\":\"nominal\",\"state\":\"not_checked\","
        "\"reason\":\"incompatible_unit\",\"measured\":\"2 A\"}",
        "incompatible unit measured JSON keeps quantity");
}

static void test_evidence_permutation_json(TestEnv *env)
{
    size_t len = strlen(TWO_LIMIT_JSON);
    CpRequirementEvidence items[2];
    set_evidence(&items[0], "R-5V", CP_OPERATING_NOMINAL,
                 INT64_C(5000000), CP_UNIT_V);
    set_evidence(&items[1], "R-3V3", CP_OPERATING_NOMINAL,
                 INT64_C(3300000), CP_UNIT_V);
    check_cond(env, run_with_evidence(env, TWO_LIMIT_JSON, len, items, 2U)
               == CP_REQ_OP_OK ? 1 : 0,
               "permutation control check succeeds");
    write_report(env);
    CpRequirementEvidence swap = items[0];
    items[0] = items[1];
    items[1] = swap;
    size_t json_len = 0U;
    bool same = (bool)(
        run_with_evidence(env, TWO_LIMIT_JSON, len, items, 2U)
            == CP_REQ_OP_OK
        && cp_requirements_check_write_json(&env->result, env->json2,
                                            sizeof env->json2, &json_len)
        && json_len == strlen(env->json)
        && strcmp(env->json, env->json2) == 0);
    check_cond(env, same ? 1 : 0,
               "evidence permutation gives identical JSON bytes");
}

static void expect_validation_failure(TestEnv *env, const char *text,
                                      size_t len,
                                      const CpRequirementEvidence *items,
                                      size_t count, const char *reason,
                                      const char *message, const char *label)
{
    CpRequirementsOperationStatus status = run_with_evidence(
        env, text, len, items, count);
    check_cond(env, status == CP_REQ_OP_VALIDATION_FAILED
               && strcmp(env->result.error.reason, reason) == 0
               && strcmp(env->result.error.message, message) == 0
               && strcmp(env->result.error.category, "invalid_input") == 0
               && result_body_empty(&env->result) ? 1 : 0, label);
}

static void test_evidence_unknown_and_per_requirement_budget(TestEnv *env)
{
    size_t len = strlen(TWO_LIMIT_JSON);
    CpRequirementEvidence items[9];
    set_evidence(&items[0], "NOPE", CP_OPERATING_NOMINAL,
                 INT64_C(5000000), CP_UNIT_V);
    expect_validation_failure(env, TWO_LIMIT_JSON, len, items, 1U,
        "unknown_requirement",
        "The measured evidence was rejected: unknown_requirement.",
        "unknown requirement ID rejected");
    write_report(env);
    check_error_json(env, "unknown_requirement",
        "The measured evidence was rejected: unknown_requirement.",
        "unknown requirement ID JSON");
    set_evidence(&items[0], "R-5V", CP_OPERATING_NOMINAL,
                 INT64_C(5000000), CP_UNIT_V);
    set_evidence(&items[1], "NOPE", CP_OPERATING_NOMINAL,
                 INT64_C(5000000), CP_UNIT_V);
    expect_validation_failure(env, TWO_LIMIT_JSON, len, items, 2U,
        "unknown_requirement",
        "The measured evidence was rejected: unknown_requirement.",
        "mixed evidence with unknown ID rejected atomically");
    for (size_t i = 0U; i < 9U; ++i) {
        set_evidence(&items[i], "R-5V", CP_OPERATING_NOMINAL,
                     INT64_C(5000000), CP_UNIT_V);
    }
    expect_validation_failure(env, TWO_LIMIT_JSON, len, items, 9U,
        "limit_exceeded",
        "The measured evidence was rejected: limit_exceeded.",
        "nine evidence entries for one requirement rejected");
    write_report(env);
    check_error_json(env, "limit_exceeded",
        "The measured evidence was rejected: limit_exceeded.",
        "per-requirement evidence budget JSON");
    set_evidence(&items[8], "R-3V3", CP_OPERATING_NOMINAL,
                 INT64_C(3300000), CP_UNIT_V);
    check_cond(env, run_with_evidence(env, TWO_LIMIT_JSON, len, items, 9U)
               == CP_REQ_OP_OK
               && env->result.evaluations[0].reason
                    == CP_EVIDENCE_REASON_DUPLICATE_MEASUREMENT
               && env->result.evaluations[1].state == CP_EVIDENCE_PASS
               && env->result.counts.pass == 1U
               && env->result.counts.not_checked == 1U ? 1 : 0,
               "eight entries per requirement boundary is accepted");
}

static void test_evidence_total_budget(TestEnv *env)
{
    size_t len = 0U;
    check_cond(env, build_many_simple_requirements(
                        env, CP_REQ_MAX_REQUIREMENTS, &len) ? 1 : 0,
               "many simple requirements document builds");
    for (size_t i = 0U; i < CP_REQ_MAX_REQUIREMENTS; ++i) {
        char id[8] = {0};
        make_index_id(id, 'R', i);
        for (size_t j = 0U; j < CP_REQ_MAX_EVIDENCE; ++j) {
            set_evidence(&env->batch[i * CP_REQ_MAX_EVIDENCE + j], id,
                         CP_OPERATING_NOMINAL, INT64_C(5000000),
                         CP_UNIT_V);
        }
    }
    check_cond(env, run_with_evidence(env, env->build, len, env->batch,
                                       CP_REQ_OP_MAX_EVIDENCE)
               == CP_REQ_OP_OK
               && env->result.counts.requirements == 32U
               && env->result.counts.not_checked == 32U
               && env->result.counts.cases_not_checked == 32U
               && env->result.evaluations[0].reason
                    == CP_EVIDENCE_REASON_DUPLICATE_MEASUREMENT
               && env->result.evaluations[31].reason
                    == CP_EVIDENCE_REASON_DUPLICATE_MEASUREMENT ? 1 : 0,
               "256 total evidence entries are accepted");
    set_evidence(&env->batch[CP_REQ_OP_MAX_EVIDENCE], "R-00",
                 CP_OPERATING_NOMINAL, INT64_C(5000000), CP_UNIT_V);
    check_cond(env, run_with_evidence(env, env->build, len, env->batch,
                                      CP_REQ_OP_MAX_EVIDENCE + 1U)
               == CP_REQ_OP_INVALID_ARGUMENT
               && strcmp(env->result.error.reason, "invalid_argument") == 0
               && result_body_empty(&env->result) ? 1 : 0,
               "257 total evidence entries are rejected");
}

static const char INVALID_AMBIGUOUS_JSON[] =
    "{\"schema\":\"copperline.requirements/1\",\"requirements\":[{"
    "\"id\":\"BAD-1\",\"sources\":[{\"reference\":\"brief#load\"}],"
    "\"subject\":\"\",\"measurement\":\"voltage\","
    "\"limits\":{\"min\":4,\"max\":6,\"unit\":\"V\"},"
    "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":[{"
    "\"name\":\"load\",\"min\":2,\"max\":2,\"unit\":\"A\"}]}],"
    "\"verification\":[{\"name\":\"bench:dc\",\"kind\":\"bench\","
    "\"required_at\":[\"production\"]}],\"mandatory\":false}]}";

static const char EXPLICIT_MODE_ONLY_JSON[] =
    "{\"schema\":\"copperline.requirements/1\",\"requirements\":[{"
    "\"id\":\"MODE-1\",\"sources\":[{\"reference\":\"brief#load_mode\","
    "\"excerpt\":\"State whether the load is continuous or peak.\"}],"
    "\"subject\":\"+12V\",\"measurement\":\"steady_state_voltage\","
    "\"limits\":{\"min\":11.4,\"max\":12.6,\"unit\":\"V\"},"
    "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":[{"
    "\"name\":\"load_mode\",\"kind\":\"load_mode\",\"mode\":\"unspecified\"}]}],"
    "\"verification\":[{\"name\":\"bench:dc\",\"kind\":\"bench\","
    "\"required_at\":[\"production\"]}],\"mandatory\":false}]}";

static void test_two_ambiguous_questions_control(TestEnv *env)
{
    size_t len = strlen(TWO_AMBIGUOUS_CASE_JSON);
    check_cond(env, run_text(env, TWO_AMBIGUOUS_CASE_JSON, len)
               == CP_REQ_OP_OK ? 1 : 0,
               "two ambiguous cases check succeeds");
    check_cond(env, env->result.questions.count == 2U
               && !env->result.questions.truncated
               && env->result.questions.items[0].point
                    == CP_OPERATING_NOMINAL
               && strcmp(env->result.questions.items[0].prompt,
                    "PWR-01 (brief#load): is the 2 A load continuous or peak?")
                    == 0
               && env->result.questions.items[1].point
                    == CP_OPERATING_TRANSIENT
               && strcmp(env->result.questions.items[1].prompt,
                    "PWR-01 (brief#load): is the 3 A load continuous or peak?")
                    == 0
               && env->result.validation.count == 2U
               && env->result.validation.items[0].issue
                    == CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE
               && env->result.validation.items[1].issue
                    == CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE
               && env->result.evaluations[0].state
                    == CP_EVIDENCE_NOT_CHECKED
               && env->result.evaluations[0].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && env->result.evaluations[0].case_count == 2U
               && env->result.evaluations[0].cases[0].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && env->result.evaluations[0].cases[1].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && !env->result.evaluations[0].cases[0].has_measured
               && !env->result.evaluations[0].cases[1].has_measured
               && env->result.counts.questions == 2U
               && env->result.counts.cases_not_checked == 2U
               && env->result.counts.validation_issues == 2U
               && !env->result.complete && !env->result.passed ? 1 : 0,
               "two ambiguous cases report both questions and validation");
}

static void check_remaining_commit(TestEnv *env)
{
    const CpRequirement *req =
        &env->result.document.requirements.requirements[0];
    const CpResolutionTrace *trace = &env->result.resolution_trace;
    check_cond(env, env->result.resolution_applied
               && env->result.document.resolution_count == 1U
               && req->case_count == 2U
               && req->cases[0].condition_count == 2U
               && strcmp(req->cases[0].conditions[1].name, "load_mode") == 0
               && req->cases[0].conditions[1].kind == CP_CONDITION_LOAD_MODE
               && req->cases[0].conditions[1].load_mode
                    == CP_LOAD_MODE_CONTINUOUS
               && req->cases[1].condition_count == 1U
               && strcmp(req->cases[1].conditions[0].name, "load") == 0
               && req->cases[1].conditions[0].min.value_micro
                    == INT64_C(3000000)
               && strcmp(trace->requirement_id, "PWR-01") == 0
               && trace->point == CP_OPERATING_NOMINAL
               && strcmp(trace->condition_name, "load") == 0
               && strcmp(trace->source_reference, "brief#load") == 0
               && trace->resolved_mode == CP_LOAD_MODE_CONTINUOUS
               && strcmp(trace->resolution_source, "engineer:review-1") == 0
               ? 1 : 0,
               "nominal resolution keeps trace and transient case unchanged");
}

static void check_remaining_question_validation(TestEnv *env)
{
    const CpQuestion *question = &env->result.questions.items[0];
    check_cond(env, env->result.questions.count == 1U
               && strcmp(question->requirement_id, "PWR-01") == 0
               && question->point == CP_OPERATING_TRANSIENT
               && strcmp(question->condition_name, "load") == 0
               && question->min.value_micro == INT64_C(3000000)
               && question->max.value_micro == INT64_C(3000000)
               && strcmp(question->source_reference, "brief#load") == 0
               && strcmp(question->prompt,
                    "PWR-01 (brief#load): is the 3 A load continuous or peak?")
                    == 0
               && env->result.validation.count == 1U
               && env->result.validation.items[0].issue
                    == CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE
               && strcmp(env->result.validation.items[0].requirement_id,
                         "PWR-01") == 0 ? 1 : 0,
               "nominal resolution retains remaining question and validation");
}

static void check_remaining_evaluation(TestEnv *env)
{
    const CpRequirementResult *eval = &env->result.evaluations[0];
    check_cond(env, eval->state == CP_EVIDENCE_NOT_CHECKED
               && eval->reason == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && eval->case_count == 2U
               && eval->cases[0].point == CP_OPERATING_NOMINAL
               && eval->cases[0].state == CP_EVIDENCE_NOT_CHECKED
               && eval->cases[0].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && eval->cases[1].point == CP_OPERATING_TRANSIENT
               && eval->cases[1].state == CP_EVIDENCE_NOT_CHECKED
               && eval->cases[1].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && env->result.counts.requirements == 1U
               && env->result.counts.not_checked == 1U
               && env->result.counts.cases_not_checked == 2U
               && env->result.counts.questions == 1U
               && env->result.counts.resolutions == 1U
               && env->result.counts.validation_issues == 1U
               && !env->result.complete && !env->result.passed ? 1 : 0,
               "nominal resolution retains remaining question and NOT CHECKED");
}

static void check_remaining_ambiguity_state(TestEnv *env)
{
    check_remaining_commit(env);
    check_remaining_question_validation(env);
    check_remaining_evaluation(env);
}

static void check_remaining_ambiguity_json(TestEnv *env)
{
    write_report(env);
    check_contains(env, env->json,
        "\"summary\":\"Requirements check: 1 requirement, 0 pass, 0 fail, "
        "1 not checked, 1 question, 1 resolution, 1 validation issue.\"",
        "remaining ambiguity JSON summary");
    check_contains(env, env->json,
        "\"counts\":{\"requirements\":1,\"pass\":0,\"fail\":0,"
        "\"not_checked\":1,\"cases_pass\":0,\"cases_fail\":0,"
        "\"cases_not_checked\":2,\"questions\":1,\"resolutions\":1,"
        "\"validation_issues\":1}",
        "remaining ambiguity JSON counts");
    check_contains(env, env->json,
        "{\"id\":\"PWR-01\",\"subject\":\"+5V\","
        "\"measurement\":\"steady_state_voltage\",\"mandatory\":false,"
        "\"state\":\"not_checked\",\"reason\":\"missing_measurement\","
        "\"cases\":[{\"point\":\"nominal\",\"state\":\"not_checked\","
        "\"reason\":\"missing_measurement\",\"measured\":null},"
        "{\"point\":\"transient\",\"state\":\"not_checked\","
        "\"reason\":\"ambiguous_load_mode\",\"measured\":null}]}",
        "remaining ambiguity JSON requirement");
    check_contains(env, env->json,
        "{\"kind\":\"ambiguous_load_mode\",\"requirement_id\":\"PWR-01\","
        "\"subject\":\"+5V\",\"point\":\"transient\","
        "\"condition_name\":\"load\",\"source_reference\":\"brief#load\","
        "\"source_excerpt\":\"The supply shall deliver 2 A.\","
        "\"min\":\"3 A\",\"max\":\"3 A\","
        "\"prompt\":\"PWR-01 (brief#load): is the 3 A load continuous or peak?\"}",
        "remaining ambiguity JSON question");
    check_contains(env, env->json,
        "{\"requirement_id\":\"PWR-01\",\"subject\":\"+5V\","
        "\"point\":\"nominal\",\"condition_name\":\"load\","
        "\"source_reference\":\"brief#load\","
        "\"source_excerpt\":\"The supply shall deliver 2 A.\","
        "\"min\":\"2 A\",\"max\":\"2 A\","
        "\"resolved_mode\":\"continuous\","
        "\"resolution_source\":\"engineer:review-1\"}",
        "remaining ambiguity JSON resolution");
    check_contains(env, env->json,
        "{\"issue\":\"ambiguous_load_mode\",\"requirement_id\":\"PWR-01\","
        "\"index\":0,\"detail\":\"load_mode\",\"class\":\"missing\"}",
        "remaining ambiguity JSON validation");
}

static void test_resolution_preserves_remaining_ambiguity(TestEnv *env)
{
    size_t len = strlen(TWO_AMBIGUOUS_CASE_JSON);
    copy_text(env->copy, sizeof env->copy, TWO_AMBIGUOUS_CASE_JSON);
    check_cond(env, emit_resolution_request(env, TWO_AMBIGUOUS_CASE_JSON,
               len, "PWR-01", CP_OPERATING_NOMINAL, CP_LOAD_MODE_CONTINUOUS,
               "engineer:review-1") == CP_REQ_OP_OK ? 1 : 0,
               "nominal resolution succeeds with transient open");
    check_remaining_ambiguity_state(env);
    check_remaining_ambiguity_json(env);
    check_cond(env, memcmp(env->copy, TWO_AMBIGUOUS_CASE_JSON, len) == 0
               ? 1 : 0, "resolution input text is unchanged");
}

static void test_resolution_nominal_then_transient(TestEnv *env)
{
    size_t len = 0U;
    check_cond(env, build_two_case_doc(env, false, false, &len) ? 1 : 0,
               "two ambiguous cases document builds");
    check_cond(env, emit_resolution_request(env, env->build, len, "PWR-01",
               CP_OPERATING_NOMINAL, CP_LOAD_MODE_CONTINUOUS,
               "engineer:review-1") == CP_REQ_OP_OK ? 1 : 0,
               "first order nominal resolution succeeds");
    check_remaining_ambiguity_state(env);
    size_t resolved_len = 0U;
    check_cond(env, build_two_case_doc(env, true, false, &resolved_len)
               ? 1 : 0, "nominal-resolved document builds");
    check_cond(env, run_text(env, env->build, resolved_len) == CP_REQ_OP_OK
               && env->result.questions.count == 1U
               && env->result.validation.count == 1U
               && env->result.evaluations[0].case_count == 2U
               && env->result.evaluations[0].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && env->result.evaluations[0].cases[0].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && env->result.evaluations[0].cases[1].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && env->result.counts.cases_not_checked == 2U ? 1 : 0,
               "nominal-resolved input still reports transient question");
    check_cond(env, emit_resolution_request(env, env->build, resolved_len,
               "PWR-01", CP_OPERATING_TRANSIENT, CP_LOAD_MODE_PEAK,
               "engineer:review-2") == CP_REQ_OP_OK ? 1 : 0,
               "second order transient resolution completes requirement");
    const CpRequirement *req =
        &env->result.document.requirements.requirements[0];
    check_cond(env, env->result.resolution_applied
               && env->result.validation.count == 0U
               && env->result.questions.count == 0U
               && req->cases[0].condition_count == 2U
               && req->cases[0].conditions[1].load_mode
                    == CP_LOAD_MODE_CONTINUOUS
               && req->cases[1].condition_count == 2U
               && req->cases[1].conditions[1].load_mode == CP_LOAD_MODE_PEAK
               && env->result.resolution_trace.point
                    == CP_OPERATING_TRANSIENT
               && env->result.resolution_trace.resolved_mode
                    == CP_LOAD_MODE_PEAK
               && env->result.evaluations[0].state
                    == CP_EVIDENCE_NOT_CHECKED
               && env->result.evaluations[0].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && env->result.evaluations[0].case_count == 2U
               && env->result.evaluations[0].cases[0].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && env->result.evaluations[0].cases[1].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && env->result.counts.cases_not_checked == 2U ? 1 : 0,
               "both cases resolved leaves valid unevaluated requirement");
}

static void test_resolved_two_case_evidence(TestEnv *env)
{
    size_t resolved_len = 0U;
    check_cond(env, build_two_case_doc(env, true, false, &resolved_len)
               ? 1 : 0, "nominal-resolved evidence document builds");
    CpRequirementEvidence items[2];
    set_evidence(&items[0], "PWR-01", CP_OPERATING_NOMINAL,
                 INT64_C(5000000), CP_UNIT_V);
    set_evidence(&items[1], "PWR-01", CP_OPERATING_TRANSIENT,
                 INT64_C(5250000), CP_UNIT_V);
    CpRequirementsCheckRequest request;
    init_request(&request, env->build, resolved_len);
    request.apply_resolution = true;
    copy_text(request.requirement_id, sizeof request.requirement_id, "PWR-01");
    request.point = CP_OPERATING_TRANSIENT;
    request.mode = CP_LOAD_MODE_PEAK;
    copy_text(request.resolution_source, sizeof request.resolution_source,
              "engineer:review-2");
    request.evidence = items;
    request.evidence_count = 2U;
    check_cond(env, run_request(env, &request) == CP_REQ_OP_OK
               && env->result.evaluations[0].state == CP_EVIDENCE_PASS
               && env->result.evaluations[0].case_count == 2U
               && env->result.counts.pass == 1U
               && env->result.counts.cases_pass == 2U ? 1 : 0,
               "resolved valid requirement evaluates both bound cases");
}

static void check_transient_first_resolution(TestEnv *env)
{
    size_t len = 0U;
    check_cond(env, build_two_case_doc(env, false, false, &len) ? 1 : 0,
               "reverse order document builds");
    check_cond(env, emit_resolution_request(env, env->build, len, "PWR-01",
               CP_OPERATING_TRANSIENT, CP_LOAD_MODE_PEAK,
               "engineer:review-3") == CP_REQ_OP_OK
               && env->result.resolution_trace.point
                    == CP_OPERATING_TRANSIENT
               && env->result.resolution_trace.min.value_micro
                    == INT64_C(3000000)
               && env->result.questions.count == 1U
               && env->result.questions.items[0].point
                    == CP_OPERATING_NOMINAL
               && strcmp(env->result.questions.items[0].prompt,
                    "PWR-01 (brief#load): is the 2 A load continuous or peak?")
                    == 0
               && env->result.validation.count == 1U
               && env->result.evaluations[0].state
                    == CP_EVIDENCE_NOT_CHECKED
               && env->result.evaluations[0].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && env->result.evaluations[0].case_count == 2U
               && env->result.evaluations[0].cases[0].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && env->result.evaluations[0].cases[1].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && env->result.counts.cases_not_checked == 2U ? 1 : 0,
               "transient resolution first leaves nominal question");
    const CpRequirement *first =
        &env->result.document.requirements.requirements[0];
    check_cond(env, first->cases[0].condition_count == 1U
               && first->cases[1].condition_count == 2U
               && first->cases[1].conditions[1].load_mode
                    == CP_LOAD_MODE_PEAK ? 1 : 0,
               "transient resolution leaves nominal case unchanged");
}

static void check_reverse_completion(TestEnv *env)
{
    size_t resolved_len = 0U;
    check_cond(env, build_two_case_doc(env, false, true, &resolved_len)
               ? 1 : 0, "transient-resolved document builds");
    check_cond(env, emit_resolution_request(env, env->build, resolved_len,
               "PWR-01", CP_OPERATING_NOMINAL, CP_LOAD_MODE_CONTINUOUS,
               "engineer:review-4") == CP_REQ_OP_OK
               && env->result.resolution_trace.point
                    == CP_OPERATING_NOMINAL
               && env->result.resolution_trace.min.value_micro
                    == INT64_C(2000000)
               && env->result.validation.count == 0U
               && env->result.questions.count == 0U
               && env->result.evaluations[0].state
                    == CP_EVIDENCE_NOT_CHECKED
               && env->result.evaluations[0].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && env->result.evaluations[0].case_count == 2U
               && env->result.evaluations[0].cases[0].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && env->result.evaluations[0].cases[1].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && env->result.counts.cases_not_checked == 2U ? 1 : 0,
               "reverse order nominal resolution makes requirement valid");
    const CpRequirement *req =
        &env->result.document.requirements.requirements[0];
    check_cond(env, req->cases[0].condition_count == 2U
               && req->cases[0].conditions[1].load_mode
                    == CP_LOAD_MODE_CONTINUOUS
               && req->cases[1].condition_count == 2U
               && req->cases[1].conditions[1].load_mode
                    == CP_LOAD_MODE_PEAK ? 1 : 0,
               "reverse order keeps both resolved modes");
}

static void test_resolution_transient_then_nominal(TestEnv *env)
{
    check_transient_first_resolution(env);
    check_reverse_completion(env);
}

static void test_resolution_atomic_failure_remaining(TestEnv *env)
{
    size_t len = strlen(TWO_AMBIGUOUS_CASE_JSON);
    copy_text(env->copy, sizeof env->copy, TWO_AMBIGUOUS_CASE_JSON);
    check_cond(env, emit_resolution_request(env, TWO_AMBIGUOUS_CASE_JSON,
               len, "PWR-01", CP_OPERATING_NOMINAL, CP_LOAD_MODE_UNSPECIFIED,
               "engineer:review-1") == CP_REQ_OP_RESOLUTION_FAILED
               && env->result.resolution_issue == CP_REQ_ISSUE_INVALID_LOAD_MODE
               && result_body_empty(&env->result)
               && memcmp(env->copy, TWO_AMBIGUOUS_CASE_JSON, len) == 0 ? 1 : 0,
               "failed resolution with remaining ambiguity is atomic");
}

static void test_operation_refuses_invalid_validation(TestEnv *env)
{
    size_t invalid_len = strlen(INVALID_AMBIGUOUS_JSON);
    check_cond(env, run_text(env, INVALID_AMBIGUOUS_JSON, invalid_len)
               == CP_REQ_OP_LOAD_FAILED
               && env->result.load_status
                    == CP_REQ_LOAD_MISSING_INFORMATION
               && strcmp(env->result.error.reason, "missing_information") == 0
               && rejected_body_empty(&env->result) ? 1 : 0,
               "missing subject beside ambiguity is not masked");
    check_cond(env, emit_resolution_request(env, INVALID_AMBIGUOUS_JSON,
               invalid_len, "BAD-1", CP_OPERATING_NOMINAL,
               CP_LOAD_MODE_CONTINUOUS, "engineer:r")
               == CP_REQ_OP_LOAD_FAILED
               && strcmp(env->result.error.reason, "missing_information") == 0
               && rejected_body_empty(&env->result) ? 1 : 0,
               "resolution does not mask a missing subject");
    size_t len = 0U;
    check_cond(env, build_ambiguous_grid(env, 11U, 3U, &len) ? 1 : 0,
               "truncated validation document builds");
    check_cond(env, run_text(env, env->build, len) == CP_REQ_OP_LOAD_FAILED
               && env->result.load_status
                    == CP_REQ_LOAD_LIMIT_EXCEEDED
               && strcmp(env->result.error.reason, "limit_exceeded") == 0
               && rejected_body_empty(&env->result) ? 1 : 0,
               "truncated validation report is not masked");
    check_cond(env, emit_resolution_request(env, env->build, len, "R-00",
               CP_OPERATING_NOMINAL, CP_LOAD_MODE_CONTINUOUS, "engineer:r")
               == CP_REQ_OP_LOAD_FAILED
               && strcmp(env->result.error.reason, "limit_exceeded") == 0
               && rejected_body_empty(&env->result) ? 1 : 0,
               "resolution does not mask validation truncation");
}

static void test_validation_diagnostic_boundary(TestEnv *env)
{
    size_t len = 0U;
    check_cond(env, build_ambiguous_grid(env, 10U, 3U, &len) ? 1 : 0,
               "thirty diagnostic document builds");
    check_cond(env, run_text(env, env->build, len) == CP_REQ_OP_OK
               && env->result.validation.count == 30U
               && !env->result.validation.truncated
               && env->result.questions.count == CP_REQ_MAX_QUESTIONS
               && env->result.questions.truncated
               && !env->result.complete
               && env->result.counts.validation_issues == 30U
               && env->result.counts.questions == CP_REQ_MAX_QUESTIONS ? 1 : 0,
               "thirty ambiguous diagnostics accepted with question truncation");
}

static void test_resolution_with_truncated_questions(TestEnv *env)
{
    size_t len = 0U;
    check_cond(env, build_ambiguous_grid(env, 9U, 2U, &len) ? 1 : 0,
               "truncated question grid builds");
    check_cond(env, emit_resolution_request(env, env->build, len, "R-00",
               CP_OPERATING_NOMINAL, CP_LOAD_MODE_CONTINUOUS,
               "engineer:trunc") == CP_REQ_OP_OK ? 1 : 0,
               "resolution with truncated questions succeeds");
    const CpRequirement *first =
        &env->result.document.requirements.requirements[0];
    check_cond(env, env->result.resolution_applied
               && env->result.validation.count == 17U
               && env->result.questions.count == CP_REQ_MAX_QUESTIONS
               && env->result.questions.truncated && !env->result.complete
               && first->cases[0].condition_count == 2U
               && first->cases[0].conditions[1].load_mode
                    == CP_LOAD_MODE_CONTINUOUS
               && first->cases[1].condition_count == 1U
               && strcmp(env->result.resolution_trace.requirement_id,
                         "R-00") == 0
               && env->result.evaluations[0].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && env->result.evaluations[0].case_count == 2U
               && env->result.evaluations[0].cases[0].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && env->result.evaluations[0].cases[1].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && env->result.counts.requirements == 9U
               && env->result.counts.not_checked == 9U
               && env->result.counts.cases_not_checked == 18U
               && env->result.counts.questions == CP_REQ_MAX_QUESTIONS
               && env->result.counts.resolutions == 1U
               && env->result.counts.validation_issues == 17U ? 1 : 0,
               "resolution retains truncation and remaining ambiguity");
    write_report(env);
    check_contains(env, env->json,
        "\"ok\":false,\"complete\":false,\"truncated\":true,"
        "\"changed\":false", "truncated resolution JSON header");
    check_contains(env, env->json,
        "\"counts\":{\"requirements\":9,\"pass\":0,\"fail\":0,"
        "\"not_checked\":9,\"cases_pass\":0,\"cases_fail\":0,"
        "\"cases_not_checked\":18,\"questions\":16,\"resolutions\":1,"
        "\"validation_issues\":17}", "truncated resolution JSON counts");
}

static void test_explicit_mode_only_question(TestEnv *env)
{
    size_t len = strlen(EXPLICIT_MODE_ONLY_JSON);
    check_cond(env, run_text(env, EXPLICIT_MODE_ONLY_JSON, len)
               == CP_REQ_OP_OK ? 1 : 0,
               "explicit load-mode-only document checks");
    const CpQuestion *q = &env->result.questions.items[0];
    check_cond(env, env->result.questions.count == 1U
               && strcmp(q->condition_name, "load_mode") == 0
               && strcmp(q->source_reference, "brief#load_mode") == 0
               && strcmp(q->source_excerpt,
                         "State whether the load is continuous or peak.") == 0
               && q->min.unit == CP_UNIT_NONE
               && q->max.unit == CP_UNIT_NONE
               && strcmp(q->prompt,
                    "MODE-1 (brief#load_mode): is the load continuous or peak?")
                    == 0
               && env->result.validation.count == 1U
               && env->result.validation.items[0].issue
                    == CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE ? 1 : 0,
               "explicit load-mode-only question has unset bounds");
    write_report(env);
    check_contains(env, env->json,
        "{\"kind\":\"ambiguous_load_mode\",\"requirement_id\":\"MODE-1\","
        "\"subject\":\"+12V\",\"point\":\"nominal\","
        "\"condition_name\":\"load_mode\","
        "\"source_reference\":\"brief#load_mode\","
        "\"source_excerpt\":\"State whether the load is continuous or peak.\","
        "\"min\":null,\"max\":null,"
        "\"prompt\":\"MODE-1 (brief#load_mode): is the load continuous or peak?\"}",
        "explicit load-mode-only question JSON null bounds");
    check_contains(env, env->json, "\"brief\":null",
                   "explicit load-mode-only brief null");
}

static void test_explicit_mode_only_resolution(TestEnv *env)
{
    size_t len = strlen(EXPLICIT_MODE_ONLY_JSON);
    check_cond(env, emit_resolution_request(env, EXPLICIT_MODE_ONLY_JSON,
               len, "MODE-1", CP_OPERATING_NOMINAL,
               CP_LOAD_MODE_CONTINUOUS, "engineer:mode") == CP_REQ_OP_OK
               ? 1 : 0, "explicit load-mode-only resolution succeeds");
    const CpRequirement *req =
        &env->result.document.requirements.requirements[0];
    const CpResolutionTrace *trace = &env->result.resolution_trace;
    check_cond(env, env->result.resolution_applied
               && req->cases[0].condition_count == 1U
               && req->cases[0].conditions[0].load_mode
                    == CP_LOAD_MODE_CONTINUOUS
               && strcmp(trace->condition_name, "load_mode") == 0
               && trace->min.unit == CP_UNIT_NONE
               && trace->max.unit == CP_UNIT_NONE
               && trace->resolved_mode == CP_LOAD_MODE_CONTINUOUS
               && env->result.validation.count == 0U
               && env->result.questions.count == 0U
               && env->result.evaluations[0].state
                    == CP_EVIDENCE_NOT_CHECKED
               && env->result.evaluations[0].case_count == 1U ? 1 : 0,
               "explicit load-mode-only resolution updates in place");
    write_report(env);
    check_contains(env, env->json,
        "{\"requirement_id\":\"MODE-1\",\"subject\":\"+12V\","
        "\"point\":\"nominal\",\"condition_name\":\"load_mode\","
        "\"source_reference\":\"brief#load_mode\","
        "\"source_excerpt\":\"State whether the load is continuous or peak.\","
        "\"min\":null,\"max\":null,\"resolved_mode\":\"continuous\","
        "\"resolution_source\":\"engineer:mode\"}",
        "explicit load-mode-only trace JSON null bounds");
}

static const char REVERSED_MIXED_CASE_JSON[] =
    "{\"schema\":\"copperline.requirements/1\","
    "\"brief\":\"fixtures/requirements/brief.md\",\"requirements\":[{"
    "\"id\":\"PWR-01\",\"sources\":[{\"reference\":\"brief#load\","
    "\"excerpt\":\"The supply shall deliver 2 A.\"}],\"subject\":\"+5V\","
    "\"measurement\":\"steady_state_voltage\","
    "\"limits\":{\"min\":4.75,\"max\":5.25,\"unit\":\"V\"},"
    "\"operating_points\":["
    "{\"point\":\"transient\",\"conditions\":["
    "{\"name\":\"load\",\"min\":3,\"max\":3,\"unit\":\"A\"}]},"
    "{\"point\":\"nominal\",\"conditions\":["
    "{\"name\":\"load\",\"min\":2,\"max\":2,\"unit\":\"A\"},"
    "{\"name\":\"load_mode\",\"kind\":\"load_mode\",\"mode\":\"continuous\"}]}],"
    "\"verification\":[{\"name\":\"bench:dc\",\"kind\":\"bench\","
    "\"required_at\":[\"production\"]}],\"mandatory\":false}]}";

static const char MIXED_MULTI_JSON[] =
    "{\"schema\":\"copperline.requirements/1\",\"requirements\":["
    "{\"id\":\"PWR-A\",\"sources\":[{\"reference\":\"brief#load\"}],"
    "\"subject\":\"+5V\",\"measurement\":\"steady_state_voltage\","
    "\"limits\":{\"min\":4.75,\"max\":5.25,\"unit\":\"V\"},"
    "\"operating_points\":["
    "{\"point\":\"nominal\",\"conditions\":[{\"name\":\"load\",\"min\":2,"
    "\"max\":2,\"unit\":\"A\"},{\"name\":\"load_mode\",\"kind\":\"load_mode\","
    "\"mode\":\"continuous\"}]},"
    "{\"point\":\"transient\",\"conditions\":[{\"name\":\"load\",\"min\":3,"
    "\"max\":3,\"unit\":\"A\"}]}],"
    "\"verification\":[{\"name\":\"bench:dc\",\"kind\":\"bench\","
    "\"required_at\":[\"production\"]}],\"mandatory\":false},"
    "{\"id\":\"PWR-B\",\"sources\":[{\"reference\":\"brief#load\"}],"
    "\"subject\":\"+3V3\",\"measurement\":\"steady_state_voltage\","
    "\"limits\":{\"min\":3.135,\"max\":3.465,\"unit\":\"V\"},"
    "\"operating_points\":["
    "{\"point\":\"nominal\",\"conditions\":[{\"name\":\"load\",\"min\":1,"
    "\"max\":1,\"unit\":\"A\"},{\"name\":\"load_mode\",\"kind\":\"load_mode\","
    "\"mode\":\"continuous\"}]},"
    "{\"point\":\"transient\",\"conditions\":[{\"name\":\"load\",\"min\":2,"
    "\"max\":2,\"unit\":\"A\"},{\"name\":\"load_mode\",\"kind\":\"load_mode\","
    "\"mode\":\"peak\"}]}],"
    "\"verification\":[{\"name\":\"bench:dc\",\"kind\":\"bench\","
    "\"required_at\":[\"production\"]}],\"mandatory\":false},"
    "{\"id\":\"PWR-C\",\"sources\":[{\"reference\":\"brief#load\"}],"
    "\"subject\":\"+5V\",\"measurement\":\"steady_state_voltage\","
    "\"limits\":{\"min\":4.75,\"max\":5.25,\"unit\":\"V\"},"
    "\"operating_points\":["
    "{\"point\":\"nominal\",\"conditions\":[{\"name\":\"load\",\"min\":2,"
    "\"max\":2,\"unit\":\"A\"},{\"name\":\"load_mode\",\"kind\":\"load_mode\","
    "\"mode\":\"continuous\"}]},"
    "{\"point\":\"transient\",\"conditions\":[{\"name\":\"load\",\"min\":3,"
    "\"max\":3,\"unit\":\"A\"}]}],"
    "\"verification\":[{\"name\":\"bench:dc\",\"kind\":\"bench\","
    "\"required_at\":[\"production\"]}],\"mandatory\":false}]}";

static void check_mixed_failure_state(TestEnv *env, bool resolved_this_call)
{
    const CpRequirementResult *eval = &env->result.evaluations[0];
    const CpResolutionTrace *trace = &env->result.resolution_trace;
    bool trace_ok = (bool)(
        !resolved_this_call
        || (env->result.resolution_applied
            && strcmp(trace->requirement_id, "PWR-01") == 0
            && trace->point == CP_OPERATING_NOMINAL
            && strcmp(trace->condition_name, "load") == 0
            && strcmp(trace->source_reference, "brief#load") == 0
            && trace->min.value_micro == INT64_C(2000000)
            && trace->max.value_micro == INT64_C(2000000)
            && trace->resolved_mode == CP_LOAD_MODE_CONTINUOUS
            && strcmp(trace->resolution_source, "engineer:review-1") == 0));
    check_cond(env, eval->state == CP_EVIDENCE_FAIL
               && eval->reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && eval->case_count == 2U
               && eval->cases[0].point == CP_OPERATING_NOMINAL
               && eval->cases[0].state == CP_EVIDENCE_FAIL
               && eval->cases[0].reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && eval->cases[0].has_measured
               && eval->cases[0].measured.value_micro
                    == INT64_C(5400000)
               && eval->cases[0].measured.unit == CP_UNIT_V
               && eval->cases[1].point == CP_OPERATING_TRANSIENT
               && eval->cases[1].state == CP_EVIDENCE_NOT_CHECKED
               && eval->cases[1].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && !eval->cases[1].has_measured ? 1 : 0,
               "mixed failure keeps resolved fail and ambiguous case");
    check_cond(env, trace_ok
               && env->result.resolution_applied == resolved_this_call
               && env->result.questions.count == 1U
               && env->result.questions.items[0].point
                    == CP_OPERATING_TRANSIENT
               && strcmp(env->result.questions.items[0].prompt,
                    "PWR-01 (brief#load): is the 3 A load continuous or peak?")
                    == 0
               && env->result.validation.count == 1U
               && env->result.validation.items[0].issue
                    == CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE
               && env->result.counts.requirements == 1U
               && env->result.counts.pass == 0U
               && env->result.counts.fail == 1U
               && env->result.counts.not_checked == 0U
               && env->result.counts.cases_pass == 0U
               && env->result.counts.cases_fail == 1U
               && env->result.counts.cases_not_checked == 1U
               && env->result.counts.questions == 1U
               && env->result.counts.resolutions
                    == (resolved_this_call ? 1U : 0U)
               && env->result.counts.validation_issues == 1U
               && !env->result.complete && !env->result.passed ? 1 : 0,
               "mixed failure keeps question, validation and counts");
}

static void check_mixed_failure_json(TestEnv *env, bool resolved)
{
    write_report(env);
    check_contains(env, env->json,
        resolved
            ? "\"summary\":\"Requirements check: 1 requirement, 0 pass, 1 fail, "
              "0 not checked, 1 question, 1 resolution, 1 validation issue.\""
            : "\"summary\":\"Requirements check: 1 requirement, 0 pass, 1 fail, "
              "0 not checked, 1 question, 0 resolutions, 1 validation issue.\"",
        "mixed failure JSON summary");
    check_contains(env, env->json,
        resolved
            ? "\"counts\":{\"requirements\":1,\"pass\":0,\"fail\":1,"
              "\"not_checked\":0,\"cases_pass\":0,\"cases_fail\":1,"
              "\"cases_not_checked\":1,\"questions\":1,\"resolutions\":1,"
              "\"validation_issues\":1}"
            : "\"counts\":{\"requirements\":1,\"pass\":0,\"fail\":1,"
              "\"not_checked\":0,\"cases_pass\":0,\"cases_fail\":1,"
              "\"cases_not_checked\":1,\"questions\":1,\"resolutions\":0,"
              "\"validation_issues\":1}",
        "mixed failure JSON counts");
    check_contains(env, env->json,
        "{\"id\":\"PWR-01\",\"subject\":\"+5V\","
        "\"measurement\":\"steady_state_voltage\",\"mandatory\":false,"
        "\"state\":\"fail\",\"reason\":\"above_max\",\"cases\":["
        "{\"point\":\"nominal\",\"state\":\"fail\",\"reason\":\"above_max\","
        "\"measured\":\"5.4 V\"},"
        "{\"point\":\"transient\",\"state\":\"not_checked\","
        "\"reason\":\"ambiguous_load_mode\",\"measured\":null}]}",
        "mixed failure JSON requirement cases");
    check_contains(env, env->json,
        "{\"kind\":\"ambiguous_load_mode\",\"requirement_id\":\"PWR-01\","
        "\"subject\":\"+5V\",\"point\":\"transient\","
        "\"condition_name\":\"load\",\"source_reference\":\"brief#load\","
        "\"source_excerpt\":\"The supply shall deliver 2 A.\","
        "\"min\":\"3 A\",\"max\":\"3 A\","
        "\"prompt\":\"PWR-01 (brief#load): is the 3 A load continuous or peak?\"}",
        "mixed failure JSON remaining question");
    check_contains(env, env->json,
        "{\"issue\":\"ambiguous_load_mode\",\"requirement_id\":\"PWR-01\","
        "\"index\":0,\"detail\":\"load_mode\",\"class\":\"missing\"}",
        "mixed failure JSON validation");
    check_contains(env, env->json,
        resolved
            ? "{\"requirement_id\":\"PWR-01\",\"subject\":\"+5V\","
              "\"point\":\"nominal\",\"condition_name\":\"load\","
              "\"source_reference\":\"brief#load\","
              "\"source_excerpt\":\"The supply shall deliver 2 A.\","
              "\"min\":\"2 A\",\"max\":\"2 A\","
              "\"resolved_mode\":\"continuous\","
              "\"resolution_source\":\"engineer:review-1\"}"
            : "\"resolutions\":[]",
        resolved ? "mixed failure JSON trace" : "mixed failure JSON no trace");
}

static void test_mixed_ambiguity_failure_before_resolution(TestEnv *env)
{
    size_t len = 0U;
    check_cond(env, build_two_case_doc(env, true, false, &len) ? 1 : 0,
               "nominal-resolved mixed document builds");
    CpRequirementEvidence item;
    set_evidence(&item, "PWR-01", CP_OPERATING_NOMINAL,
                 INT64_C(5400000), CP_UNIT_V);
    check_cond(env, run_with_evidence(env, env->build, len, &item, 1U)
               == CP_REQ_OP_OK ? 1 : 0,
               "mixed ambiguity failure check succeeds before resolution");
    check_mixed_failure_state(env, false);
    check_mixed_failure_json(env, false);
}

static void test_mixed_ambiguity_failure_after_partial_resolution(TestEnv *env)
{
    size_t len = 0U;
    check_cond(env, build_two_case_doc(env, false, false, &len) ? 1 : 0,
               "unresolved mixed document builds");
    CpRequirementEvidence item;
    set_evidence(&item, "PWR-01", CP_OPERATING_NOMINAL,
                 INT64_C(5400000), CP_UNIT_V);
    CpRequirementsCheckRequest request;
    init_request(&request, env->build, len);
    request.apply_resolution = true;
    copy_text(request.requirement_id, sizeof request.requirement_id, "PWR-01");
    request.point = CP_OPERATING_NOMINAL;
    request.mode = CP_LOAD_MODE_CONTINUOUS;
    copy_text(request.resolution_source, sizeof request.resolution_source,
              "engineer:review-1");
    request.evidence = &item;
    request.evidence_count = 1U;
    check_cond(env, run_request(env, &request) == CP_REQ_OP_OK ? 1 : 0,
               "mixed ambiguity failure check succeeds after resolution");
    check_mixed_failure_state(env, true);
    check_mixed_failure_json(env, true);
}

static void test_mixed_ambiguity_passing_missing_evidence(TestEnv *env)
{
    size_t len = 0U;
    check_cond(env, build_two_case_doc(env, true, false, &len) ? 1 : 0,
               "mixed passing document builds");
    CpRequirementEvidence item;
    set_evidence(&item, "PWR-01", CP_OPERATING_NOMINAL,
                 INT64_C(5000000), CP_UNIT_V);
    check_cond(env, run_with_evidence(env, env->build, len, &item, 1U)
               == CP_REQ_OP_OK ? 1 : 0,
               "mixed passing case check succeeds");
    const CpRequirementResult *eval = &env->result.evaluations[0];
    check_cond(env, eval->state == CP_EVIDENCE_NOT_CHECKED
               && eval->reason == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && eval->case_count == 2U
               && eval->cases[0].state == CP_EVIDENCE_PASS
               && eval->cases[1].state == CP_EVIDENCE_NOT_CHECKED
               && eval->cases[1].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && env->result.counts.pass == 0U
               && env->result.counts.not_checked == 1U
               && env->result.counts.cases_pass == 1U
               && env->result.counts.cases_not_checked == 1U ? 1 : 0,
               "passing resolved case stays NOT CHECKED beside ambiguity");
    write_report(env);
    check_contains(env, env->json,
        "{\"id\":\"PWR-01\",\"subject\":\"+5V\","
        "\"measurement\":\"steady_state_voltage\",\"mandatory\":false,"
        "\"state\":\"not_checked\",\"reason\":\"ambiguous_load_mode\","
        "\"cases\":[{\"point\":\"nominal\",\"state\":\"pass\","
        "\"reason\":\"none\",\"measured\":\"5 V\"},"
        "{\"point\":\"transient\",\"state\":\"not_checked\","
        "\"reason\":\"ambiguous_load_mode\",\"measured\":null}]}",
        "passing mixed case JSON");
    check_cond(env, run_with_evidence(env, env->build, len, NULL, 0U)
               == CP_REQ_OP_OK ? 1 : 0,
               "mixed missing evidence check succeeds");
    check_cond(env, eval->state == CP_EVIDENCE_NOT_CHECKED
               && eval->reason == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && eval->case_count == 2U
               && eval->cases[0].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && eval->cases[1].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && env->result.counts.not_checked == 1U
               && env->result.counts.cases_not_checked == 2U ? 1 : 0,
               "missing resolved evidence reports first missing reason");
    set_evidence(&item, "PWR-01", CP_OPERATING_NOMINAL, INT64_C(0),
                 CP_UNIT_NONE);
    check_cond(env, run_with_evidence(env, env->build, len, &item, 1U)
               == CP_REQ_OP_OK
               && eval->state == CP_EVIDENCE_NOT_CHECKED
               && eval->reason == CP_EVIDENCE_REASON_MISSING_UNIT
               && eval->cases[0].reason == CP_EVIDENCE_REASON_MISSING_UNIT
               && eval->cases[1].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && env->result.counts.cases_not_checked == 2U ? 1 : 0,
               "missing measured unit beside ambiguity stays NOT CHECKED");
}

static void test_ambiguous_case_ignores_evidence(TestEnv *env)
{
    static const int64_t values[] = {INT64_C(5000000), INT64_C(5400000)};
    size_t len = strlen(TWO_AMBIGUOUS_CASE_JSON);
    for (size_t i = 0U; i < 2U; ++i) {
        CpRequirementEvidence items[2];
        set_evidence(&items[0], "PWR-01", CP_OPERATING_NOMINAL,
                     values[i], CP_UNIT_V);
        set_evidence(&items[1], "PWR-01", CP_OPERATING_TRANSIENT,
                     values[i], CP_UNIT_V);
        check_cond(env, run_with_evidence(env, TWO_AMBIGUOUS_CASE_JSON, len,
                                          items, 2U) == CP_REQ_OP_OK ? 1 : 0,
                   "all-ambiguous evidence check succeeds");
        const CpRequirementResult *eval = &env->result.evaluations[0];
        check_cond(env, eval->state == CP_EVIDENCE_NOT_CHECKED
                   && eval->reason == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
                   && eval->case_count == 2U
                   && eval->cases[0].state == CP_EVIDENCE_NOT_CHECKED
                   && eval->cases[0].reason
                        == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
                   && !eval->cases[0].has_measured
                   && eval->cases[1].state == CP_EVIDENCE_NOT_CHECKED
                   && eval->cases[1].reason
                        == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
                   && !eval->cases[1].has_measured
                   && env->result.counts.pass == 0U
                   && env->result.counts.fail == 0U
                   && env->result.counts.not_checked == 1U
                   && env->result.counts.cases_pass == 0U
                   && env->result.counts.cases_fail == 0U
                   && env->result.counts.cases_not_checked == 2U ? 1 : 0,
                   "ambiguous cases stay NOT CHECKED without measured value");
    }
    write_report(env);
    check_contains(env, env->json,
        "\"state\":\"not_checked\",\"reason\":\"ambiguous_load_mode\","
        "\"cases\":[{\"point\":\"nominal\",\"state\":\"not_checked\","
        "\"reason\":\"ambiguous_load_mode\",\"measured\":null},"
        "{\"point\":\"transient\",\"state\":\"not_checked\","
        "\"reason\":\"ambiguous_load_mode\",\"measured\":null}]}",
        "all-ambiguous JSON ignores measured values");
}

static void test_mixed_ambiguity_reversed_case_order(TestEnv *env)
{
    size_t len = strlen(REVERSED_MIXED_CASE_JSON);
    check_cond(env, run_text(env, REVERSED_MIXED_CASE_JSON, len)
               == CP_REQ_OP_OK ? 1 : 0,
               "reversed mixed case document checks");
    const CpRequirementResult *eval = &env->result.evaluations[0];
    check_cond(env, eval->state == CP_EVIDENCE_NOT_CHECKED
               && eval->reason == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && eval->case_count == 2U
               && eval->cases[0].point == CP_OPERATING_TRANSIENT
               && eval->cases[0].state == CP_EVIDENCE_NOT_CHECKED
               && eval->cases[0].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && eval->cases[1].point == CP_OPERATING_NOMINAL
               && eval->cases[1].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && env->result.counts.cases_not_checked == 2U ? 1 : 0,
               "reversed order missing evidence keeps first missing reason");
    CpRequirementEvidence item;
    set_evidence(&item, "PWR-01", CP_OPERATING_NOMINAL,
                 INT64_C(5000000), CP_UNIT_V);
    check_cond(env, run_with_evidence(env, REVERSED_MIXED_CASE_JSON, len,
                                     &item, 1U) == CP_REQ_OP_OK
               && eval->state == CP_EVIDENCE_NOT_CHECKED
               && eval->reason == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && eval->cases[0].state == CP_EVIDENCE_NOT_CHECKED
               && eval->cases[1].state == CP_EVIDENCE_PASS
               && env->result.counts.cases_pass == 1U
               && env->result.counts.cases_not_checked == 1U ? 1 : 0,
               "reversed order passing resolved case stays NOT CHECKED");
    set_evidence(&item, "PWR-01", CP_OPERATING_NOMINAL,
                 INT64_C(5400000), CP_UNIT_V);
    check_cond(env, run_with_evidence(env, REVERSED_MIXED_CASE_JSON, len,
                                     &item, 1U) == CP_REQ_OP_OK
               && eval->state == CP_EVIDENCE_FAIL
               && eval->reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && eval->cases[0].state == CP_EVIDENCE_NOT_CHECKED
               && eval->cases[1].state == CP_EVIDENCE_FAIL
               && eval->cases[1].reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && env->result.counts.fail == 1U
               && env->result.counts.cases_fail == 1U
               && env->result.counts.cases_not_checked == 1U ? 1 : 0,
               "reversed order failure overrides earlier ambiguity");
    set_evidence(&item, "PWR-01", CP_OPERATING_TRANSIENT,
                 INT64_C(5400000), CP_UNIT_V);
    check_cond(env, run_with_evidence(env, REVERSED_MIXED_CASE_JSON, len,
                                     &item, 1U) == CP_REQ_OP_OK
               && eval->state == CP_EVIDENCE_NOT_CHECKED
               && eval->cases[0].state == CP_EVIDENCE_NOT_CHECKED
               && eval->cases[0].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && !eval->cases[0].has_measured
               && env->result.counts.cases_fail == 0U ? 1 : 0,
               "reversed order ignores evidence on ambiguous case");
}

static void test_mixed_ambiguity_transient_resolution_order(TestEnv *env)
{
    size_t len = 0U;
    check_cond(env, build_two_case_doc(env, false, false, &len) ? 1 : 0,
               "transient-order mixed document builds");
    CpRequirementEvidence item;
    set_evidence(&item, "PWR-01", CP_OPERATING_TRANSIENT,
                 INT64_C(5400000), CP_UNIT_V);
    CpRequirementsCheckRequest request;
    init_request(&request, env->build, len);
    request.apply_resolution = true;
    copy_text(request.requirement_id, sizeof request.requirement_id, "PWR-01");
    request.point = CP_OPERATING_TRANSIENT;
    request.mode = CP_LOAD_MODE_PEAK;
    copy_text(request.resolution_source, sizeof request.resolution_source,
              "engineer:review-3");
    request.evidence = &item;
    request.evidence_count = 1U;
    check_cond(env, run_request(env, &request) == CP_REQ_OP_OK ? 1 : 0,
               "transient-first partial resolution with evidence succeeds");
    const CpRequirementResult *eval = &env->result.evaluations[0];
    check_cond(env, eval->state == CP_EVIDENCE_FAIL
               && eval->reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && eval->case_count == 2U
               && eval->cases[0].point == CP_OPERATING_NOMINAL
               && eval->cases[0].state == CP_EVIDENCE_NOT_CHECKED
               && eval->cases[0].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && eval->cases[1].point == CP_OPERATING_TRANSIENT
               && eval->cases[1].state == CP_EVIDENCE_FAIL
               && eval->cases[1].reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && eval->cases[1].has_measured
               && env->result.resolution_applied
               && env->result.resolution_trace.point
                    == CP_OPERATING_TRANSIENT
               && env->result.questions.count == 1U
               && env->result.questions.items[0].point
                    == CP_OPERATING_NOMINAL
               && env->result.validation.count == 1U
               && env->result.counts.fail == 1U
               && env->result.counts.cases_fail == 1U
               && env->result.counts.cases_not_checked == 1U
               && env->result.counts.resolutions == 1U ? 1 : 0,
               "transient-first failure keeps nominal question and trace");
    write_report(env);
    check_contains(env, env->json,
        "\"counts\":{\"requirements\":1,\"pass\":0,\"fail\":1,"
        "\"not_checked\":0,\"cases_pass\":0,\"cases_fail\":1,"
        "\"cases_not_checked\":1,\"questions\":1,\"resolutions\":1,"
        "\"validation_issues\":1}",
        "transient-first mixed JSON counts");
    check_contains(env, env->json,
        "{\"point\":\"nominal\",\"state\":\"not_checked\","
        "\"reason\":\"ambiguous_load_mode\",\"measured\":null},"
        "{\"point\":\"transient\",\"state\":\"fail\","
        "\"reason\":\"above_max\",\"measured\":\"5.4 V\"}",
        "transient-first mixed JSON cases");
}

static void test_mixed_ambiguity_two_step_resolution_evidence(TestEnv *env)
{
    size_t len = 0U;
    check_cond(env, build_two_case_doc(env, false, true, &len) ? 1 : 0,
               "second-step resolution document builds");
    CpRequirementEvidence items[2];
    set_evidence(&items[0], "PWR-01", CP_OPERATING_NOMINAL,
                 INT64_C(5000000), CP_UNIT_V);
    set_evidence(&items[1], "PWR-01", CP_OPERATING_TRANSIENT,
                 INT64_C(5400000), CP_UNIT_V);
    CpRequirementsCheckRequest request;
    init_request(&request, env->build, len);
    request.apply_resolution = true;
    copy_text(request.requirement_id, sizeof request.requirement_id, "PWR-01");
    request.point = CP_OPERATING_NOMINAL;
    request.mode = CP_LOAD_MODE_CONTINUOUS;
    copy_text(request.resolution_source, sizeof request.resolution_source,
              "engineer:review-4");
    request.evidence = items;
    request.evidence_count = 2U;
    check_cond(env, run_request(env, &request) == CP_REQ_OP_OK ? 1 : 0,
               "second resolution with evidence succeeds");
    const CpRequirementResult *eval = &env->result.evaluations[0];
    check_cond(env, eval->state == CP_EVIDENCE_FAIL
               && eval->reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && eval->case_count == 2U
               && eval->cases[0].state == CP_EVIDENCE_PASS
               && eval->cases[1].state == CP_EVIDENCE_FAIL
               && eval->cases[1].reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && env->result.questions.count == 0U
               && env->result.validation.count == 0U
               && env->result.counts.fail == 1U
               && env->result.counts.cases_pass == 1U
               && env->result.counts.cases_fail == 1U
               && env->result.counts.resolutions == 1U ? 1 : 0,
               "fully resolved after second step evaluates both cases");
}

static void setup_mixed_multi_evidence(CpRequirementEvidence items[5])
{
    set_evidence(&items[0], "PWR-A", CP_OPERATING_NOMINAL,
                 INT64_C(5400000), CP_UNIT_V);
    set_evidence(&items[1], "PWR-A", CP_OPERATING_TRANSIENT,
                 INT64_C(5000000), CP_UNIT_V);
    set_evidence(&items[2], "PWR-B", CP_OPERATING_NOMINAL,
                 INT64_C(3300000), CP_UNIT_V);
    set_evidence(&items[3], "PWR-B", CP_OPERATING_TRANSIENT,
                 INT64_C(3300000), CP_UNIT_V);
    set_evidence(&items[4], "PWR-C", CP_OPERATING_TRANSIENT,
                 INT64_C(5400000), CP_UNIT_V);
}

static void check_mixed_multi_states(TestEnv *env)
{
    const CpRequirementResult *a = &env->result.evaluations[0];
    const CpRequirementResult *b = &env->result.evaluations[1];
    const CpRequirementResult *c = &env->result.evaluations[2];
    check_cond(env, a->state == CP_EVIDENCE_FAIL
               && a->reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && a->case_count == 2U
               && a->cases[0].state == CP_EVIDENCE_FAIL
               && a->cases[0].reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && a->cases[1].state == CP_EVIDENCE_NOT_CHECKED
               && a->cases[1].reason == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && !a->cases[1].has_measured
               && b->state == CP_EVIDENCE_PASS
               && b->case_count == 2U
               && b->cases[0].state == CP_EVIDENCE_PASS
               && b->cases[1].state == CP_EVIDENCE_PASS
               && c->state == CP_EVIDENCE_NOT_CHECKED
               && c->reason == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && c->case_count == 2U
               && c->cases[0].state == CP_EVIDENCE_NOT_CHECKED
               && c->cases[0].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && c->cases[1].state == CP_EVIDENCE_NOT_CHECKED
               && c->cases[1].reason == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && !c->cases[1].has_measured ? 1 : 0,
               "multiple IDs keep independent per-case states");
    check_cond(env, env->result.counts.requirements == 3U
               && env->result.counts.pass == 1U
               && env->result.counts.fail == 1U
               && env->result.counts.not_checked == 1U
               && env->result.counts.cases_pass == 2U
               && env->result.counts.cases_fail == 1U
               && env->result.counts.cases_not_checked == 3U
               && env->result.counts.questions == 2U
               && env->result.counts.validation_issues == 2U
               && env->result.questions.count == 2U ? 1 : 0,
               "multiple IDs aggregate and case counts match");
}

static void check_mixed_multi_json_counts(TestEnv *env)
{
    check_contains(env, env->json,
        "\"summary\":\"Requirements check: 3 requirements, 1 pass, 1 fail, "
        "1 not checked, 2 questions, 0 resolutions, 2 validation issues.\"",
        "mixed multi-ID JSON summary");
    check_contains(env, env->json,
        "\"counts\":{\"requirements\":3,\"pass\":1,\"fail\":1,"
        "\"not_checked\":1,\"cases_pass\":2,\"cases_fail\":1,"
        "\"cases_not_checked\":3,\"questions\":2,\"resolutions\":0,"
        "\"validation_issues\":2}",
        "mixed multi-ID JSON counts");
}

static void check_mixed_multi_json_cases(TestEnv *env)
{
    check_contains(env, env->json,
        "{\"id\":\"PWR-A\",\"subject\":\"+5V\","
        "\"measurement\":\"steady_state_voltage\",\"mandatory\":false,"
        "\"state\":\"fail\",\"reason\":\"above_max\",\"cases\":["
        "{\"point\":\"nominal\",\"state\":\"fail\",\"reason\":\"above_max\","
        "\"measured\":\"5.4 V\"},"
        "{\"point\":\"transient\",\"state\":\"not_checked\","
        "\"reason\":\"ambiguous_load_mode\",\"measured\":null}]}",
        "mixed multi-ID JSON PWR-A");
    check_contains(env, env->json,
        "{\"id\":\"PWR-B\",\"subject\":\"+3V3\","
        "\"measurement\":\"steady_state_voltage\",\"mandatory\":false,"
        "\"state\":\"pass\",\"reason\":\"none\",\"cases\":["
        "{\"point\":\"nominal\",\"state\":\"pass\",\"reason\":\"none\","
        "\"measured\":\"3.3 V\"},"
        "{\"point\":\"transient\",\"state\":\"pass\",\"reason\":\"none\","
        "\"measured\":\"3.3 V\"}]}",
        "mixed multi-ID JSON PWR-B");
    check_contains(env, env->json,
        "{\"id\":\"PWR-C\",\"subject\":\"+5V\","
        "\"measurement\":\"steady_state_voltage\",\"mandatory\":false,"
        "\"state\":\"not_checked\",\"reason\":\"missing_measurement\","
        "\"cases\":[{\"point\":\"nominal\",\"state\":\"not_checked\","
        "\"reason\":\"missing_measurement\",\"measured\":null},"
        "{\"point\":\"transient\",\"state\":\"not_checked\","
        "\"reason\":\"ambiguous_load_mode\",\"measured\":null}]}",
        "mixed multi-ID JSON PWR-C");
}

static void check_mixed_multi_evidence_order(TestEnv *env,
                                             const CpRequirementEvidence items[5],
                                             size_t len)
{
    CpRequirementEvidence reversed[5];
    for (size_t i = 0U; i < 5U; ++i) {
        reversed[i] = items[4U - i];
    }
    size_t json_len = 0U;
    check_cond(env, run_with_evidence(env, MIXED_MULTI_JSON, len,
                                      reversed, 5U) == CP_REQ_OP_OK
               && cp_requirements_check_write_json(&env->result, env->json2,
                                                   sizeof env->json2,
                                                   &json_len)
               && json_len == strlen(env->json)
               && strcmp(env->json, env->json2) == 0 ? 1 : 0,
               "mixed multi-ID evidence permutation gives same JSON");
}

static void test_mixed_ambiguity_multiple_ids(TestEnv *env)
{
    size_t len = strlen(MIXED_MULTI_JSON);
    CpRequirementEvidence items[5];
    setup_mixed_multi_evidence(items);
    check_cond(env, run_with_evidence(env, MIXED_MULTI_JSON, len, items, 5U)
               == CP_REQ_OP_OK ? 1 : 0,
               "mixed multi-ID document checks");
    check_mixed_multi_states(env);
    write_report(env);
    check_mixed_multi_json_counts(env);
    check_mixed_multi_json_cases(env);
    check_mixed_multi_evidence_order(env, items, len);
}

static void check_resolved_missing_and_fail(TestEnv *env, size_t len)
{
    const CpRequirementResult *eval = &env->result.evaluations[0];
    check_cond(env, run_text(env, env->build, len) == CP_REQ_OP_OK
               && eval->state == CP_EVIDENCE_NOT_CHECKED
               && eval->reason == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && eval->case_count == 2U
               && eval->cases[0].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && eval->cases[1].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && env->result.counts.cases_not_checked == 2U ? 1 : 0,
               "fully resolved missing evidence reports both cases");
    CpRequirementEvidence items[2];
    set_evidence(&items[0], "PWR-01", CP_OPERATING_NOMINAL,
                 INT64_C(5000000), CP_UNIT_V);
    set_evidence(&items[1], "PWR-01", CP_OPERATING_TRANSIENT,
                 INT64_C(5400000), CP_UNIT_V);
    check_cond(env, run_with_evidence(env, env->build, len, items, 2U)
               == CP_REQ_OP_OK
               && eval->state == CP_EVIDENCE_FAIL
               && eval->reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && eval->cases[0].state == CP_EVIDENCE_PASS
               && eval->cases[1].state == CP_EVIDENCE_FAIL
               && env->result.counts.pass == 0U
               && env->result.counts.fail == 1U
               && env->result.counts.cases_pass == 1U
               && env->result.counts.cases_fail == 1U ? 1 : 0,
               "fully resolved failure overrides passing case");
    check_cond(env, run_with_evidence(env, env->build, len, &items[1], 1U)
               == CP_REQ_OP_OK
               && eval->state == CP_EVIDENCE_FAIL
               && eval->reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && eval->cases[0].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && eval->cases[1].state == CP_EVIDENCE_FAIL
               && env->result.counts.cases_fail == 1U
               && env->result.counts.cases_not_checked == 1U ? 1 : 0,
               "fully resolved failure overrides missing case");
}

static void check_resolved_pass_and_failures(TestEnv *env, size_t len)
{
    const CpRequirementResult *eval = &env->result.evaluations[0];
    CpRequirementEvidence items[2];
    set_evidence(&items[0], "PWR-01", CP_OPERATING_NOMINAL,
                 INT64_C(5000000), CP_UNIT_V);
    set_evidence(&items[1], "PWR-01", CP_OPERATING_TRANSIENT,
                 INT64_C(5200000), CP_UNIT_V);
    check_cond(env, run_with_evidence(env, env->build, len, items, 2U)
               == CP_REQ_OP_OK
               && eval->state == CP_EVIDENCE_PASS
               && eval->reason == CP_EVIDENCE_REASON_NONE
               && eval->cases[0].state == CP_EVIDENCE_PASS
               && eval->cases[1].state == CP_EVIDENCE_PASS
               && env->result.counts.pass == 1U
               && env->result.counts.cases_pass == 2U ? 1 : 0,
               "fully resolved passing cases give aggregate PASS");
    check_cond(env, run_with_evidence(env, env->build, len, &items[1], 1U)
               == CP_REQ_OP_OK
               && eval->state == CP_EVIDENCE_NOT_CHECKED
               && eval->reason == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && eval->cases[0].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && eval->cases[1].state == CP_EVIDENCE_PASS
               && env->result.counts.not_checked == 1U
               && env->result.counts.cases_pass == 1U
               && env->result.counts.cases_not_checked == 1U ? 1 : 0,
               "fully resolved missing case blocks PASS");
    set_evidence(&items[0], "PWR-01", CP_OPERATING_NOMINAL,
                 INT64_C(4700000), CP_UNIT_V);
    set_evidence(&items[1], "PWR-01", CP_OPERATING_TRANSIENT,
                 INT64_C(5400000), CP_UNIT_V);
    check_cond(env, run_with_evidence(env, env->build, len, items, 2U)
               == CP_REQ_OP_OK
               && eval->state == CP_EVIDENCE_FAIL
               && eval->reason == CP_EVIDENCE_REASON_BELOW_MIN
               && eval->cases[0].reason == CP_EVIDENCE_REASON_BELOW_MIN
               && eval->cases[1].reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && env->result.counts.cases_fail == 2U ? 1 : 0,
               "fully resolved failures keep first failure reason");
}

static void test_fully_resolved_controls(TestEnv *env)
{
    size_t len = 0U;
    check_cond(env, build_two_case_doc(env, true, true, &len) ? 1 : 0,
               "fully resolved two-case document builds");
    check_resolved_missing_and_fail(env, len);
    check_resolved_pass_and_failures(env, len);
}

static void test_mixed_ambiguity_fail_closed(TestEnv *env)
{
    size_t len = 0U;
    check_cond(env, build_two_case_doc(env, true, false, &len) ? 1 : 0,
               "fail-closed mixed document builds");
    CpRequirementEvidence items[9];
    set_evidence(&items[0], "NOPE", CP_OPERATING_NOMINAL,
                 INT64_C(5400000), CP_UNIT_V);
    expect_validation_failure(env, env->build, len, items, 1U,
        "unknown_requirement",
        "The measured evidence was rejected: unknown_requirement.",
        "mixed ambiguity does not mask unknown evidence ID");
    for (size_t i = 0U; i < 9U; ++i) {
        set_evidence(&items[i], "PWR-01", CP_OPERATING_NOMINAL,
                     INT64_C(5400000), CP_UNIT_V);
    }
    expect_validation_failure(env, env->build, len, items, 9U,
        "limit_exceeded",
        "The measured evidence was rejected: limit_exceeded.",
        "mixed ambiguity does not mask evidence budget failure");
    check_cond(env, run_text(env, "", 0U) == CP_REQ_OP_LOAD_FAILED
               && result_body_empty(&env->result) ? 1 : 0,
               "empty input fails closed");
}

/* Members of one requirement. A test replaces or omits one member, so the
 * document has exactly the named defect. */
enum {
    PART_ID = 0,
    PART_SOURCES = 1,
    PART_LIMITS = 2,
    PART_POINTS = 3,
    PART_VERIFICATION = 4,
    PART_MANDATORY = 5,
    PART_SUBJECT = 6,
    PART_MEASUREMENT = 7,
    PART_COUNT = 8
};

/* id_last moves the ID behind the other members. The parser then has no ID
 * when it reads a defective member. */
static bool append_parts(char *out, size_t cap, size_t *used, // NOLINT(bugprone-easily-swappable-parameters)
                         size_t slot, const char *text, bool id_last)
{
    static const char *const good[PART_COUNT] = {
        ",\"id\":\"BAD-1\"",
        ",\"sources\":[{\"reference\":\"brief#load\",\"excerpt\":\"e\"}]",
        ",\"limits\":{\"min\":1,\"max\":2,\"unit\":\"V\"}",
        ",\"operating_points\":[{\"point\":\"nominal\",\"conditions\":["
        "{\"name\":\"input\",\"value\":24,\"unit\":\"V\"}]}]",
        ",\"verification\":[{\"name\":\"v\",\"kind\":\"bench\","
        "\"required_at\":[\"production\"]}]",
        ",\"mandatory\":true",
        ",\"subject\":\"X\"",
        ",\"measurement\":\"voltage\""
    };
    bool ok = append_text(out, cap, used, "{");
    bool first = true;
    for (size_t i = 0U; ok && i < PART_COUNT; ++i) {
        size_t part = (i + (id_last ? 1U : 0U)) % PART_COUNT;
        const char *member = part == slot ? text : good[part];
        if (member[0] != '\0') {
            ok = append_text(out, cap, used, first ? &member[1] : member);
            first = false;
        }
    }
    return (bool)(ok && append_text(out, cap, used, "}"));
}

/* Put one valid requirement first, so a correct index is 1 and not 0. */
static bool build_second_requirement(TestEnv *env, size_t slot, // NOLINT(bugprone-easily-swappable-parameters)
                                     const char *text, size_t *len)
{
    char items[4096] = {0};
    size_t used = 0U;
    return (bool)(append_parts(items, sizeof items, &used, PART_ID,
                               ",\"id\":\"OK-1\"", false)
                  && append_text(items, sizeof items, &used, ",")
                  && append_parts(items, sizeof items, &used, slot, text,
                                  env->id_last)
                  && build_document(env->build, sizeof env->build, len,
                                    items, NULL));
}

typedef struct {
    size_t slot;
    const char *text;
    const char *category;
    const char *reason;
    const char *diagnostic;
} RejectCase;

static void check_rejection(TestEnv *env, const RejectCase *item)
{
    size_t len = 0U;
    check_cond(env, build_second_requirement(env, item->slot, item->text,
                                             &len) ? 1 : 0,
               "defective requirement document builds");
    CpRequirementEvidence evidence;
    set_evidence(&evidence, "OK-1", CP_OPERATING_NOMINAL, INT64_C(1500000),
                 CP_UNIT_V);
    check_cond(env, run_with_evidence(env, env->build, len, &evidence, 1U)
               == CP_REQ_OP_LOAD_FAILED
               && strcmp(env->result.error.category, item->category) == 0
               && strcmp(env->result.error.reason, item->reason) == 0
               && env->result.validation.count == 1U
               && !env->result.validation.truncated
               && rejected_body_empty(&env->result) ? 1 : 0,
               item->diagnostic);
    write_report(env);
    char tail[512] = {0};
    size_t used = 0U;
    check_cond(env, append_text(tail, sizeof tail, &used,
                   "\"validation_issues\":1},\"requirements\":[],"
                   "\"questions\":[],\"resolutions\":[],\"validation\":[")
               && append_text(tail, sizeof tail, &used, item->diagnostic)
               && append_text(tail, sizeof tail, &used, "]}") ? 1 : 0,
               "expected diagnostic builds");
    check_contains(env, env->json, tail, item->diagnostic);
    check_contains(env, env->json,
        "\"ok\":false,\"complete\":false,\"truncated\":false,"
        "\"changed\":false", "rejection report header");
}

static void test_missing_information_diagnostics(TestEnv *env)
{
    static const RejectCase cases[] = {
        {PART_LIMITS, "", "missing_information", "missing_information",
         "{\"issue\":\"missing_limit\",\"requirement_id\":\"BAD-1\","
         "\"index\":1,\"detail\":\"limits\",\"class\":\"missing\"}"},
        {PART_LIMITS, ",\"limits\":{}", "missing_information",
         "missing_information",
         "{\"issue\":\"missing_limit\",\"requirement_id\":\"BAD-1\","
         "\"index\":1,\"detail\":\"limits\",\"class\":\"missing\"}"},
        {PART_SOURCES, "", "missing_information", "missing_information",
         "{\"issue\":\"missing_source\",\"requirement_id\":\"BAD-1\","
         "\"index\":1,\"detail\":\"sources\",\"class\":\"missing\"}"},
        {PART_VERIFICATION, "", "missing_information", "missing_information",
         "{\"issue\":\"missing_verification\",\"requirement_id\":\"BAD-1\","
         "\"index\":1,\"detail\":\"verifications\",\"class\":\"missing\"}"},
        {PART_POINTS, "", "missing_information", "missing_information",
         "{\"issue\":\"missing_case\",\"requirement_id\":\"BAD-1\","
         "\"index\":1,\"detail\":\"cases\",\"class\":\"missing\"}"},
        {PART_MANDATORY, "", "missing_information", "missing_information",
         "{\"issue\":\"missing_mandatory\",\"requirement_id\":\"BAD-1\","
         "\"index\":1,\"detail\":\"mandatory\",\"class\":\"missing\"}"},
        {PART_ID, "", "missing_information", "missing_information",
         "{\"issue\":\"missing_id\",\"requirement_id\":\"\","
         "\"index\":1,\"detail\":\"id\",\"class\":\"missing\"}"}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        check_rejection(env, &cases[i]);
    }
    size_t len = 0U;
    check_cond(env, build_second_requirement(env, PART_COUNT, "", &len)
               && run_text(env, env->build, len) == CP_REQ_OP_OK
               && env->result.counts.requirements == 2U ? 1 : 0,
               "complete requirement pair is accepted");
}

static void test_invalid_input_diagnostics(TestEnv *env)
{
    static const RejectCase cases[] = {
        {PART_ID, ",\"id\":\"OK-1\"", "invalid_input", "invalid_requirement",
         "{\"issue\":\"duplicate_id\",\"requirement_id\":\"OK-1\","
         "\"index\":1,\"detail\":\"duplicate id\",\"class\":\"invalid\"}"},
        {PART_ID, ",\"id\":\"BAD 1\"", "invalid_input", "invalid_requirement",
         "{\"issue\":\"invalid_id\",\"requirement_id\":\"BAD 1\","
         "\"index\":1,\"detail\":\"id\",\"class\":\"invalid\"}"},
        {PART_LIMITS, ",\"limits\":{\"min\":1,\"unit\":\"A\"}",
         "invalid_input", "invalid_requirement",
         "{\"issue\":\"incompatible_unit\",\"requirement_id\":\"BAD-1\","
         "\"index\":1,\"detail\":\"limits.min\",\"class\":\"invalid\"}"},
        {PART_LIMITS, ",\"limits\":{\"min\":3,\"max\":2,\"unit\":\"V\"}",
         "invalid_input", "invalid_requirement",
         "{\"issue\":\"contradictory_range\",\"requirement_id\":\"BAD-1\","
         "\"index\":1,\"detail\":\"limits.range\",\"class\":\"invalid\"}"},
        {PART_LIMITS, ",\"limits\":{\"max\":9223.373,\"unit\":\"kV\"}",
         "invalid_input", "invalid_requirement",
         "{\"issue\":\"value_overflow\",\"requirement_id\":\"BAD-1\","
         "\"index\":1,\"detail\":\"limits.max\",\"class\":\"invalid\"}"}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        check_rejection(env, &cases[i]);
    }
    size_t len = 0U;
    check_cond(env, build_second_requirement(env, PART_LIMITS,
                   ",\"limits\":{\"min\":3,\"max\":2,\"unit\":\"V\"},"
                   "\"brief\":1", &len)
               && run_text(env, env->build, len) == CP_REQ_OP_LOAD_FAILED
               && strcmp(env->result.error.reason, "unknown_field") == 0
               && result_body_empty(&env->result) ? 1 : 0,
               "schema errors have no requirement diagnostics");
    check_cond(env, run_text(env, INVALID_AMBIGUOUS_JSON,
                             strlen(INVALID_AMBIGUOUS_JSON))
               == CP_REQ_OP_LOAD_FAILED
               && env->result.validation.count == 2U
               && rejected_body_empty(&env->result) ? 1 : 0,
               "missing subject beside ambiguity lists both diagnostics");
    write_report(env);
    check_contains(env, env->json,
        "\"validation\":[{\"issue\":\"missing_subject\","
        "\"requirement_id\":\"BAD-1\",\"index\":0,\"detail\":\"subject\","
        "\"class\":\"missing\"},{\"issue\":\"ambiguous_load_mode\","
        "\"requirement_id\":\"BAD-1\",\"index\":0,\"detail\":\"load_mode\","
        "\"class\":\"missing\"}]}", "missing subject diagnostics JSON");
}

/* One omitted required member. The first requirement and the first trace are
 * complete, so a correct index is 1. */
typedef struct {
    size_t slot;
    const char *text;
    const char *issue;
    const char *detail;
} OmitCase;

static bool build_diagnostic(char *out, size_t cap, const char *issue, // NOLINT(bugprone-easily-swappable-parameters)
                             const char *id, const char *detail)
{
    size_t used = 0U;
    return (bool)(append_text(out, cap, &used, "{\"issue\":\"")
                  && append_text(out, cap, &used, issue)
                  && append_text(out, cap, &used, "\",\"requirement_id\":\"")
                  && append_text(out, cap, &used, id)
                  && append_text(out, cap, &used,
                                 "\",\"index\":1,\"detail\":\"")
                  && append_text(out, cap, &used, detail)
                  && append_text(out, cap, &used,
                                 "\",\"class\":\"missing\"}"));
}

#define POINT_WITH(condition) \
    ",\"operating_points\":[{\"point\":\"nominal\",\"conditions\":[" \
    condition "]}]"
#define VERIFY_WITH(members) ",\"verification\":[{" members "}]"

static const OmitCase OMITTED_MEMBERS[] = {
    {PART_ID, "", "missing_id", "id"},
    {PART_SOURCES, "", "missing_source", "sources"},
    {PART_SOURCES, ",\"sources\":[{\"excerpt\":\"e\"}]",
     "missing_source_reference", "source.reference"},
    {PART_SOURCES, ",\"sources\":[{}]",
     "missing_source_reference", "source.reference"},
    {PART_SUBJECT, "", "missing_subject", "subject"},
    {PART_MEASUREMENT, "", "missing_measurement", "measurement"},
    {PART_LIMITS, "", "missing_limit", "limits"},
    {PART_LIMITS, ",\"limits\":{\"unit\":\"V\"}", "missing_limit", "limits"},
    {PART_LIMITS, ",\"limits\":{\"min\":1,\"max\":2}",
     "missing_unit", "limits.unit"},
    {PART_LIMITS, ",\"limits\":{\"min\":1}", "missing_unit", "limits.unit"},
    {PART_LIMITS, ",\"limits\":{\"max\":2}", "missing_unit", "limits.unit"},
    {PART_LIMITS,
     ",\"limits\":{\"min\":1,\"max\":{\"value\":2,\"unit\":\"V\"}}",
     "missing_unit", "limits.unit"},
    {PART_LIMITS, ",\"limits\":{\"min\":{\"value\":1}}",
     "missing_unit", "limits.min.unit"},
    {PART_LIMITS, ",\"limits\":{\"max\":{\"value\":2},\"min\":1,"
     "\"unit\":\"V\"}", "missing_unit", "limits.max.unit"},
    {PART_LIMITS, ",\"limits\":{\"min\":{\"unit\":\"V\"}}",
     "missing_value", "limits.min.value"},
    {PART_LIMITS, ",\"limits\":{\"min\":1,\"max\":{\"unit\":\"V\"},"
     "\"unit\":\"V\"}", "missing_value", "limits.max.value"},
    {PART_POINTS, "", "missing_case", "cases"},
    {PART_POINTS, ",\"operating_points\":[{\"conditions\":["
     "{\"name\":\"input\",\"value\":24,\"unit\":\"V\"}]}]",
     "missing_operating_point", "case.point"},
    {PART_POINTS, ",\"operating_points\":[{\"point\":\"nominal\"}]",
     "missing_condition", "conditions"},
    {PART_POINTS, POINT_WITH("{\"value\":24,\"unit\":\"V\"}"),
     "missing_condition_name", "condition.name"},
    {PART_POINTS,
     POINT_WITH("{\"kind\":\"load_mode\",\"mode\":\"peak\"}"),
     "missing_condition_name", "condition.name"},
    {PART_POINTS, POINT_WITH("{\"name\":\"input\",\"value\":24}"),
     "missing_unit", "condition.unit"},
    {PART_POINTS, POINT_WITH("{\"name\":\"load\",\"min\":2,\"max\":2}"),
     "missing_unit", "condition.unit"},
    {PART_POINTS, POINT_WITH("{\"name\":\"input\",\"unit\":\"V\"}"),
     "missing_bound", "condition.value"},
    {PART_POINTS, POINT_WITH("{\"name\":\"input\"}"),
     "missing_bound", "condition.value"},
    {PART_POINTS,
     POINT_WITH("{\"name\":\"input\",\"kind\":\"quantity\"}"),
     "missing_bound", "condition.value"},
    {PART_POINTS, POINT_WITH("{\"name\":\"input\",\"max\":2,\"unit\":\"V\"}"),
     "missing_bound", "condition.min"},
    {PART_POINTS, POINT_WITH("{\"name\":\"input\",\"min\":2,\"unit\":\"V\"}"),
     "missing_bound", "condition.max"},
    {PART_POINTS, POINT_WITH("{\"name\":\"input\",\"value\":{\"value\":2}}"),
     "missing_unit", "condition.value.unit"},
    {PART_POINTS,
     POINT_WITH("{\"name\":\"input\",\"value\":{\"unit\":\"V\"}}"),
     "missing_value", "condition.value.value"},
    {PART_POINTS, POINT_WITH("{\"name\":\"input\",\"min\":{\"value\":1},"
     "\"max\":{\"value\":2,\"unit\":\"V\"}}"),
     "missing_unit", "condition.min.unit"},
    {PART_POINTS, POINT_WITH("{\"name\":\"input\",\"min\":{\"unit\":\"V\"},"
     "\"max\":{\"value\":-2,\"unit\":\"V\"}}"),
     "missing_value", "condition.min.value"},
    {PART_POINTS, POINT_WITH("{\"name\":\"input\",\"min\":1,"
     "\"max\":{\"value\":2},\"unit\":\"V\"}"),
     "missing_unit", "condition.max.unit"},
    {PART_POINTS, POINT_WITH("{\"name\":\"input\",\"min\":1,"
     "\"max\":{\"unit\":\"V\"},\"unit\":\"V\"}"),
     "missing_value", "condition.max.value"},
    {PART_POINTS, POINT_WITH("{\"name\":\"m\",\"kind\":\"load_mode\"}"),
     "missing_load_mode", "condition.mode"},
    {PART_POINTS, POINT_WITH("{\"name\":\"m\",\"mode\":\"peak\"}"),
     "missing_condition_kind", "condition.kind"},
    {PART_VERIFICATION, "", "missing_verification", "verifications"},
    {PART_VERIFICATION,
     VERIFY_WITH("\"kind\":\"bench\",\"required_at\":[\"production\"]"),
     "missing_verification_name", "verification.name"},
    {PART_VERIFICATION,
     VERIFY_WITH("\"name\":\"v\",\"required_at\":[\"production\"]"),
     "missing_verification_kind", "verification.kind"},
    {PART_VERIFICATION, VERIFY_WITH("\"name\":\"v\",\"kind\":\"bench\""),
     "missing_approval_stage", "verification.stages"},
    {PART_MANDATORY, "", "missing_mandatory", "mandatory"}
};

static void test_every_omitted_member(TestEnv *env)
{
    for (size_t order = 0U; order < 2U; ++order) {
        env->id_last = (bool)(order == 1U);
        for (size_t i = 0U;
             i < sizeof OMITTED_MEMBERS / sizeof OMITTED_MEMBERS[0]; ++i) {
            const OmitCase *item = &OMITTED_MEMBERS[i];
            char diagnostic[256] = {0};
            check_cond(env, build_diagnostic(diagnostic, sizeof diagnostic,
                           item->issue,
                           item->slot == PART_ID ? "" : "BAD-1",
                           item->detail) ? 1 : 0, "omission text builds");
            const RejectCase expected = {
                item->slot, item->text, "missing_information",
                "missing_information", diagnostic
            };
            check_rejection(env, &expected);
        }
    }
    env->id_last = false;
}

typedef struct {
    size_t slot;
    const char *text;
    const char *category;
    const char *reason;
    const char *label;
} SlotCase;

static void run_slot_cases(TestEnv *env, const SlotCase *cases, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        size_t len = 0U;
        bool built = build_second_requirement(env, cases[i].slot,
                                              cases[i].text, &len);
        CpRequirementsOperationStatus expected =
            cases[i].reason[0] == '\0' ? CP_REQ_OP_OK : CP_REQ_OP_LOAD_FAILED;
        check_cond(env, built && run_text(env, env->build, len) == expected
                   && strcmp(env->result.error.category, cases[i].category)
                        == 0
                   && strcmp(env->result.error.reason, cases[i].reason) == 0
                   ? 1 : 0, cases[i].label);
    }
}

/* A value that is present and wrong stays invalid, also beside an omission. */
static void test_wrong_values_stay_invalid(TestEnv *env)
{
    static const SlotCase cases[] = {
        {PART_LIMITS, ",\"limits\":{\"min\":1,\"unit\":\"furlong\"}",
         "invalid_input", "invalid_value", "unknown limit unit"},
        {PART_LIMITS, ",\"limits\":{\"min\":1,\"unit\":null}",
         "invalid_input", "invalid_value", "null limit unit"},
        {PART_LIMITS, ",\"limits\":{\"min\":{\"value\":\"1\"}}",
         "invalid_input", "invalid_value", "text value without unit"},
        {PART_LIMITS, ",\"limits\":{\"min\":{\"unit\":\"mV\"},"
         "\"unit\":\"V\"}", "invalid_input", "invalid_value",
         "unit conflict beside an omitted value"},
        {PART_LIMITS, ",\"limits\":{\"min\":{\"unit\":\"A\"}}",
         "invalid_input", "invalid_requirement",
         "wrong dimension beside an omitted value"},
        {PART_POINTS, ",\"operating_points\":[{\"point\":\"peak\"}]",
         "invalid_input", "invalid_value", "unknown point"},
        {PART_POINTS, ",\"operating_points\":[{\"point\":1}]",
         "invalid_input", "invalid_value", "point with the wrong type"},
        {PART_POINTS, POINT_WITH("{\"name\":\"bad name\",\"value\":1}"),
         "invalid_input", "invalid_requirement",
         "invalid condition name beside an omitted unit"},
        {PART_POINTS, POINT_WITH("{\"name\":\"input\","
         "\"min\":{\"value\":2,\"unit\":\"V\"},\"max\":{\"unit\":\"A\"}}"),
         "invalid_input", "invalid_requirement",
         "different dimensions beside an omitted value"},
        {PART_POINTS, POINT_WITH("{\"name\":\"m\",\"kind\":\"load_mode\","
         "\"mode\":\"magic\"}"), "invalid_input", "invalid_value",
         "unknown load mode"},
        {PART_POINTS, POINT_WITH("{\"name\":\"m\",\"kind\":\"load_mode\","
         "\"value\":1}"), "invalid_input", "invalid_value",
         "quantity field in a load mode without mode"},
        {PART_POINTS, POINT_WITH("{\"name\":\"m\",\"mode\":\"peak\","
         "\"value\":1,\"unit\":\"A\"}"), "invalid_input", "invalid_value",
         "mode beside a quantity without kind"},
        {PART_POINTS, POINT_WITH("{\"name\":\"m\",\"kind\":\"quantity\","
         "\"mode\":\"peak\"}"), "invalid_input", "invalid_value",
         "mode in a quantity condition"},
        {PART_POINTS, POINT_WITH("{\"name\":\"input\",\"value\":1,"
         "\"min\":1}"), "invalid_input", "invalid_value",
         "single value beside a bound without unit"},
        {PART_VERIFICATION, VERIFY_WITH("\"kind\":\"magic\""),
         "invalid_input", "invalid_value", "unknown verification kind"},
        {PART_VERIFICATION, VERIFY_WITH("\"name\":\"a b\""),
         "invalid_input", "invalid_requirement",
         "invalid verification name beside omissions"},
        {PART_SOURCES, ",\"sources\":[{\"reference\":\"a b\"}]",
         "invalid_input", "invalid_requirement", "invalid reference"},
        {PART_MANDATORY, ",\"mandatory\":1", "invalid_input",
         "invalid_value", "mandatory with the wrong type"}
    };
    run_slot_cases(env, cases, sizeof cases / sizeof cases[0]);
}

static void test_optional_members_stay_optional(TestEnv *env)
{
    static const SlotCase cases[] = {
        {PART_SOURCES, ",\"sources\":[{\"reference\":\"brief#load\"}]",
         "", "", "excerpt is optional"},
        {PART_LIMITS, ",\"limits\":{\"min\":1,\"unit\":\"V\"}",
         "", "", "maximum is optional"},
        {PART_LIMITS, ",\"limits\":{\"max\":{\"value\":2,\"unit\":\"V\"}}",
         "", "", "minimum and enclosing unit are optional"},
        {PART_POINTS, POINT_WITH("{\"name\":\"input\","
         "\"min\":{\"value\":1,\"unit\":\"V\"},"
         "\"max\":{\"value\":2,\"unit\":\"V\"}}"),
         "", "", "condition kind and enclosing unit are optional"},
        {PART_POINTS, POINT_WITH("{\"name\":\"m\",\"kind\":\"load_mode\","
         "\"mode\":\"unspecified\"}"),
         "", "", "stated unspecified mode stays a question"}
    };
    run_slot_cases(env, cases, sizeof cases / sizeof cases[0]);
}

/* Several omissions in one requirement are all reported. A complete case is
 * not a duplicate of a case without a point. */
static void test_combined_omissions(TestEnv *env)
{
    static const char TWO_POINTS[] =
        ",\"operating_points\":[{\"conditions\":[{\"name\":\"input\","
        "\"max\":{}}]},{\"point\":\"nominal\",\"conditions\":["
        "{\"name\":\"input\",\"value\":1,\"unit\":\"V\"}]}]";
    static const char *const issues[] = {
        "missing_operating_point", "missing_bound", "missing_value",
        "missing_unit"
    };
    size_t len = 0U;
    check_cond(env, build_second_requirement(env, PART_POINTS, TWO_POINTS,
                                             &len)
               && run_text(env, env->build, len) == CP_REQ_OP_LOAD_FAILED
               && strcmp(env->result.error.category, "missing_information")
                    == 0
               && env->result.validation.count == 4U ? 1 : 0,
               "combined omissions are all reported");
    for (size_t i = 0U; i < sizeof issues / sizeof issues[0]; ++i) {
        check_cond(env, strcmp(cp_requirement_issue_name(
                       env->result.validation.items[i].issue), issues[i]) == 0
                   && strcmp(env->result.validation.items[i].requirement_id,
                             "BAD-1") == 0 ? 1 : 0, issues[i]);
    }
}

typedef struct {
    const char *text;
    const char *issue;
    const char *detail;
} DocumentOmitCase;

static void test_omitted_document_members(TestEnv *env)
{
    static const DocumentOmitCase cases[] = {
        {"{\"requirements\":[]}", "missing_schema", "document.schema"},
        {"{\"schema\":\"copperline.requirements/1\"}",
         "missing_requirements", "document.requirements"}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        check_cond(env, run_text(env, cases[i].text, strlen(cases[i].text))
                   == CP_REQ_OP_LOAD_FAILED
                   && strcmp(env->result.error.category,
                             "missing_information") == 0
                   && env->result.validation.count == 1U
                   && rejected_body_empty(&env->result)
                   && strcmp(cp_requirement_issue_name(
                          env->result.validation.items[0].issue),
                          cases[i].issue) == 0
                   && strcmp(env->result.validation.items[0].detail,
                             cases[i].detail) == 0 ? 1 : 0, cases[i].issue);
    }
}

static bool build_repeated_parts(TestEnv *env, size_t slot, // NOLINT(bugprone-easily-swappable-parameters)
                                 const char *first, size_t count, size_t *len)
{
    char items[32768] = {0};
    size_t used = 0U;
    bool ok = append_parts(items, sizeof items, &used, slot, first, false);
    for (size_t i = 1U; ok && i < count; ++i) {
        ok = (bool)(append_text(items, sizeof items, &used,
                                ",{\"subject\":\"X\"")
                    && append_text(items, sizeof items, &used, "}"));
    }
    return (bool)(ok && build_document(env->build, sizeof env->build, len,
                                       items, NULL));
}

static void test_diagnostic_capacity(TestEnv *env)
{
    size_t len = 0U;
    static const char LIMIT_ERROR[] =
        "\"ok\":false,\"complete\":false,\"truncated\":true,"
        "\"changed\":false,\"summary\":\"Requirements check failed: "
        "limit_exceeded.\",\"error\":{\"category\":\"limit_exceeded\","
        "\"reason\":\"limit_exceeded\",\"message\":\"The document has more "
        "than 32 open diagnostics. Set the listed load modes in the document "
        "or split it.\"}";
    check_cond(env, build_ambiguous_grid(env, 11U, 3U, &len)
               && run_text(env, env->build, len) == CP_REQ_OP_LOAD_FAILED
               && env->result.load_status == CP_REQ_LOAD_LIMIT_EXCEEDED
               && env->result.validation.truncated
               && env->result.validation.count == CP_REQ_MAX_DIAGNOSTICS
               && rejected_body_empty(&env->result) ? 1 : 0,
               "thirty-three ambiguous cases report a stated limit");
    write_report(env);
    check_contains(env, env->json, LIMIT_ERROR,
                   "ambiguous capacity error JSON");
    check_contains(env, env->json,
        "\"validation_issues\":32},", "ambiguous capacity count JSON");
    check_contains(env, env->json,
        "{\"issue\":\"ambiguous_load_mode\",\"requirement_id\":\"R-10\","
        "\"index\":10,\"detail\":\"load_mode\",\"class\":\"missing\"}]}",
        "ambiguous capacity keeps the last stored ID");
    check_cond(env, build_repeated_parts(env, PART_COUNT, "", 32U, &len)
               && run_text(env, env->build, len) == CP_REQ_OP_LOAD_FAILED
               && strcmp(env->result.error.reason, "missing_information") == 0
               && env->result.validation.truncated
               && env->result.validation.count == CP_REQ_MAX_DIAGNOSTICS
               && env->result.validation.items[0].requirement_index == 1U
               ? 1 : 0, "missing information overflow keeps its class");
    write_report(env);
    check_contains(env, env->json,
        "\"ok\":false,\"complete\":false,\"truncated\":true,",
        "missing information truncation marker");
    check_cond(env, build_repeated_parts(env, PART_ID, ",\"id\":\"BAD 1\"",
                                         32U, &len)
               && run_text(env, env->build, len) == CP_REQ_OP_LOAD_FAILED
               && strcmp(env->result.error.reason, "invalid_requirement") == 0
               && strcmp(env->result.error.category, "invalid_input") == 0
               && env->result.validation.truncated ? 1 : 0,
               "invalid input overflow stays invalid input");
}

/* The invalid item is after the diagnostics that the list can hold. */
static void test_invalid_item_after_capacity(TestEnv *env)
{
    static const char BAD_ID[] = "{\"id\":\"BAD 1\"}";
    static const char NO_LIMIT[] = "{\"id\":\"LATE-1\"}";
    static const char *const late[] = {BAD_ID, NO_LIMIT};
    static const char *const categories[] = {
        "invalid_input", "missing_information"
    };
    size_t len = 0U;
    for (size_t i = 0U; i < 4U; ++i) {
        bool built = i < 2U ? build_ambiguous_grid(env, 11U, 3U, &len)
                            : build_repeated_parts(env, PART_COUNT, "", 20U,
                                                   &len);
        built = (bool)(built && len > 2U);
        size_t used = built ? len - 2U : 0U;
        env->build[used] = '\0';
        built = (bool)(built
            && append_text(env->build, sizeof env->build, &used, ",")
            && append_text(env->build, sizeof env->build, &used, late[i % 2U])
            && append_text(env->build, sizeof env->build, &used, "]}"));
        check_cond(env, built
                   && run_text(env, env->build, used) == CP_REQ_OP_LOAD_FAILED
                   && env->result.validation.truncated
                   && env->result.validation.count == CP_REQ_MAX_DIAGNOSTICS
                   && cp_requirement_issue_is_missing(
                          env->result.validation.items[31].issue)
                   && strcmp(env->result.error.category,
                             categories[i % 2U]) == 0 ? 1 : 0,
                   i % 2U == 0U ? "invalid item after the capacity"
                                : "missing item after the capacity");
    }
}

static void test_undeclared_case_evidence(TestEnv *env)
{
    static const CpOperatingPoint points[] = {
        CP_OPERATING_WORST_CASE, CP_OPERATING_TRANSIENT, CP_OPERATING_COUNT
    };
    static const int64_t values[] = {INT64_C(5000000), INT64_C(9000000)};
    static const char MESSAGE[] =
        "The measured evidence was rejected: unknown_case.";
    size_t len = strlen(TWO_LIMIT_JSON);
    for (size_t i = 0U; i < 6U; ++i) {
        CpRequirementEvidence items[2];
        set_evidence(&items[0], "R-5V", points[i % 3U], values[i / 3U],
                     CP_UNIT_V);
        set_evidence(&items[1], "R-5V", CP_OPERATING_NOMINAL,
                     INT64_C(5000000), CP_UNIT_V);
        expect_validation_failure(env, TWO_LIMIT_JSON, len, items, 1U,
            "unknown_case", MESSAGE, "undeclared case evidence alone");
        write_report(env);
        check_error_json(env, "unknown_case", MESSAGE,
                         "undeclared case evidence JSON");
        expect_validation_failure(env, TWO_LIMIT_JSON, len, items, 2U,
            "unknown_case", MESSAGE,
            "undeclared case evidence before a passing nominal case");
        CpRequirementEvidence swap = items[0];
        items[0] = items[1];
        items[1] = swap;
        expect_validation_failure(env, TWO_LIMIT_JSON, len, items, 2U,
            "unknown_case", MESSAGE,
            "undeclared case evidence after a passing nominal case");
        expect_validation_failure(env, env->text, env->amb_len, &items[1], 1U,
            "unknown_requirement",
            "The measured evidence was rejected: unknown_requirement.",
            "unknown requirement stays the first reason");
    }
}

static bool build_unit_range_document(TestEnv *env, const char *measurement, // NOLINT(bugprone-easily-swappable-parameters)
                                      const char *limit, size_t *len)
{
    char item[2048] = {0};
    size_t used = 0U;
    return (bool)(
        append_text(item, sizeof item, &used,
            "{\"id\":\"RNG-1\",\"subject\":\"X\","
            "\"sources\":[{\"reference\":\"brief#x\"}],\"measurement\":\"")
        && append_text(item, sizeof item, &used, measurement)
        && append_text(item, sizeof item, &used, "\",\"limits\":{\"max\":")
        && append_text(item, sizeof item, &used, limit)
        && append_text(item, sizeof item, &used,
            "},\"operating_points\":[{\"point\":\"nominal\",\"conditions\":["
            "{\"name\":\"input\",\"value\":24,\"unit\":\"V\"}]}],"
            "\"verification\":[{\"name\":\"v\",\"kind\":\"bench\","
            "\"required_at\":[\"production\"]}],\"mandatory\":true}")
        && build_document(env->build, sizeof env->build, len, item, NULL));
}

static void test_resistance_and_capacitance_range(TestEnv *env)
{
    static const struct {
        const char *measurement;
        const char *limit;
        bool accepted;
    } cases[] = {
        {"resistance", "{\"value\":9.223372,\"unit\":\"Mohm\"}", true},
        {"resistance", "{\"value\":9.223373,\"unit\":\"Mohm\"}", false},
        {"resistance", "{\"value\":10,\"unit\":\"Mohm\"}", false},
        {"resistance", "{\"value\":10000,\"unit\":\"kohm\"}", false},
        {"capacitance", "{\"value\":9.223372,\"unit\":\"F\"}", true},
        {"capacitance", "{\"value\":9.223373,\"unit\":\"F\"}", false},
        {"capacitance", "{\"value\":10000,\"unit\":\"mF\"}", false}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        size_t len = 0U;
        check_cond(env, build_unit_range_document(env, cases[i].measurement,
                                                  cases[i].limit, &len)
                   ? 1 : 0, "range document builds");
        CpRequirementsOperationStatus status = run_text(env, env->build, len);
        write_report(env);
        if (cases[i].accepted) {
            check_cond(env, status == CP_REQ_OP_OK ? 1 : 0,
                       "maximum representable limit is accepted");
            continue;
        }
        check_cond(env, status == CP_REQ_OP_LOAD_FAILED ? 1 : 0,
                   "limit over the representable range is rejected");
        check_contains(env, env->json,
            "\"validation\":[{\"issue\":\"value_overflow\","
            "\"requirement_id\":\"RNG-1\",\"index\":0,"
            "\"detail\":\"limits.max\",\"class\":\"invalid\"}]}",
            "range overflow names the requirement");
    }
    size_t len = 0U;
    CpRequirementEvidence item;
    set_evidence(&item, "RNG-1", CP_OPERATING_NOMINAL, INT64_C(10000000),
                 CP_UNIT_MEGOHM);
    check_cond(env, build_unit_range_document(env, "resistance",
                   "{\"value\":1,\"unit\":\"Mohm\"}", &len)
               && run_with_evidence(env, env->build, len, &item, 1U)
                    == CP_REQ_OP_OK
               && env->result.evaluations[0].state == CP_EVIDENCE_NOT_CHECKED
               && env->result.evaluations[0].reason
                    == CP_EVIDENCE_REASON_VALUE_OVERFLOW ? 1 : 0,
               "10 Mohm measurement is not checked and never passes");
}

/* Stored traces for one requirement: nominal is resolved as continuous,
 * worst_case is resolved as peak and transient is still ambiguous. */
static const char TRACED_REQUIREMENT[] =
    "{\"id\":\"T-1\",\"sources\":[{\"reference\":\"brief#output\","
    "\"excerpt\":\"o\"},{\"reference\":\"brief#load\",\"excerpt\":\"e\"}],"
    "\"subject\":\"X\",\"measurement\":\"voltage\","
    "\"limits\":{\"min\":1,\"max\":2,\"unit\":\"V\"},\"operating_points\":["
    "{\"point\":\"nominal\",\"conditions\":["
    "{\"name\":\"load\",\"min\":1,\"max\":2,\"unit\":\"A\"},"
    "{\"name\":\"load_mode\",\"kind\":\"load_mode\","
    "\"mode\":\"continuous\"}]},"
    "{\"point\":\"worst_case\",\"conditions\":["
    "{\"name\":\"mode\",\"kind\":\"load_mode\",\"mode\":\"peak\"}]},"
    "{\"point\":\"transient\",\"conditions\":["
    "{\"name\":\"load\",\"min\":3,\"max\":3,\"unit\":\"A\"}]}],"
    "\"verification\":[{\"name\":\"v\",\"kind\":\"bench\","
    "\"required_at\":[\"production\"]}],\"mandatory\":true}";

typedef struct {
    const char *id;
    const char *reference;
    const char *excerpt;
    const char *subject;
    const char *point;
    const char *condition;
    const char *bounds;
    const char *mode;
} TraceParts;

static bool append_trace_parts(char *out, size_t cap, size_t *used,
                               const TraceParts *trace)
{
    const char *const pairs[][2] = {
        {"{\"requirement_id\":\"", trace->id},
        {"\",\"source_reference\":\"", trace->reference},
        {"\",\"source_excerpt\":\"", trace->excerpt},
        {"\",\"subject\":\"", trace->subject},
        {"\",\"point\":\"", trace->point},
        {"\",\"condition_name\":\"", trace->condition},
        {"\"", trace->bounds},
        {",\"resolved_mode\":\"", trace->mode}
    };
    bool ok = true;
    for (size_t i = 0U; ok && i < sizeof pairs / sizeof pairs[0]; ++i) {
        ok = (bool)(append_text(out, cap, used, pairs[i][0])
                    && append_text(out, cap, used, pairs[i][1]));
    }
    return (bool)(ok && append_text(out, cap, used,
        "\",\"resolution_source\":\"engineer:r\"}"));
}

static bool build_traced_document(TestEnv *env, const TraceParts *traces,
                                  size_t count, size_t *len)
{
    char items[4096] = {0};
    size_t used = 0U;
    bool ok = true;
    for (size_t i = 0U; ok && i < count; ++i) {
        ok = (bool)(append_text(items, sizeof items, &used,
                                i > 0U ? "," : "")
                    && append_trace_parts(items, sizeof items, &used,
                                          &traces[i]));
    }
    return (bool)(ok && build_document(env->build, sizeof env->build, len,
                                       TRACED_REQUIREMENT, items));
}

typedef struct {
    TraceParts trace;
    const char *diagnostic;
} TraceRejectCase;

static void check_trace_rejection(TestEnv *env, const TraceRejectCase *item)
{
    size_t len = 0U;
    const TraceParts traces[2] = {
        {"T-1", "", "", "X", "worst_case", "mode", "", "peak"}, item->trace
    };
    check_cond(env, build_traced_document(env, traces, 2U, &len)
               && run_text(env, env->build, len) == CP_REQ_OP_LOAD_FAILED
               && env->result.load_status == CP_REQ_LOAD_INVALID_RESOLUTION
               && strcmp(env->result.error.category, "invalid_input") == 0
               && strcmp(env->result.error.reason, "invalid_resolution") == 0
               && rejected_body_empty(&env->result) ? 1 : 0,
               item->diagnostic);
    write_report(env);
    check_contains(env, env->json, item->diagnostic, item->diagnostic);
    check_contains(env, env->json,
                   "\"requirements\":[],\"questions\":[],"
                   "\"resolutions\":[],\"validation\":[{",
                   "contradictory trace is not echoed");
}

static void test_contradictory_traces(TestEnv *env)
{
    static const TraceRejectCase cases[] = {
        {{"NOPE", "brief#load", "e", "X", "nominal", "load",
          ",\"min\":1,\"max\":2,\"unit\":\"A\"", "continuous"},
         "[{\"issue\":\"unknown_requirement\",\"requirement_id\":\"NOPE\","
         "\"index\":1,\"detail\":\"resolution.requirement_id\","
         "\"class\":\"invalid\"}]"},
        {{"T-1", "brief#output", "e", "X", "nominal", "load",
          ",\"min\":1,\"max\":2,\"unit\":\"A\"", "continuous"},
         "[{\"issue\":\"conflicting_resolution\",\"requirement_id\":\"T-1\","
         "\"index\":1,\"detail\":\"resolution.source_reference\","
         "\"class\":\"invalid\"}]"},
        {{"T-1", "brief#load", "other", "X", "nominal", "load",
          ",\"min\":1,\"max\":2,\"unit\":\"A\"", "continuous"},
         "\"index\":1,\"detail\":\"resolution.source_excerpt\","},
        {{"T-1", "brief#load", "e", "Y", "nominal", "load",
          ",\"min\":1,\"max\":2,\"unit\":\"A\"", "continuous"},
         "\"index\":1,\"detail\":\"resolution.subject\","},
        {{"T-1", "brief#load", "e", "X", "nominal", "load_mode",
          ",\"min\":1,\"max\":2,\"unit\":\"A\"", "continuous"},
         "\"index\":1,\"detail\":\"resolution.condition_name\","},
        {{"T-1", "brief#load", "e", "X", "nominal", "load",
          ",\"min\":1,\"max\":3,\"unit\":\"A\"", "continuous"},
         "[{\"issue\":\"conflicting_resolution\",\"requirement_id\":\"T-1\","
         "\"index\":1,\"detail\":\"resolution.bounds\","
         "\"class\":\"invalid\"}]"},
        {{"T-1", "brief#load", "e", "X", "nominal", "load",
          ",\"min\":1,\"max\":2,\"unit\":\"A\"", "peak"},
         "[{\"issue\":\"conflicting_resolution\",\"requirement_id\":\"T-1\","
         "\"index\":1,\"detail\":\"resolution.resolved_mode\","
         "\"class\":\"invalid\"}]"},
        {{"T-1", "", "", "X", "worst_case", "mode", "", "peak"},
         "[{\"issue\":\"duplicate_resolution\",\"requirement_id\":\"T-1\","
         "\"index\":1,\"detail\":\"resolution.point\","
         "\"class\":\"invalid\"}]"},
        {{"T-1", "", "", "X", "worst_case", "mode", "", "continuous"},
         "[{\"issue\":\"duplicate_resolution\",\"requirement_id\":\"T-1\","
         "\"index\":1,\"detail\":\"resolution.point\","
         "\"class\":\"invalid\"},{\"issue\":\"conflicting_resolution\","}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        check_trace_rejection(env, &cases[i]);
    }
}

static const char COMPLETE_TRACE[] =
    "{\"requirement_id\":\"T-1\",\"source_reference\":\"\","
    "\"source_excerpt\":\"\",\"subject\":\"X\",\"point\":\"worst_case\","
    "\"condition_name\":\"mode\",\"resolved_mode\":\"peak\","
    "\"resolution_source\":\"engineer:r\"}";

/* Members of a trace for the nominal case. A row replaces one member. */
enum { TRACE_MEMBER_COUNT = 9 };

typedef struct {
    size_t slot;
    const char *text;
    const char *issue;
    const char *detail;
} TraceOmitCase;

static bool build_omitted_trace(TestEnv *env, const TraceOmitCase *item,
                                const char *requirement, size_t *len)
{
    static const char *const good[TRACE_MEMBER_COUNT] = {
        ",\"requirement_id\":\"T-1\"",
        ",\"source_reference\":\"brief#load\"",
        ",\"source_excerpt\":\"e\"",
        ",\"subject\":\"X\"",
        ",\"point\":\"nominal\"",
        ",\"condition_name\":\"load\"",
        ",\"min\":1,\"max\":2,\"unit\":\"A\"",
        ",\"resolved_mode\":\"continuous\"",
        ",\"resolution_source\":\"engineer:r\""
    };
    char items[2048] = {0};
    size_t used = 0U;
    bool ok = (bool)(append_text(items, sizeof items, &used, COMPLETE_TRACE)
                     && append_text(items, sizeof items, &used, ",{"));
    bool first = true;
    for (size_t i = 0U; ok && i < TRACE_MEMBER_COUNT; ++i) {
        const char *member = i == item->slot ? item->text : good[i];
        if (member[0] != '\0') {
            ok = append_text(items, sizeof items, &used,
                             first ? &member[1] : member);
            first = false;
        }
    }
    return (bool)(ok && append_text(items, sizeof items, &used, "}")
                  && build_document(env->build, sizeof env->build, len,
                                    requirement, items));
}

static void check_trace_omission(TestEnv *env, const TraceOmitCase *item)
{
    size_t len = 0U;
    char diagnostic[256] = {0};
    check_cond(env, build_diagnostic(diagnostic, sizeof diagnostic,
                                     item->issue,
                                     item->slot == 0U ? "" : "T-1",
                                     item->detail)
               && build_omitted_trace(env, item, TRACED_REQUIREMENT, &len)
               && run_text(env, env->build, len) == CP_REQ_OP_LOAD_FAILED
               && strcmp(env->result.error.category, "missing_information")
                    == 0
               && strcmp(env->result.error.reason, "missing_information")
                    == 0
               && env->result.validation.count == 1U
               && rejected_body_empty(&env->result) ? 1 : 0, item->detail);
    write_report(env);
    check_contains(env, env->json, diagnostic, item->detail);
}

static void test_omitted_trace_members(TestEnv *env)
{
    static const TraceOmitCase cases[] = {
        {0U, "", "missing_id", "resolution.requirement_id"},
        {1U, "", "missing_source_reference", "resolution.source_reference"},
        {2U, "", "missing_source_excerpt", "resolution.source_excerpt"},
        {3U, "", "missing_subject", "resolution.subject"},
        {4U, "", "missing_operating_point", "resolution.point"},
        {5U, "", "missing_condition_name", "resolution.condition_name"},
        {7U, "", "missing_load_mode", "resolution.resolved_mode"},
        {8U, "", "missing_resolution_source", "resolution.resolution_source"},
        {6U, "", "missing_bound", "resolution.bounds"},
        {6U, ",\"unit\":\"A\"", "missing_bound", "resolution.bounds"},
        {6U, ",\"min\":1,\"unit\":\"A\"", "missing_bound", "resolution.max"},
        {6U, ",\"max\":2,\"unit\":\"A\"", "missing_bound", "resolution.min"},
        {6U, ",\"min\":1,\"max\":2", "missing_unit", "resolution.unit"},
        {6U, ",\"min\":{\"value\":1},\"max\":2,\"unit\":\"A\"",
         "missing_unit", "resolution.min.unit"},
        {6U, ",\"min\":{\"unit\":\"A\"},\"max\":2,\"unit\":\"A\"",
         "missing_value", "resolution.min.value"},
        {6U, ",\"min\":1,\"max\":{\"value\":2},\"unit\":\"A\"",
         "missing_unit", "resolution.max.unit"},
        {6U, ",\"min\":1,\"max\":{\"unit\":\"A\"},\"unit\":\"A\"",
         "missing_value", "resolution.max.value"}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        check_trace_omission(env, &cases[i]);
    }
}

/* A wrong member stays invalid beside an omitted member of the same trace. */
static void test_wrong_trace_values_stay_invalid(TestEnv *env)
{
    static const TraceOmitCase cases[] = {
        {3U, ",\"subject\":\"Y\"", "", "conflicting subject"},
        {4U, ",\"point\":\"peak\"", "", "unknown trace point"},
        {5U, ",\"condition_name\":\"a b\"", "", "invalid condition name"},
        {6U, ",\"min\":{\"unit\":\"V\"},\"max\":{\"unit\":\"V\"}", "",
         "trace dimension beside omitted values"},
        {6U, ",\"min\":{\"value\":9223372.036855,\"unit\":\"A\"}", "",
         "trace overflow beside an omitted bound"},
        {7U, ",\"resolved_mode\":\"unspecified\"", "", "unspecified mode"},
        {7U, ",\"resolved_mode\":\"peak\",\"min\":1", "",
         "duplicate trace key"},
        {8U, ",\"subject\":\"Y\"", "", "duplicate subject key"}
    };
    size_t len = 0U;
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        check_cond(env, build_omitted_trace(env, &cases[i],
                                            TRACED_REQUIREMENT, &len)
                   && run_text(env, env->build, len) == CP_REQ_OP_LOAD_FAILED
                   && strcmp(env->result.error.category, "invalid_input") == 0
                   ? 1 : 0, cases[i].detail);
    }
    static const TraceOmitCase mixed = {
        8U, "", "missing_resolution_source", "resolution.resolution_source"
    };
    static const TraceOmitCase conflict = {
        7U, ",\"resolved_mode\":\"peak\"", "", ""
    };
    check_cond(env, build_omitted_trace(env, &mixed, "{\"id\":\"T-1\"}", &len)
               && run_text(env, env->build, len) == CP_REQ_OP_LOAD_FAILED
               && strcmp(env->result.error.category, "missing_information")
                    == 0
               && env->result.validation.items[
                      env->result.validation.count - 1U].issue
                    == CP_REQ_ISSUE_MISSING_RESOLUTION_SOURCE ? 1 : 0,
               "requirement and trace omissions are reported together");
    check_cond(env, build_omitted_trace(env, &conflict, TRACED_REQUIREMENT,
                                        &len)
               && run_text(env, env->build, len) == CP_REQ_OP_LOAD_FAILED
               && strcmp(env->result.error.reason, "invalid_resolution") == 0
               ? 1 : 0, "conflicting trace control");
}

static void test_undeclared_case_trace(TestEnv *env)
{
    static const char TRACE[] =
        "{\"requirement_id\":\"R-5V\",\"source_reference\":\"\","
        "\"source_excerpt\":\"\",\"subject\":\"+5V\","
        "\"point\":\"transient\",\"condition_name\":\"input\","
        "\"resolved_mode\":\"peak\",\"resolution_source\":\"engineer:r\"}";
    /* Reuse the two-requirement document and add the traces member. */
    size_t used = strlen(TWO_LIMIT_JSON) - 1U;
    copy_text(env->build, sizeof env->build, TWO_LIMIT_JSON);
    env->build[used] = '\0';
    check_cond(env, append_text(env->build, sizeof env->build, &used,
                                ",\"resolutions\":[")
               && append_text(env->build, sizeof env->build, &used, TRACE)
               && append_text(env->build, sizeof env->build, &used, "]}")
               && run_text(env, env->build, used) == CP_REQ_OP_LOAD_FAILED
               && strcmp(env->result.error.reason, "invalid_resolution") == 0
               ? 1 : 0, "trace for an undeclared case is rejected");
    write_report(env);
    check_contains(env, env->json,
        "\"validation\":[{\"issue\":\"unknown_case\","
        "\"requirement_id\":\"R-5V\",\"index\":0,"
        "\"detail\":\"resolution.point\",\"class\":\"invalid\"}]}",
        "undeclared case trace JSON");
}

static void test_consistent_trace_controls(TestEnv *env)
{
    const TraceParts traces[3] = {
        {"T-1", "", "", "X", "worst_case", "mode", "", "peak"},
        {"T-1", "brief#load", "e", "X", "nominal", "load",
         ",\"min\":1000,\"max\":2000,\"unit\":\"mA\"", "continuous"},
        {"T-1", "brief#load", "e", "X", "transient", "load",
         ",\"min\":3,\"max\":3,\"unit\":\"A\"", "peak"}
    };
    size_t len = 0U;
    check_cond(env, build_traced_document(env, traces, 3U, &len)
               && run_text(env, env->build, len) == CP_REQ_OP_OK
               && env->result.document.resolution_count == 3U
               && env->result.questions.count == 1U
               && env->result.questions.items[0].point
                    == CP_OPERATING_TRANSIENT
               && env->result.evaluations[0].cases[2].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE ? 1 : 0,
               "matching traces load and do not answer an open question");
    check_cond(env, emit_resolution_request(env, env->build, len, "T-1",
                   CP_OPERATING_TRANSIENT, CP_LOAD_MODE_PEAK, "engineer:r")
               == CP_REQ_OP_OK
               && env->result.document.resolution_count == 3U
               && env->result.questions.count == 0U
               && env->result.resolution_applied ? 1 : 0,
               "resolution equal to its stored trace adds no duplicate");
    check_cond(env, emit_resolution_request(env, env->build, len, "T-1",
                   CP_OPERATING_TRANSIENT, CP_LOAD_MODE_CONTINUOUS,
                   "engineer:r") == CP_REQ_OP_RESOLUTION_FAILED
               && strcmp(env->result.error.reason,
                         "conflicting_resolution") == 0
               && result_body_empty(&env->result) ? 1 : 0,
               "resolution mode that contradicts a stored trace is refused");
    check_cond(env, emit_resolution_request(env, env->build, len, "T-1",
                   CP_OPERATING_TRANSIENT, CP_LOAD_MODE_PEAK, "engineer:other")
               == CP_REQ_OP_RESOLUTION_FAILED
               && strcmp(env->result.error.reason,
                         "conflicting_resolution") == 0
               && result_body_empty(&env->result) ? 1 : 0,
               "resolution source that contradicts a stored trace is refused");
}

/* Insert the reported trace into the original document and check it again. */
static void test_resolution_round_trip(TestEnv *env)
{
    static const char TRACE[] =
        ",\"resolutions\":[{\"requirement_id\":\"PWR-01\","
        "\"source_reference\":\"brief#load\","
        "\"source_excerpt\":\"The supply shall deliver 2 A.\","
        "\"subject\":\"+5V\",\"point\":\"transient\","
        "\"condition_name\":\"load\",\"min\":3,\"max\":3,\"unit\":\"A\","
        "\"resolved_mode\":\"peak\",\"resolution_source\":\"engineer:r\"}]}";
    for (size_t i = 0U; i < 2U; ++i) {
        bool applied = (bool)(i == 1U);
        size_t used = 0U;
        check_cond(env, build_two_case_doc(env, true, false, &used)
                   && emit_resolution_request(env, env->build, used, "PWR-01",
                        CP_OPERATING_TRANSIENT, CP_LOAD_MODE_PEAK,
                        "engineer:r") == CP_REQ_OP_OK ? 1 : 0,
                   "round trip source resolution succeeds");
        write_report(env);
        check_contains(env, env->json,
            "{\"requirement_id\":\"PWR-01\",\"subject\":\"+5V\","
            "\"point\":\"transient\",\"condition_name\":\"load\","
            "\"source_reference\":\"brief#load\","
            "\"source_excerpt\":\"The supply shall deliver 2 A.\","
            "\"min\":\"3 A\",\"max\":\"3 A\",\"resolved_mode\":\"peak\","
            "\"resolution_source\":\"engineer:r\"}", "round trip trace");
        check_cond(env, build_two_case_doc(env, true, applied, &used)
                   ? 1 : 0, "round trip document builds");
        used--;
        env->build[used] = '\0';
        check_cond(env, append_text(env->build, sizeof env->build, &used,
                                    TRACE)
                   && run_text(env, env->build, used) == CP_REQ_OP_OK
                   && env->result.document.resolution_count == 1U
                   && env->result.questions.count == (applied ? 0U : 1U)
                   ? 1 : 0, "stored report resolution loads");
    }
}

static void run_diagnostic_tests(TestEnv *env)
{
    test_missing_information_diagnostics(env);
    test_every_omitted_member(env);
    test_wrong_values_stay_invalid(env);
    test_optional_members_stay_optional(env);
    test_combined_omissions(env);
    test_omitted_document_members(env);
    test_invalid_input_diagnostics(env);
    test_diagnostic_capacity(env);
    test_invalid_item_after_capacity(env);
    test_undeclared_case_evidence(env);
    test_resistance_and_capacitance_range(env);
    test_contradictory_traces(env);
    test_omitted_trace_members(env);
    test_wrong_trace_values_stay_invalid(env);
    test_undeclared_case_trace(env);
    test_consistent_trace_controls(env);
    test_resolution_round_trip(env);
}

static void run_all_tests(TestEnv *env)
{
    test_ambiguous_fixture_check(env, env->text, env->amb_len);
    test_resolved_fixture_check(env, env->text2, env->res_len);
    test_completion_rule(env, env->text2, env->res_len);
    test_evidence_states(env, env->text2, env->res_len);
    test_ambiguous_resolution(env, env->text, env->amb_len);
    test_custom_mode_name_control(env);
    test_invalid_arguments(env);
    test_load_failures(env);
    test_escaping_document(env);
    test_utf8_and_control_inputs(env);
    test_capacity_truncation_and_writer(env);
    test_writer_escaping(env);
    test_resolution_failures(env, env->text, env->amb_len,
                             env->text2, env->res_len);
    test_resolution_capacity_failures(env);
    test_evidence_binding_isolation(env);
    test_evidence_binding_serialized(env);
    test_evidence_case_selection(env);
    test_evidence_limits_boundaries(env);
    test_evidence_duplicate_isolation(env);
    test_evidence_unit_errors_json(env);
    test_evidence_permutation_json(env);
    test_evidence_unknown_and_per_requirement_budget(env);
    test_evidence_total_budget(env);
    test_two_ambiguous_questions_control(env);
    test_resolution_preserves_remaining_ambiguity(env);
    test_resolution_nominal_then_transient(env);
    test_resolved_two_case_evidence(env);
    test_resolution_transient_then_nominal(env);
    test_resolution_atomic_failure_remaining(env);
    test_operation_refuses_invalid_validation(env);
    test_validation_diagnostic_boundary(env);
    test_resolution_with_truncated_questions(env);
    test_explicit_mode_only_question(env);
    test_explicit_mode_only_resolution(env);
    test_mixed_ambiguity_failure_before_resolution(env);
    test_mixed_ambiguity_failure_after_partial_resolution(env);
    test_mixed_ambiguity_passing_missing_evidence(env);
    test_ambiguous_case_ignores_evidence(env);
    test_mixed_ambiguity_reversed_case_order(env);
    test_mixed_ambiguity_transient_resolution_order(env);
    test_mixed_ambiguity_two_step_resolution_evidence(env);
    test_mixed_ambiguity_multiple_ids(env);
    test_fully_resolved_controls(env);
    test_mixed_ambiguity_fail_closed(env);
    run_diagnostic_tests(env);
}

int main(int argc, char **argv)
{
    static TestEnv env;
    const char *fixture_dir = "fixtures/requirements";
    if (argc >= 3 && strcmp(argv[1], "--emit-dir") == 0) {
        if (argc >= 4) {
            fixture_dir = argv[3];
        }
        return emit_reports(&env, argv[2], fixture_dir);
    }
    check_cond(&env, load_fixtures(&env, fixture_dir) ? 1 : 0,
               "fixtures read");
    if (env.amb_len > 0U && env.res_len > 0U) {
        run_all_tests(&env);
    }
    if (env.failures != 0) {
        return 1;
    }
    if (puts("PASS requirements operation") == EOF) {
        return 1;
    }
    return 0;
}
