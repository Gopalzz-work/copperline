#include "part_import.h"
#include "inspect.h"
#include "json_write.h"
#include "part_import_report.h"
#include "platform/platform.h"
#include "text.h"

/* The steps of one import. No step uses the network, the clock or a
 * credential. */

static bool fail_input(CpPartImport *import, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *path, const char *message)
{
    cp_error_set(&import->error, CP_STATUS_INPUT, "invalid_input", reason,
        message,
        "Correct the input and run the import again. See docs/datasheets-md.md.");
    CpText text;
    cp_text_init(&text, import->error_path, sizeof import->error_path);
    cp_text_add(&text, path);
    return false;
}

static bool fail_internal(CpPartImport *import, const char *reason,
                          const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_error_set(&import->error, CP_STATUS_INTERNAL, "internal", reason,
        message, "Report this problem. No draft record was kept.");
    return false;
}

/* The text of the file is not in the message, because it can be a secret. */
static bool no_credential(CpPartImport *import, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *data, size_t len)
{
    return cp_import_has_credential(data, len)
        ? fail_input(import, "credential_present", name,
              "The file contains a text that looks like a credential. Remove it, and revoke the credential if other people or tools could read the file.")
        : true;
}

typedef struct {
    const char *path;
    const char *name;
    char *out;
    size_t cap;
} Input;

/* missing is not NULL when the caller accepts an absent file. */
static bool read_input(CpPartImport *import, const Input *input,
                       size_t *length, bool *missing)
{
    *length = 0U;
    CpReadStatus status = cp_project_read_bounded(NULL, input->path, input->out,
                                                  input->cap, length);
    if (status == CP_READ_MISSING && missing != NULL) {
        *missing = true;
        return true;
    }
    if (status == CP_READ_MISSING) {
        return fail_input(import, "missing_file", input->name,
                          "The file does not exist.");
    }
    if (status == CP_READ_LIMIT) {
        return fail_input(import, "limit_exceeded", input->name,
                          "The file has more bytes than its documented limit.");
    }
    if (status != CP_READ_OK) {
        return fail_input(import, "unreadable_file", input->name,
                          "The file cannot be read.");
    }
    return no_credential(import, input->name, input->out, *length);
}

typedef struct {
    const char *name;
    const char *message;
} LimitText;

/* Refuse a response. A limit is named in the message. */
static bool refuse_response(CpPartImport *import, const char *reason)
{
    static const LimitText limits[] = {
        {"limit_response_depth", "The response has more than 32 levels of objects and arrays."},
        {"limit_response_values", "The response has more than 262144 JSON tokens."},
        {"limit_read_bytes", "The members that the import reads from the response have more than 256 KiB."},
        {"limit_pins", "A pin table or a pinout of the response has more than 512 pins."},
        {"limit_ratings", "A group of ratings has more than 64 different rows with a value."}};
    for (size_t i = 0U; i < sizeof limits / sizeof limits[0]; ++i) {
        if (cp_text_is(reason, limits[i].name)) {
            return fail_input(import, "limit_exceeded", "response",
                              limits[i].message);
        }
    }
    return fail_input(import, reason, "response",
                      "The response is not one saved component of datasheets.md.");
}

/* Name the limit that stopped the JSON tree. */
static const char *tree_limit(const CpJsonTree *tree)
{
    if (tree->error_node >= 0) {
        return "A JSON object of the file has more than 64 members.";
    }
    return tree->node_count >= (size_t)CP_JSON_TREE_MAX_NODES
        ? "The file has more than 20480 JSON values."
        : "The file has more than 16 levels of objects and arrays.";
}

/* An escaped credential is visible only in the decoded texts. */
static bool parse_tree(CpPartImport *import, CpJsonTree *tree,
                       const char *name, const char *text, size_t len) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpJsonTreeStatus status = cp_json_tree_parse(tree, text, len);
    if (status == CP_JSON_TREE_OK) {
        return no_credential(import, name, tree->text, tree->text_used);
    }
    if (status == CP_JSON_TREE_LIMIT) {
        return fail_input(import, "limit_exceeded", name, tree_limit(tree));
    }
    return status == CP_JSON_TREE_DUPLICATE_KEY
        ? fail_input(import, "duplicate_field", name,
                     "A JSON object of the file has a member two times.")
        : fail_input(import, "invalid_json", name, "The file is not JSON.");
}

static bool hash_input(char out[32], const char *data, size_t len)
{
    uint64_t hash = 14695981039346656037ULL;
    cp_hash_fnv1a_update(&hash, (const unsigned char *)data, len);
    return cp_hash_format(out, hash);
}

static void unavailable(CpPartImport *import, const char *reason)
{
    CpText text;
    import->outcome = CP_IMPORT_UNAVAILABLE;
    cp_text_init(&text, import->reason, sizeof import->reason);
    cp_text_add(&text, reason);
}

/* Freshness */

static bool check_age(const CpImportRequest *request, CpPartImport *import)
{
    int64_t today = 0;
    int64_t retrieved = 0;
    if (!cp_import_date(request->as_of, &today)
        || !cp_copy(import->as_of, sizeof import->as_of, request->as_of)
        || !cp_import_date(import->statement.retrieved, &retrieved)) {
        return fail_input(import, "invalid_value", "as_of",
                          "A date must be a real date in the form YYYY-MM-DD.");
    }
    import->max_age_days = request->max_age_days;
    import->age_days = today - retrieved;
    import->has_age = true;
    if (import->age_days < 0) {
        cp_import_note(&import->findings, CP_IMPORT_FINDING_CONFLICT,
            "future_retrieval", "retrieved",
            "The retrieval date is later than the date of this import.");
    } else if (import->age_days > (int64_t)import->max_age_days) {
        cp_import_note(&import->findings, CP_IMPORT_FINDING_MISSING,
            "expired_evidence", "retrieved",
            "The response is older than the maximum age. Retrieve it again.");
    }
    return true;
}

/* Response */

typedef struct {
    const char *code;
    const char *reason;
} ErrorCode;

/* The codes are those of the public documentation of the service. */
static const char *error_reason(const char *code)
{
    static const ErrorCode codes[] = {
        {"AUTHENTICATION_REQUIRED", "authorization_denied"},
        {"INVALID_TOKEN", "authorization_denied"},
        {"TOKEN_REVOKED", "authorization_denied"},
        {"TOKEN_EXPIRED", "authorization_denied"},
        {"TOKEN_UNBOUND", "authorization_denied"},
        {"TOKEN_INVALID", "authorization_denied"},
        {"USER_INACTIVE", "authorization_denied"},
        {"API_KEY_NOT_ALLOWED", "authorization_denied"},
        {"API_KEY_PERMISSION_REQUIRED", "authorization_denied"},
        {"API_KEY_ROLE_INSUFFICIENT", "authorization_denied"},
        {"API_KEY_WORKSPACE_MISMATCH", "authorization_denied"},
        {"NOT_A_MEMBER", "authorization_denied"},
        {"WORKSPACE_DELETED", "authorization_denied"},
        {"FORBIDDEN", "authorization_denied"},
        {"NOT_FOUND", "not_found"},
        {"NOT_LISTED", "not_found"},
        {"NO_RESULTS", "not_found"},
        {"RATE_LIMITED", "rate_limited"}};
    for (size_t i = 0U; i < sizeof codes / sizeof codes[0]; ++i) {
        if (cp_text_is(code, codes[i].code)) {
            return codes[i].reason;
        }
    }
    return "unavailable";
}

static bool absent_or_null(const CpJsonTree *tree, int node)
{
    const CpJsonNode *found = cp_json_tree_node(tree, node);
    return (bool)(found == NULL || found->kind == CP_JSON_TOKEN_NULL);
}

/* A saved error is a gap, also when the request states the outcome ok. */
static void check_payload(CpPartImport *import, const CpJsonTree *tree)
{
    int error = cp_json_tree_member(tree, 0, "error");
    if (!absent_or_null(tree, error)) {
        char code[CP_PART_NAME_CAP];
        bool known = cp_import_text(tree, error, code, sizeof code);
        unavailable(import, known ? error_reason(code) : "unavailable");
        return;
    }
    if (!absent_or_null(tree, cp_json_tree_member(tree, 0, "metadata"))
        && absent_or_null(tree, cp_json_tree_member(tree, 0, "param_data"))) {
        unavailable(import, "not_extracted");
    }
}

static bool load_response(const CpImportRequest *request, CpImportWork *work,
                          CpPartImport *import)
{
    if (!cp_text_is(import->statement.outcome, "ok")) {
        unavailable(import, import->statement.outcome);
        return true;
    }
    const Input input = {request->response_path, "response", work->response,
                         CP_IMPORT_MAX_BYTES};
    bool missing = (bool)(request->response_path == NULL);
    if (!missing
        && !read_input(import, &input, &work->response_length, &missing)) {
        return false;
    }
    if (missing) {
        unavailable(import, "cache_miss");
        return true;
    }
    const char *reason = cp_import_filter(work->response,
        work->response_length, import->statement.part_number, work->kept, sizeof work->kept,
        &work->kept_length);
    if (reason != NULL) {
        return refuse_response(import, reason);
    }
    if (!parse_tree(import, &work->tree, "response", work->kept,
                    work->kept_length)
        || !hash_input(import->response_hash, work->response,
                       work->response_length)) {
        return false;
    }
    check_payload(import, &work->tree);
    return true;
}

static bool load_markdown(const CpImportRequest *request, CpImportWork *work,
                          CpPartImport *import)
{
    bool missing = (bool)(request->markdown_path == NULL);
    const Input input = {request->markdown_path, "markdown", work->markdown,
                         CP_IMPORT_MAX_BYTES};
    work->index.count = 0U;
    work->markdown_length = 0U;
    if (!missing
        && !read_input(import, &input, &work->markdown_length, &missing)) {
        return false;
    }
    if (missing) {
        cp_import_note(&import->findings, CP_IMPORT_FINDING_MISSING,
            "markdown_missing", "markdown",
            "Without the data sheet text, no value has a page.");
        return true;
    }
    if (!cp_import_index(work->markdown, work->markdown_length, &work->index)) {
        return fail_input(import, "limit_exceeded", "markdown",
                          "The data sheet text has too many anchors.");
    }
    return hash_input(import->markdown_hash, work->markdown,
                      work->markdown_length);
}

/* Reviewed record */

static bool load_reviewed(const CpImportRequest *request, CpImportWork *work,
                          CpPartImport *import)
{
    if (request->reviewed_path == NULL) {
        return true;
    }
    /* The response is converted, so its storage is free. */
    const Input input = {request->reviewed_path, "reviewed", work->response,
                         CP_PART_MAX_BYTES};
    size_t length = 0U;
    CpPartLoadError error;
    if (!read_input(import, &input, &length, NULL)) {
        return false;
    }
    if (cp_part_record_load(work->response, length, &work->tree, &work->record,
                            &work->record_issues, &error)
        != CP_PART_LOAD_OK) {
        return fail_input(import, error.reason, "reviewed",
                          "The reviewed record is not a valid part record.");
    }
    if (work->record_issues.count > 0U) {
        import->comparison.status = CP_COMPARE_PARTIAL;
        cp_import_note(&import->findings, CP_IMPORT_FINDING_MISSING,
            "reviewed_record_incomplete", "reviewed",
            "The reviewed record has missing or conflicting statements, so it was not compared.");
        return true;
    }
    cp_import_compare(&import->statement, &import->part, &work->record,
                      &import->comparison, &import->findings);
    /* A response that is in conflict with itself agrees with no record. */
    if (import->comparison.status == CP_COMPARE_AGREES
        && import->findings.conflicts + import->issues.conflicts > 0U) {
        import->comparison.status = CP_COMPARE_PARTIAL;
    }
    return true;
}

/* Draft */

static bool load_draft(CpImportWork *work, CpPartImport *import)
{
    CpSink sink;
    CpPartLoadError error;
    cp_sink_buffer(&sink, work->draft, sizeof work->draft);
    if (!cp_part_import_draft_write(import, &sink)) {
        return fail_internal(import, "draft_failed",
                             "The draft record could not be created.");
    }
    if (cp_sink_overflowed(&sink)) {
        return fail_input(import, "limit_exceeded", "response",
                          "The draft is larger than a part record can be.");
    }
    import->draft_length = sink.len;
    if (cp_part_record_load(work->draft, sink.len, &work->tree, &work->record,
                            &import->issues, &error) != CP_PART_LOAD_OK) {
        import->draft_length = 0U;
        return fail_internal(import, "draft_invalid",
                             "The draft is not a valid part record.");
    }
    /* A draft always has many omissions. They fill the list of the loader, so
     * the conflicts get their own list. */
    size_t omissions = import->issues.missing;
    cp_zero_bytes(&import->issues, sizeof import->issues);
    cp_part_record_check(&work->record, &import->issues);
    import->issues.missing = omissions;
    return no_credential(import, "response", work->draft, sink.len);
}

static void decide(const CpImportRequest *request, CpPartImport *import)
{
    const char *reason = import->findings.missing > 0U ? "missing_evidence"
                                                       : "review_required";
    import->outcome = CP_IMPORT_UNRESOLVED;
    if (import->findings.conflicts + import->issues.conflicts > 0U) {
        reason = "conflicting_evidence";
    } else if (import->age_days > (int64_t)import->max_age_days) {
        reason = "expired_evidence";
    } else if (request->reviewed_path != NULL
               && import->comparison.status != CP_COMPARE_AGREES) {
        reason = "missing_evidence";
    } else {
        import->outcome = CP_IMPORT_DRAFT;
    }
    CpText text;
    cp_text_init(&text, import->reason, sizeof import->reason);
    cp_text_add(&text, reason);
}

void cp_import_output_error(CpPartImport *import, bool removed)
{
    if (import == NULL) {
        return;
    }
    cp_error_set(&import->error, CP_STATUS_INTERNAL, "internal",
        "output_failed",
        removed
            ? "The output could not be written. The partial file was removed."
            : "The output could not be written, and the partial file stays at the output path.",
        removed
            ? "Examine the disk and run the import again. No draft record was kept."
            : "Delete the file at the output path. It is not a draft. Then run the import again.");
}

/* The platform creates only a new file. An existing record stays untouched. */
static bool write_output(const char *path, const CpImportWork *work,
                         CpPartImport *import)
{
    CpPlatformFile file;
    if (cp_platform_file_create(&file, NULL, path) != CP_FILE_OK) {
        return fail_input(import, "output_not_created", "output",
                          "The output file cannot be created. Use a new name in an existing directory.");
    }
    bool ok = (bool)(cp_platform_file_write(&file, work->draft,
                                            import->draft_length)
                     == CP_FILE_OK);
    ok = (bool)(cp_platform_file_close(&file) && ok);
    if (!ok) {
        cp_import_output_error(import, cp_platform_unlink(path));
        return false;
    }
    import->written = true;
    return true;
}

static bool load_statement(const CpImportRequest *request, CpImportWork *work,
                           CpPartImport *import)
{
    const Input input = {request->request_path, "request", work->response,
                         CP_IMPORT_MAX_REQUEST_BYTES};
    CpPartLoadError error;
    size_t length = 0U;
    if (request->output_path != NULL
        && cp_platform_entry_kind(request->output_path) != CP_ENTRY_NONE) {
        return fail_input(import, "output_exists", "output",
                          "The output path exists or cannot be examined. The import writes only a new file.");
    }
    if (!read_input(import, &input, &length, NULL)
        || !parse_tree(import, &work->tree, "request", work->response,
                       length)) {
        return false;
    }
    if (!cp_import_statement_read(&work->tree, &import->statement, &error)) {
        cp_zero_bytes(&import->statement, sizeof import->statement);
        return fail_input(import, error.reason, error.path,
                          "The import request is not valid.");
    }
    return check_age(request, import);
}

/* The response does not state the data of the manufacturer document. */
static void check_document(CpPartImport *import)
{
    const CpImportStatement *s = &import->statement;
    const char *const names[] = {"title", "revision", "sha256"};
    const char *const values[] = {s->title, s->revision, s->sha256};
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        if (values[i][0] == '\0') {
            cp_import_note(&import->findings, CP_IMPORT_FINDING_MISSING,
                "document_not_stated", names[i],
                "The request does not state this item of the manufacturer document.");
        }
    }
}

static bool convert(const CpImportRequest *request, CpImportWork *work,
                    CpPartImport *import)
{
    if (!load_markdown(request, work, import)) {
        return false;
    }
    const CpImportSource source = {&work->tree, work->markdown,
        work->markdown_length, &work->index, &work->other_pins};
    const char *reason = cp_import_convert(&source, &import->statement,
                                           &import->part, &import->findings);
    if (reason != NULL) {
        return refuse_response(import, reason);
    }
    const CpImportPart *part = &import->part;
    if (part->pins.count + part->recommended.count
            + part->absolute_maximum.count == 0U) {
        unavailable(import, "no_part_data");
        return true;
    }
    check_document(import);
    if (!load_draft(work, import) || !load_reviewed(request, work, import)) {
        return false;
    }
    decide(request, import);
    if (import->outcome == CP_IMPORT_DRAFT && request->output_path != NULL) {
        return write_output(request->output_path, work, import);
    }
    return true;
}

CpStatus cp_part_import_run(const CpImportRequest *request, CpImportWork *work,
                            CpPartImport *import)
{
    if (request == NULL || request->request_path == NULL
        || request->as_of == NULL || work == NULL || import == NULL) {
        return CP_STATUS_INTERNAL;
    }
    cp_zero_bytes(import, sizeof *import);
    bool ok = (bool)(load_statement(request, work, import)
                     && load_response(request, work, import));
    if (ok && import->outcome == CP_IMPORT_NONE) {
        ok = convert(request, work, import);
    }
    if (!ok) {
        import->outcome = CP_IMPORT_NONE;
        import->reason[0] = '\0';
        if (import->error.status == CP_STATUS_OK
            && !fail_internal(import, "import_failed",
                              "The import could not be completed.")) {
            return CP_STATUS_INTERNAL;
        }
        return import->error.status;
    }
    return import->outcome == CP_IMPORT_DRAFT ? CP_STATUS_OK : CP_STATUS_GATE;
}
