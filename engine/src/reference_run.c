#include "reference_run.h"
#include "inspect.h"
#include "platform/platform.h"
#include "text.h"

static const char *const RECOVERY =
    "Correct the file at the given place. See docs/reference-circuits.md.";

static CpStatus reject(CpRefWork *work)
{
    cp_error_set(&work->error, CP_STATUS_INPUT, "invalid_input",
                 work->place.reason, "A file of the check is not valid.",
                 RECOVERY);
    return CP_STATUS_INPUT;
}

/* Read one file into work->text. A file of the design must stay in the
 * directory of the design. An empty name is the main file. */
static bool read_text(CpRefWork *work, const char *path, const char *name,
                      size_t *length)
{
    const char *reason = "unreadable_file";
    CpReadStatus status = cp_project_read_bounded(
        name[0] == '\0' ? NULL : work->root, path, work->text,
        (size_t)CP_JSON_TREE_MAX_BYTES, length);
    if (status == CP_READ_OK) {
        return true;
    }
    if (status == CP_READ_MISSING) {
        reason = "missing_file";
    } else if (status == CP_READ_LIMIT) {
        reason = "limit_exceeded";
    }
    CpText text;
    cp_text_init(&text, work->place.reason, sizeof work->place.reason);
    cp_text_add(&text, reason);
    cp_text_init(&text, work->place.file, sizeof work->place.file);
    cp_text_add(&text, name);
    return false;
}

static bool read_named(CpRefWork *work, const char *name, size_t *length)
{
    char path[CP_PATH_CAP];
    if (!cp_path_join(path, work->root, name)) {
        CpText text;
        cp_text_init(&text, work->place.reason, sizeof work->place.reason);
        cp_text_add(&text, "limit_exceeded");
        return false;
    }
    return read_text(work, path, name, length);
}

/* Find or load the circuit file of one instance. */
static bool load_pattern(CpRefWork *work, size_t index, const char *name)
{
    for (size_t i = 0U; i < work->pattern_count; ++i) {
        if (cp_text_is(work->patterns[i].file, name)) {
            work->design.instances[index].pattern = i;
            return true;
        }
    }
    CpRefPattern *pattern = &work->patterns[work->pattern_count];
    const CpRefReader reader = {&work->tree, name, &work->place};
    size_t length = 0U;
    work->design.instances[index].pattern = work->pattern_count;
    work->pattern_count++;
    return (bool)(cp_copy(pattern->file, sizeof pattern->file, name)
                  && read_named(work, name, &length)
                  && cp_ref_parse(&reader, &work->tree, work->text, length)
                  && cp_ref_pattern_read(&reader, pattern));
}

static bool load_requirements(CpRefWork *work)
{
    const char *name = work->design.requirements;
    const CpRefReader reader = {&work->tree, name, &work->place};
    size_t length = 0U;
    cp_requirements_document_init(&work->requirements.document);
    if (name[0] == '\0') {
        return true;
    }
    return (bool)(read_named(work, name, &length)
                  && cp_ref_parse(&reader, &work->tree, work->text, length)
                  && cp_ref_requirements_read(&reader, work->text, length,
                                              &work->requirements));
}

static bool load_design(CpRefWork *work)
{
    const CpRefReader reader = {&work->design_tree, "", &work->place};
    const CpRefContext context = {work->patterns, &work->requirements};
    if (!cp_ref_design_head(&reader, &work->design)
        || !load_requirements(work)) {
        return false;
    }
    for (size_t i = 0U; i < work->design.instance_count; ++i) {
        char name[CP_REF_FILE_CAP];
        if (!cp_ref_design_circuit(&reader, i, name)
            || !load_pattern(work, i, name)
            || !cp_ref_instance_read(&reader, i, &context,
                                     &work->design.instances[i])) {
            return false;
        }
    }
    return true;
}

static bool check_records(CpRefWork *work, const CpRefSubject *subject)
{
    for (size_t i = 0U; i < subject->instance->part_count; ++i) {
        const CpRefPartUse *use = &subject->instance->parts[i];
        const CpRefReader reader = {&work->tree, use->record, &work->place};
        CpPartLoadError error;
        size_t length = 0U;
        if (!use->fitted) {
            continue;
        }
        if (!read_named(work, use->record, &length)) {
            return false;
        }
        if (cp_part_record_load(work->text, length, &work->tree, &work->record,
                                &work->issues, &error) != CP_PART_LOAD_OK) {
            CpText text;
            bool failed = cp_ref_fail(&reader, 0, error.reason);
            cp_text_init(&text, work->place.path, sizeof work->place.path);
            cp_text_add(&text, error.path);
            return failed;
        }
        cp_ref_check_record(subject, use, &work->record, &work->issues);
    }
    return true;
}

static bool check_instances(CpRefWork *work)
{
    for (size_t i = 0U; i < work->design.instance_count; ++i) {
        const CpRefInstance *instance = &work->design.instances[i];
        const CpRefSubject subject = {&work->patterns[instance->pattern],
            instance, &work->requirements, &work->results[i],
            &work->blockers, (int)i};
        cp_ref_check_start(&subject);
        if (!check_records(work, &subject)) {
            return false;
        }
        cp_ref_check_instance(&subject);
        cp_ref_binding_add(&subject, &work->binding);
    }
    return (bool)(cp_copy(work->binding.checker, sizeof work->binding.checker,
                          cp_ref_checker_id())
                  && cp_copy(work->binding.design, sizeof work->binding.design,
                             work->design.id)
                  && cp_ref_binding_digest(&work->binding,
                                           work->binding.digest));
}

/* The earlier binding can be at any place that the caller names. */
static bool compare_review(CpRefWork *work, const char *path)
{
    static const CpRefBlocker stale = {CP_REF_NONE, false, "stale_review",
        "The reviewed content changed. See review.needs_review.", "review"};
    const CpRefReader reader = {&work->tree, "reviewed", &work->place};
    size_t length = 0U;
    if (cp_project_read_bounded(NULL, path, work->text,
                                (size_t)CP_JSON_TREE_MAX_BYTES, &length)
        != CP_READ_OK) {
        work->tree.node_count = 0U;
        return cp_ref_fail(&reader, CP_JSON_TREE_NONE, "unreadable_file");
    }
    if (!cp_ref_parse(&reader, &work->tree, work->text, length)
        || !cp_ref_binding_read(&reader, &work->reviewed)) {
        return false;
    }
    work->open_reviews = cp_ref_binding_compare(&work->binding, &work->reviewed);
    work->review = work->open_reviews == 0U ? CP_REF_REVIEW_CURRENT
                                            : CP_REF_REVIEW_STALE;
    if (work->review == CP_REF_REVIEW_STALE) {
        cp_ref_block(&work->blockers, &stale);
    }
    return true;
}

/* Report the review of a circuit file that is not part of a design. */
static bool check_pattern(CpRefWork *work, const CpRefReader *reader)
{
    CpRefPattern *pattern = &work->patterns[0];
    if (!cp_ref_pattern_read(reader, pattern)) {
        return false;
    }
    work->pattern_count = 1U;
    if (cp_text_is(cp_ref_review_status(pattern), "current")) {
        return true;
    }
    CpRefBlocker blocker = {CP_REF_NONE, false, "unreviewed_reference",
        "Nobody has recorded a review of this reference circuit.", ""};
    if (pattern->review.stated) {
        blocker.code = "stale_reference_review";
        blocker.message =
            "The reference circuit changed after its recorded review.";
    }
    if (!cp_copy(blocker.item, sizeof blocker.item, pattern->id)) {
        return false;
    }
    cp_ref_block(&work->blockers, &blocker);
    return true;
}

static bool load_main(CpRefWork *work, const CpRefRequest *request)
{
    char path[CP_PATH_CAP];
    const CpRefReader reader = {&work->design_tree, "", &work->place};
    size_t length = 0U;
    if (!cp_platform_canonical(path, request->path)
        || !cp_path_dirname(work->root, path)) {
        CpText text;
        cp_text_init(&text, work->place.reason, sizeof work->place.reason);
        cp_text_add(&text, "missing_file");
        return false;
    }
    if (!read_text(work, path, "", &length)
        || !cp_ref_parse(&reader, &work->design_tree, work->text, length)) {
        return false;
    }
    int schema = cp_json_tree_member(&work->design_tree, 0, "schema");
    if (cp_text_is(cp_json_tree_text(&work->design_tree, schema),
                   cp_ref_circuit_schema())) {
        return request->reviewed_path == NULL
                   ? check_pattern(work, &reader)
                   : cp_ref_fail(&reader, schema, "unexpected_review");
    }
    work->has_design = true;
    return (bool)(load_design(work) && check_instances(work)
                  && (request->reviewed_path == NULL
                      || compare_review(work, request->reviewed_path)));
}

CpStatus cp_ref_run(const CpRefRequest *request, CpRefWork *work)
{
    if (request == NULL || request->path == NULL || work == NULL) {
        return CP_STATUS_INTERNAL;
    }
    cp_zero_bytes(work, sizeof *work);
    cp_error_clear(&work->error);
    if (!load_main(work, request)) {
        return reject(work);
    }
    return work->blockers.count == 0U ? CP_STATUS_OK : CP_STATUS_GATE;
}
