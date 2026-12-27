#include "check.h"
#include "circuit_inspect.h"
#include "circuit_report.h"
#include "command_storage.h"
#include "inspect.h"
#include "mcp_path.h"
#include "mcp_tools.h"
#include "native.h"
#include "part_report.h"
#include "part_resolve.h"
#include "platform/platform.h"
#include "rail.h"
#include "report.h"
#include "text.h"

/* Only one operation runs at a time. The type is in command_storage.h. */
static CpMcpStorage *const storage = &cp_command_storage.mcp.operation; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

/* One call. sink takes the report. other is the second input, or NULL. */
typedef struct {
    const char *root;
    const char *path;
    const char *other;
    CpMcpArguments *arguments;
    CpSink *sink;
    CpMcpView *view;
} Run;

static CpMcpItem *item_add(CpMcpView *view, const char *state) // NOLINT(bugprone-easily-swappable-parameters)
{
    view->outstanding_count++;
    if (view->outstanding_stored >= (size_t)CP_MCP_MAX_OUTSTANDING) {
        return NULL;
    }
    CpMcpItem *item = &view->outstanding[view->outstanding_stored];
    view->outstanding_stored++;
    item->state = state;
    return item;
}

/* Join the parts of a text. NULL ends the list. */
static void join(char *out, size_t cap, const char *const parts[8])
{
    CpText text;
    cp_text_init(&text, out, cap);
    for (size_t i = 0U; i < 8U && parts[i] != NULL; ++i) {
        cp_text_add(&text, parts[i]);
    }
}

static void item_id(CpMcpItem *item, const char *const parts[8])
{
    join(item->id, sizeof item->id, parts);
}

static void item_text(CpMcpItem *item, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpText text;
    cp_text_init(&text, item->reason, sizeof item->reason);
    cp_text_add(&text, reason);
    cp_text_init(&text, item->message, sizeof item->message);
    cp_text_add(&text, message);
}

static void claim_add(CpMcpView *view, const char *id, const char *value, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *message)
{
    if (view->claim_count >= (size_t)CP_MCP_MAX_CLAIMS) {
        return;
    }
    CpMcpClaim *claim = &view->claims[view->claim_count];
    CpText text;
    cp_text_init(&text, claim->value, sizeof claim->value);
    cp_text_add(&text, value);
    join(claim->id, sizeof claim->id, (const char *const[8]){id, NULL});
    claim->message = message;
    view->claim_count++;
}

void cp_mcp_view_fail(CpMcpView *view, const CpError *error)
{
    view->error = *error;
    view->status = error->status;
    view->ok = false;
    view->complete = false;
    view->verdict = "error";
    if (!cp_copy(view->summary, sizeof view->summary, error->message)) {
        view->summary[0] = '\0';
    }
    CpMcpItem *item = item_add(view, "not_checked");
    if (item != NULL) {
        item_id(item, (const char *const[8]){"not_checked:operation", NULL});
        item_text(item, error->reason,
            "The operation gave no complete result. Correct the error and call the tool again.");
    }
}

/* An inspection does not check the design. Say so in each result. */
static void inspection_limits(CpMcpView *view)
{
    CpMcpItem *item = item_add(view, "not_checked");
    if (item != NULL) {
        item_id(item, (const char *const[8]){"not_checked:design", NULL});
        item_text(item, "inspection_only",
            "An inspection reads the input. It does not run an electrical, design rule or requirements check.");
    }
}

/* An empty input is not a completed inspection. */
static void empty_input_item(CpMcpView *view)
{
    CpMcpItem *item = item_add(view, "not_checked");
    if (item != NULL) {
        item_id(item, (const char *const[8]){"not_checked:content", NULL});
        item_text(item, "empty_input",
                  "The input has no part and no net, so nothing was inspected.");
    }
}

static void missing_item(CpMcpView *view, const char *kind, const char *name) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpMcpItem *item = item_add(view, "missing");
    if (item != NULL) {
        item_id(item, (const char *const[8]){"selection:", kind, name, NULL});
        item_text(item, "not_found",
            "The project does not have the selected part or net.");
    }
}

/* Inspections */

static void inspect_view(const CpContext *context, CpMcpView *view)
{
    bool empty = (bool)(context->part_count == 0U && context->net_count == 0U);
    view->ok = true;
    view->complete = (bool)(!empty
        && (context->selection_kind == CP_SELECT_NONE
            || context->selection_found));
    view->verdict = "none";
    cp_report_summary(context, view->summary, sizeof view->summary);
    if (context->selection_kind != CP_SELECT_NONE && !context->selection_found) {
        missing_item(view, context->selection_kind == CP_SELECT_PART
                               ? "part:" : "net:", context->selection_query);
    }
    if (empty) {
        empty_input_item(view);
    }
    inspection_limits(view);
}

static bool run_inspect(const Run *run)
{
    CpContext *context = &storage->inspect;
    CpMcpOperation operation = run->arguments->tool->operation;
    const CpInspectRequest request = {run->path,
        operation == CP_MCP_OP_INSPECT_PART ? run->arguments->name : NULL,
        operation == CP_MCP_OP_INSPECT_NET ? run->arguments->name : NULL,
        run->root};
    cp_context_init(context);
    run->view->status = (CpStatus)cp_inspect_run(context, &request);
    if (run->view->status == CP_STATUS_OK) {
        inspect_view(context, run->view);
    } else {
        cp_mcp_view_fail(run->view, &context->error);
    }
    return cp_report_write_sink(context, run->sink);
}

static bool run_circuit(const Run *run)
{
    CpCircuitInspect *inspect = &storage->circuit;
    CpMcpView *view = run->view;
    const CpCircuitInspectRequest request = {run->path, run->root};
    if (cp_circuit_inspect_file(&request, inspect)) {
        view->ok = true;
        /* The importer refuses a file without a component. */
        view->complete = true;
        view->verdict = "none";
        cp_circuit_report_summary(&inspect->graph, view->summary,
                                  sizeof view->summary);
        inspection_limits(view);
    } else {
        cp_mcp_view_fail(view, &inspect->error);
    }
    return cp_circuit_report_write_sink(inspect, run->sink);
}

/* Requirements */

static void case_item(CpMcpView *view, const CpRequirementResult *result,
                      const CpCaseResult *item)
{
    if (item->state == CP_EVIDENCE_PASS
        || item->state == CP_EVIDENCE_NOT_APPLICABLE) {
        return;
    }
    CpMcpItem *open = item_add(view, cp_evidence_state_name(item->state));
    if (open != NULL) {
        item_id(open, (const char *const[8]){"requirement:",
            result->requirement_id, "/", cp_operating_point_name(item->point),
            NULL});
        item_text(open, cp_evidence_reason_name(item->reason),
            item->state == CP_EVIDENCE_FAIL
            ? "The measurement does not meet the limit."
            : "The operating point has no result.");
    }
}

/* A requirement without operating points gives one item. */
static void empty_requirement_item(CpMcpView *view,
                                   const CpRequirementResult *one)
{
    CpMcpItem *item = item_add(view, cp_evidence_state_name(one->state));
    if (item != NULL) {
        item_id(item, (const char *const[8]){"requirement:",
            one->requirement_id, NULL});
        item_text(item, cp_evidence_reason_name(one->reason),
                  "The requirement has no result.");
    }
}

/* A file without a requirement is not a design that passed. */
static void no_requirement_item(CpMcpView *view)
{
    CpMcpItem *item = item_add(view, "not_checked");
    if (item != NULL) {
        item_id(item, (const char *const[8]){"not_checked:requirements", NULL});
        item_text(item, "no_requirements",
                  "The file has no requirement, so nothing was checked.");
    }
}

static void requirement_items(CpMcpView *view,
                              const CpRequirementsCheckResult *result)
{
    if (result->incomplete == CP_REQ_INCOMPLETE_NO_REQUIREMENTS) {
        no_requirement_item(view);
    }
    view->outstanding_more = result->questions.truncated;
    for (size_t i = 0U; i < result->evaluation_count; ++i) {
        const CpRequirementResult *one = &result->evaluations[i];
        for (size_t k = 0U; k < one->case_count; ++k) {
            case_item(view, one, &one->cases[k]);
        }
        if (one->case_count == 0U && one->state != CP_EVIDENCE_PASS) {
            empty_requirement_item(view, one);
        }
    }
    for (size_t i = 0U; i < result->questions.count; ++i) {
        const CpQuestion *question = &result->questions.items[i];
        CpMcpItem *item = item_add(view, "question");
        if (item != NULL) {
            item_id(item, (const char *const[8]){"question:",
                question->requirement_id, "/",
                cp_operating_point_name(question->point), "/",
                question->condition_name, NULL});
            item_text(item, "ambiguous_load_mode", question->prompt);
        }
    }
}

static void diagnostic_items(CpMcpView *view, const CpRequirementReport *report)
{
    view->outstanding_more = report->truncated;
    for (size_t i = 0U; i < report->count; ++i) {
        const CpRequirementDiagnostic *one = &report->items[i];
        const char *issue = cp_requirement_issue_name(one->issue);
        char index[24] = {0};
        CpText text;
        cp_text_init(&text, index, sizeof index);
        cp_text_uint(&text, (unsigned long long)one->requirement_index);
        CpMcpItem *item = item_add(view,
            cp_requirement_issue_is_missing(one->issue) ? "missing" : "invalid");
        if (item != NULL) {
            item_id(item, (const char *const[8]){"validation:", issue, ":",
                one->requirement_id[0] != '\0' ? one->requirement_id : index,
                ":", one->detail, NULL});
            item_text(item, issue, one->detail);
        }
    }
}

static void requirements_view(const CpRequirementsCheckResult *result,
                              CpMcpView *view)
{
    view->ok = result->passed;
    view->complete = result->complete;
    if (result->counts.fail > 0U) {
        view->verdict = "fail";
    } else {
        view->verdict = view->complete ? "pass" : "incomplete";
    }
    if (!cp_copy(view->summary, sizeof view->summary, result->summary)) {
        view->summary[0] = '\0';
    }
    requirement_items(view, result);
}

/* The file can state who answered a question. A result can rest on it. The
 * claims have room for each stored answer. */
static void recorded_claims(CpMcpView *view,
                            const CpRequirementsDocument *document)
{
    for (size_t i = 0U; i < document->resolution_count; ++i) {
        const CpResolutionTrace *trace = &document->resolutions[i];
        char id[CP_MCP_CLAIM_ID_CAP] = {0};
        join(id, sizeof id, (const char *const[8]){"recorded_resolution:",
            trace->requirement_id, "/", cp_operating_point_name(trace->point),
            NULL});
        claim_add(view, id, trace->resolution_source,
            "This source of a load mode is a statement. Copperline did not verify it, and it is not an approval.");
    }
}

static bool run_requirements(const Run *run)
{
    CpRequirementsWork *work = &storage->requirements;
    CpRequirementsCheckRequest *request = &run->arguments->requirements;
    const CpRequirementsFile file = {run->root, run->path};
    /* A copy of the arguments has another address. */
    request->evidence = request->evidence_count > 0U
        ? run->arguments->evidence : NULL;
    cp_requirements_check_init(&work->result);
    run->view->status = cp_requirements_check_file(&file, request, work);
    bool checked = (bool)(work->result.status == CP_REQ_OP_OK);
    if (checked) {
        requirements_view(&work->result, run->view);
    } else {
        CpError error;
        cp_error_set(&error, run->view->status, work->result.error.category,
            work->result.error.reason, work->result.error.message, NULL);
        cp_mcp_view_fail(run->view, &error);
        diagnostic_items(run->view, &work->result.validation);
    }
    if (request->evidence_count > 0U) {
        claim_add(run->view, "measurements", "caller",
            "The caller supplied the measured values. Copperline did not verify their origin.");
    }
    if (request->apply_resolution) {
        claim_add(run->view, "resolution_source", request->resolution_source,
            "The caller supplied the source of the resolution. It is not an approval.");
    }
    if (checked) {
        recorded_claims(run->view, &work->result.document);
    }
    size_t length = 0U;
    if (!cp_requirements_check_write_json(&work->result, work->json,
                                          sizeof work->json, &length)) {
        return false;
    }
    cp_sink_bytes(run->sink, work->json, length);
    cp_sink_char(run->sink, '\n');
    return true;
}

/* Part evidence */

static void note_items(CpMcpView *view, const CpPartNotes *notes,
                       const char *prefix) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = 0U; i < notes->stored; ++i) {
        const CpPartNote *note = &notes->items[i];
        CpMcpItem *item = item_add(view, "blocked");
        if (item != NULL) {
            item_id(item, (const char *const[8]){prefix, note->code, ":",
                                                 note->subject, NULL});
            item_text(item, note->code, note->message);
        }
    }
    view->outstanding_count += notes->count - notes->stored;
}

static void issue_items(CpMcpView *view, const CpPartIssues *issues)
{
    for (size_t i = 0U; i < issues->stored; ++i) {
        const CpPartIssue *issue = &issues->items[i];
        bool missing = (bool)(issue->kind == CP_PART_ISSUE_MISSING);
        CpMcpItem *item = item_add(view, missing ? "missing" : "conflict");
        if (item != NULL) {
            item_id(item, (const char *const[8]){
                missing ? "missing:" : "conflict:", issue->code, ":",
                issue->path, NULL});
            item_text(item, issue->code, issue->message);
        }
    }
    view->outstanding_count += issues->count - issues->stored;
    view->outstanding_more = issues->truncated;
}

static const char *part_verdict(CpPartOutcome outcome)
{
    switch (outcome) {
    case CP_OUTCOME_VERIFIED_MATCH: return "pass";
    case CP_OUTCOME_CONFIRMED_MISS: return "fail";
    case CP_OUTCOME_UNRESOLVED:
    case CP_OUTCOME_UNAVAILABLE: return "incomplete";
    case CP_OUTCOME_NONE:
    default: return "error";
    }
}

static void part_claims(const CpPartCheck *check, CpMcpView *view)
{
    if (check->record.hash[0] != '\0') {
        claim_add(view, "part_record", check->record.source_title,
            "The record states these facts. Copperline did not read the source document.");
    }
    if (check->record.rejection.stated) {
        claim_add(view, "reviewed_rejection", check->record.rejection.reviewer,
            "The record states this reviewer. Copperline did not verify the person, and the statement is not an approval.");
    }
    if (check->review.binding.digest[0] != '\0') {
        claim_add(view, "reviewed_binding", check->review.binding.digest,
            "The caller supplied this earlier binding. Copperline did not verify that a person reviewed it. The digest is not a signature.");
    }
}

/* What the check did not examine, also for a match. */
static void limit_items(CpMcpView *view, const CpPartCheck *check)
{
    CpPartLimit limits[CP_PART_MAX_LIMITS];
    size_t count = cp_part_report_limits(check, limits);
    for (size_t i = 0U; i < count; ++i) {
        CpMcpItem *item = item_add(view, "not_checked");
        if (item != NULL) {
            item_id(item, (const char *const[8]){"not_checked:",
                                                 limits[i].code, NULL});
            item_text(item, limits[i].code, limits[i].message);
        }
    }
}

/* The blockers name only some of the open symbols. This item has the number of
 * all of them. */
static void open_symbols_item(CpMcpView *view, const CpPartCheck *check)
{
    view->has_open = (bool)(check->search.status != CP_SEARCH_NOT_RUN);
    view->open_symbols = check->search.open.count;
    if (check->outcome != CP_OUTCOME_UNRESOLVED || view->open_symbols == 0U) {
        return;
    }
    CpMcpItem *item = item_add(view, "blocked");
    if (item == NULL) {
        return;
    }
    char number[24] = {0};
    CpText text;
    cp_text_init(&text, number, sizeof number);
    cp_text_uint(&text, (unsigned long long)view->open_symbols);
    item_id(item, (const char *const[8]){"open_symbols:",
                                         check->record.orderable_id, NULL});
    item_text(item, "open_symbols", "");
    join(item->message, sizeof item->message, (const char *const[8]){
        check->search.status == CP_SEARCH_COMPLETE ? "No proof rules out "
            : "The search is not complete. In its result, no proof rules out ",
        number,
        view->open_symbols > (size_t)CP_PART_MAX_OPEN
            ? " stock symbols. A list has at most 32768 of them."
            : " stock symbols. The argument open_symbols lists them.", NULL});
}

static bool run_part(const Run *run)
{
    CpPartCheck *check = &storage->part.check;
    CpMcpView *view = run->view;
    const CpPartRequest request = {run->path, run->other,
                                   run->arguments->flag, run->root};
    view->status = cp_part_check_run(&request, &storage->part.work, check);
    if (check->error.status != CP_STATUS_OK) {
        cp_mcp_view_fail(view, &check->error);
    } else {
        view->ok = (bool)(view->status == CP_STATUS_OK);
        view->complete = check->complete;
        if (!cp_copy(view->summary, sizeof view->summary,
                     cp_part_report_summary(check))) {
            view->summary[0] = '\0';
        }
    }
    view->verdict = part_verdict(check->outcome);
    if (check->has_binding) {
        join(view->miss_basis, sizeof view->miss_basis,
             (const char *const[8]){check->binding.miss_basis, NULL});
    }
    issue_items(view, &check->issues);
    open_symbols_item(view, check);
    note_items(view, &check->blockers, "blocker:");
    note_items(view, &check->search.problems, "library:");
    limit_items(view, check);
    part_claims(check, view);
    return cp_part_report_write_sink(check, run->sink);
}

/* Rails */

static void rail_items(CpMcpView *view, const CpRailCheck *check)
{
    for (size_t i = 0U; i < check->result_count; ++i) {
        const CpRailResult *result = &check->results[i];
        if (result->state == CP_EVIDENCE_PASS
            || result->state == CP_EVIDENCE_NOT_APPLICABLE) {
            continue;
        }
        CpMcpItem *item = item_add(view, cp_evidence_state_name(result->state));
        if (item == NULL) {
            continue;
        }
        bool blocked = (bool)(result->trace.blocker_count > 0U);
        item_id(item, (const char *const[8]){result->id, NULL});
        item_text(item, cp_rail_code_name(result->reason), "");
        join(item->message, sizeof item->message, (const char *const[8]){
            cp_rail_code_message(result->reason),
            blocked ? " First input: " : NULL,
            result->trace.blockers[0].subject, NULL});
    }
    size_t count = 0U;
    const CpRailLimit *limits = cp_rail_report_limits(&count);
    for (size_t i = 0U; i < count; ++i) {
        CpMcpItem *item = item_add(view, "not_checked");
        if (item != NULL) {
            item_id(item, (const char *const[8]){"not_checked:",
                                                 limits[i].code, NULL});
            item_text(item, limits[i].code, limits[i].message);
        }
    }
}

static bool reviewer_known(const CpMcpView *view, const char *reviewer)
{
    for (size_t i = 0U; i < view->claim_count; ++i) {
        if (cp_text_is(view->claims[i].value, reviewer)) {
            return true;
        }
    }
    return false;
}

/* One claim for each reviewer. The last claim says that there are more. */
static void rail_claims(CpMcpView *view, const CpRailModel *model)
{
    for (size_t i = 0U; i < model->count; ++i) {
        const char *reviewer = model->items[i].reviewer;
        if (reviewer[0] == '\0' || reviewer_known(view, reviewer)) {
            continue;
        }
        if (view->claim_count + 1U >= (size_t)CP_MCP_MAX_CLAIMS) {
            claim_add(view, "rail_review:more", "declarations",
                "The model names more reviewers. The report lists them with the declarations.");
            return;
        }
        char id[CP_MCP_CLAIM_ID_CAP] = {0};
        CpText text;
        cp_text_init(&text, id, sizeof id);
        cp_text_add(&text, "rail_review:");
        cp_text_uint(&text, (unsigned long long)view->claim_count + 1ULL);
        claim_add(view, id, reviewer,
            "The model states this reviewer. Copperline did not verify the person, and the statement is not an approval.");
    }
}

static const char *rail_verdict(const CpRailCheck *check)
{
    if (check->counts.fail > 0U) {
        return "fail";
    }
    return check->complete ? "pass" : "incomplete";
}

static bool run_rails(const Run *run)
{
    CpRailRun *rail = &storage->rail;
    CpMcpView *view = run->view;
    view->status = cp_rail_check_run(run->path, run->root, rail);
    if (rail->error.error.status != CP_STATUS_OK) {
        cp_mcp_view_fail(view, &rail->error.error);
        return cp_rail_report_write_sink(rail, run->sink);
    }
    view->ok = rail->check.ok;
    view->complete = rail->check.complete;
    view->verdict = rail_verdict(&rail->check);
    if (!cp_copy(view->summary, sizeof view->summary,
                 cp_rail_summary(&rail->check))) {
        view->summary[0] = '\0';
    }
    rail_items(view, &rail->check);
    rail_claims(view, &rail->facts.model);
    return cp_rail_report_write_sink(rail, run->sink);
}

/* Schematic */

/* The notes do not need an answer, so they are only in the report. */
static void difference_items(CpMcpView *view, const CpComparison *from,
                             const char *prefix)
{
    size_t stored = 0U;
    for (size_t i = 0U; i < from->stored; ++i) {
        const CpDifference *one = &from->items[i];
        if (one->level == CP_LEVEL_NOTE) {
            continue;
        }
        stored++;
        CpMcpItem *item = item_add(view, "fail");
        if (item != NULL) {
            item_id(item, (const char *const[8]){prefix,
                cp_diff_name(one->kind), ":", one->subject, ":", one->path,
                NULL});
            item_text(item, cp_diff_name(one->kind), "");
            join(item->message, sizeof item->message, (const char *const[8]){
                "Before: ", one->expected, " After: ", one->actual, NULL});
        }
    }
    view->outstanding_count += from->blocking + from->review - stored;
}

static void schematic_view(const CpCheck *check, CpMcpView *view)
{
    view->ok = (bool)(view->status == CP_STATUS_OK);
    view->complete = check->complete;
    view->verdict = view->ok ? "pass" : "fail";
    if (!cp_copy(view->summary, sizeof view->summary, check->summary)) {
        view->summary[0] = '\0';
    }
    difference_items(view, &check->comparison, "difference:");
    difference_items(view, &check->resave, "resave:");
    for (size_t i = 0U; i < cp_check_limit_count(); ++i) {
        const CpCheckLimit *limit = cp_check_limit_at(i);
        CpMcpItem *item = item_add(view, "not_checked");
        if (item != NULL) {
            item_id(item, (const char *const[8]){"not_checked:", limit->code,
                                                 NULL});
            item_text(item, limit->code, limit->message);
        }
    }
    claim_add(view, "expectation", check->expectation.digest,
        "The caller supplied this expectation. Copperline did not verify that a person reviewed it. The digest is not a signature.");
}

static bool run_schematic(const Run *run)
{
    CpCheck *check = &storage->schematic.check;
    const CpCheckRequest request = {CP_CHECK_DESIGN, run->path, NULL,
                                    run->other, run->root, false};
    run->view->status = cp_check_run(&request, &storage->schematic.context,
                                     check);
    if (check->error.status == CP_STATUS_OK) {
        schematic_view(check, run->view);
    } else {
        cp_mcp_view_fail(run->view, &check->error);
    }
    return cp_check_report_write(check, run->sink);
}

/* The report lists each external check as not checked, so the call also does. */
static void native_items(CpMcpView *view, CpNativeKind kind)
{
    for (size_t i = 0U; i < cp_native_open_count(kind); ++i) {
        const CpNativeNote *open = cp_native_open_at(kind, i);
        CpMcpItem *item = item_add(view, "not_checked");
        if (item != NULL) {
            item_id(item, (const char *const[8]){"not_checked:", open->code,
                                                 NULL});
            item_text(item, open->code, open->message);
        }
    }
}

static bool run_native(const Run *run)
{
    const CpMcpArguments *a = run->arguments;
    const CpMcpOperation operation = a->tool->operation;
    CpNative *n = cp_native();
    CpMcpView *view = run->view;
    CpNativeRequest request;
    cp_zero_bytes(&request, sizeof request);
    request.kind = operation == CP_MCP_OP_PREVIEW_VALUE ? CP_NATIVE_VALUE
        : operation == CP_MCP_OP_PREVIEW_BLOCK ? CP_NATIVE_BLOCK
                                               : CP_NATIVE_LOOKUP;
    request.session.project = run->path;
    request.session.allowed_root = run->root;
    request.session.revision = a->revision[0] == '\0' ? NULL : a->revision;
    request.session.full = a->flag;
    request.name = a->name;
    request.sheet = a->sheet;
    request.reference = a->name;
    request.value = a->value;
    view->status = cp_native_run(n, &request);
    view->work = n->session->work;
    view->has_work = true;
    if (view->status == CP_STATUS_OK) {
        view->ok = true;
        view->complete = (bool)(n->net_count > 0U);
        view->verdict = "none";
        if (request.kind == CP_NATIVE_LOOKUP && n->net_count == 0U) {
            missing_item(view, "net:", a->name);
        }
        join(view->summary, sizeof view->summary, (const char *const[8]){
            operation == CP_MCP_OP_LOOKUP_NET
                ? "Copperline read the net from the project files."
                : "The preview passed the native checks and wrote no file.",
            " KiCad did not check the result.", NULL});
        inspection_limits(view);
        native_items(view, request.kind);
    } else {
        cp_mcp_view_fail(view, &n->error.error);
    }
    return cp_native_report_write(n, run->sink);
}

/* The report must be one JSON value without a line end. A project file can
 * have text that is not valid UTF-8, and the message must not repeat it. */
static bool report_valid(const char *data, size_t length)
{
    CpJsonScanner scanner;
    if (cp_json_scan_init(&scanner, data, length, NULL) != CP_JSON_SCAN_OK) {
        return false;
    }
    CpJsonScanStatus status = CP_JSON_SCAN_OK;
    for (size_t i = 0U; i <= (size_t)CP_JSON_SCAN_TOKEN_CAP
                        && status == CP_JSON_SCAN_OK; ++i) {
        CpJsonToken token;
        char none[1] = {0};
        status = cp_json_scan_next(&scanner, &token, none, sizeof none);
    }
    for (size_t i = 0U; i < length; ++i) {
        if (data[i] == '\n' || data[i] == '\r') {
            return false;
        }
    }
    return (bool)(status == CP_JSON_SCAN_DONE);
}

/* The next step after a report that did not fit. */
static const char *report_recovery(const CpMcpArguments *arguments,
                                   size_t length)
{
    if (arguments->tool->operation == CP_MCP_OP_CHECK_PART && arguments->flag) {
        return "Call the tool without open_symbols. The command copperline check part --open-symbols writes the list, with at most 32768 symbols.";
    }
    if (length > (size_t)CP_MCP_REPORT_MAX) {
        return "The report is larger than the server can send. Use the copperline command for the same input.";
    }
    if (arguments->tool->operation == CP_MCP_OP_INSPECT_PROJECT) {
        return "Select one part or net, or start the server with a larger --report-limit-bytes value.";
    }
    return "Start the server with a larger --report-limit-bytes value.";
}

/* Attach the report, or say why the result omits it. An omission does not
 * change the result of the operation. */
static void attach_report(const Run *run, const CpMcpReport *report,
                          bool written)
{
    CpMcpView *view = run->view;
    size_t length = run->sink->len;
    if (length > 0U) {
        length--;
    }
    view->report_bytes = length;
    if (written && length > report->limit) {
        cp_error_set(&view->omission, CP_STATUS_SCOPE, "limit_exceeded",
            "report_limit",
            "The report is larger than the report limit of the server, so this result omits it.",
            report_recovery(run->arguments, length));
        return;
    }
    if (written && report_valid(report->data, length)) {
        view->has_report = true;
        return;
    }
    cp_error_set(&view->omission, CP_STATUS_INTERNAL, "internal",
        "invalid_report",
        "The operation gave a report that is not valid JSON or UTF-8, so this result omits it.",
        "Check the input files for text that is not UTF-8.");
    /* Without a report the command also fails. A failure that the operation
     * already gave stays. */
    if (!written && view->error.status == CP_STATUS_OK) {
        const CpError error = view->omission;
        cp_mcp_view_fail(view, &error);
    }
}

void cp_mcp_tool_run(const char *root, CpMcpArguments *arguments,
                     const CpMcpReport *report, CpMcpView *view)
{
    char path[CP_PATH_CAP] = {0};
    char other[CP_PATH_CAP] = {0};
    CpError error;
    CpSink sink;
    bool second = (bool)(arguments->other_path[0] != '\0');
    CpMcpOperation operation = arguments->tool->operation;
    view->kind = cp_mcp_tool_kind(arguments->tool);
    view->report_limit = report->limit;
    if (!cp_mcp_path_resolve(root, arguments->path, path, &error)
        || (second && !cp_mcp_path_resolve(root, arguments->other_path, other,
                                           &error))) {
        cp_mcp_view_fail(view, &error);
        return;
    }
    cp_sink_buffer(&sink, report->data, report->limit);
    const Run run = {root, path, second ? other : NULL, arguments, &sink, view};
    bool written = false;
    switch (operation) {
    case CP_MCP_OP_INSPECT_CIRCUIT_JSON:
        written = run_circuit(&run);
        break;
    case CP_MCP_OP_CHECK_REQUIREMENTS:
        written = run_requirements(&run);
        break;
    case CP_MCP_OP_CHECK_PART:
        written = run_part(&run);
        break;
    case CP_MCP_OP_CHECK_RAILS:
        written = run_rails(&run);
        break;
    case CP_MCP_OP_CHECK_SCHEMATIC:
        written = run_schematic(&run);
        break;
    case CP_MCP_OP_LOOKUP_NET:
    case CP_MCP_OP_PREVIEW_VALUE:
    case CP_MCP_OP_PREVIEW_BLOCK:
        written = run_native(&run);
        break;
    case CP_MCP_OP_INSPECT_PROJECT:
    case CP_MCP_OP_INSPECT_PART:
    case CP_MCP_OP_INSPECT_NET:
    default:
        written = run_inspect(&run);
        break;
    }
    attach_report(&run, report, written);
}
