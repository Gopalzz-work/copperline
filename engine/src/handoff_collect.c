#include "handoff_internal.h"
#include "text.h"

/* The files of a package: all that the review names, and nothing else. */

bool cp_handoff_refuse(CpHandoff *h, CpStatus status, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *message, const char *recovery)
{
    cp_error_set(&h->error, status,
        status == CP_STATUS_INPUT ? "invalid_input"
        : (status == CP_STATUS_GATE ? "failed_gate" : "internal"),
        reason, message, recovery);
    return false;
}

void cp_handoff_problem(CpHandoff *h, const char *reason, const char *subject) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (h->problem_count < (size_t)CP_HANDOFF_MAX_PROBLEMS) {
        CpHandoffProblem *problem = &h->problems[h->problem_count];
        problem->reason = reason;
        if (!cp_copy(problem->subject, sizeof problem->subject, subject)) {
            problem->subject[0] = '\0';
        }
    }
    h->problem_count++;
}

void cp_handoff_start(CpHandoff *h, bool generate)
{
    h->generate = generate;
    h->stage.open = false;
    h->files.count = 0U;
    h->list.files.count = 0U;
    h->list.manifest[0] = '\0';
    h->root[0] = '\0';
    h->name[0] = '\0';
    h->missing_count = 0U;
    h->problem_count = 0U;
    h->judged = false;
    h->complete = false;
    h->approved = false;
    h->mark = false;
    h->written = false;
    cp_error_clear(&h->error);
}

static bool limit(CpHandoff *h)
{
    return cp_handoff_refuse(h, CP_STATUS_INPUT, "limit_exceeded",
        "The review names too many files, or a path is too long.",
        "Remove the inputs that no result and no item needs, and run the command again.");
}

bool cp_handoff_decisions(const CpReview *review, char out[CP_NAME_CAP])
{
    char path[CP_PATH_CAP];
    char parent[CP_PATH_CAP];
    return (bool)(cp_decision_directory(review->file, path)
                  && cp_path_split_parent(parent, out, path));
}

size_t cp_handoff_find(const CpHandoffFiles *files, const char *path)
{
    size_t i = 0U;
    while (i < files->count && !cp_text_is(files->files[i].path, path)) {
        i++;
    }
    return i;
}

bool cp_handoff_add(CpHandoff *h, CpHandoffFiles *files, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                    const char *role, const char *id, const char *hash)
{
    if (cp_handoff_find(files, path) < files->count) {
        return true;
    }
    if (files->count >= (size_t)CP_HANDOFF_MAX_FILES) {
        return limit(h);
    }
    CpHandoffFile *file = &files->files[files->count];
    file->bytes = 0ULL;
    if (!cp_copy(file->path, sizeof file->path, path)
        || !cp_copy(file->role, sizeof file->role, role)
        || !cp_copy(file->id, sizeof file->id, id)
        || !cp_copy(file->hash, sizeof file->hash, hash)) {
        return limit(h);
    }
    files->count++;
    return true;
}

static bool refuse_name(CpHandoff *h, const char *path)
{
    char message[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "Windows cannot have this file with its name, or it cannot have it together with another file whose name differs only in capital letters: ");
    cp_text_add(&text, path);
    return cp_handoff_refuse(h, CP_STATUS_INPUT, "name_not_portable",
        text.failed ? "A file of the review has a name that Windows cannot have."
                    : message,
        "Give this file another name, change the review file, and run the command again.");
}

/* A file of the review. The names of the derived files and the decisions have
 * another meaning in a package. */
static bool take(CpHandoff *h, const char *path, const char *role, // NOLINT(bugprone-easily-swappable-parameters)
                 const char *id, const char *hash)
{
    char decisions[CP_NAME_CAP];
    char full[CP_PATH_CAP];
    size_t end = 0U;
    bool missing = false;
    if (!cp_handoff_decisions(&h->review, decisions)) {
        return limit(h);
    }
    if (cp_handoff_is_derived(path)
        || (cp_handoff_starts_as(path, decisions, &end)
            && (path[end] == '\0' || path[end] == '/'))) {
        return cp_handoff_refuse(h, CP_STATUS_INPUT, "reserved_name",
            "The review names a file with a name that Copperline uses in a package: " CP_HANDOFF_LIST ", " CP_HANDOFF_PAGE ", " CP_HANDOFF_MATRIX ", " CP_HANDOFF_DRAFT " or the directory of the decisions.",
            "Give this file another name, change the review file, and run the command again.");
    }
    if (!cp_handoff_name_ok(path) || cp_handoff_name_clashes(&h->files, path)) {
        return refuse_name(h, path);
    }
    const size_t before = h->files.count;
    if (!cp_handoff_add(h, &h->files, path, role, id, hash)) {
        return false;
    }
    if (h->files.count == before) {
        return true;
    }
    return (bool)((cp_review_resolve(&h->review, path, full, &missing,
                                     &h->error)
                   && !missing
                   && cp_platform_file_size(full, &h->files.files[before].bytes))
                  || cp_handoff_refuse(h, CP_STATUS_INPUT, "missing_file",
            "A file of the review disappeared while Copperline read it.",
            "Stop other programs that change these files, and run the command again."));
}

/* Files of the project */

static bool ends_with(const char *text, const char *suffix) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t length = 0U;
    size_t tail = 0U;
    while (text[length] != '\0') {
        length++;
    }
    while (suffix[tail] != '\0') {
        tail++;
    }
    return (bool)(length >= tail && cp_text_is(&text[length - tail], suffix));
}

static const char *project_role(const char *name)
{
    static const char *const roles[][2] = {
        {"copperline-toolchain.json", "toolchain"}, {".kicad_sch", "sheet"},
        {".kicad_pro", "settings"}, {".kicad_dru", "rules"},
        {".kicad_sym", "library"}, {".kicad_mod", "library"},
        {"sym-lib-table", "library"}, {"fp-lib-table", "library"}};
    for (size_t i = 0U; i < sizeof roles / sizeof roles[0]; ++i) {
        if (ends_with(name, roles[i][0])) {
            return roles[i][1];
        }
    }
    return "project";
}

/* Take each file of the directory. role is NULL for the project. */
static bool take_tree(CpHandoff *h, const char *directory, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *role, const char *id)
{
    char path[CP_SHEET_FILE_CAP];
    if (!cp_project_files_read(directory, &h->tree, &h->error)) {
        return false;
    }
    for (size_t i = 0U; i < h->tree.count; ++i) {
        CpText text;
        cp_text_init(&text, path, sizeof path);
        cp_text_add(&text, name);
        cp_text_char(&text, '/');
        cp_text_add(&text, h->tree.names[i]);
        if (text.failed) {
            return limit(h);
        }
        if (!take(h, path, role == NULL ? project_role(h->tree.names[i]) : role,
                  id, h->tree.hashes[i])) {
            return false;
        }
    }
    return true;
}

static bool take_input(CpHandoff *h, const CpReviewInput *input)
{
    char path[CP_PATH_CAP];
    bool missing = false;
    if (!cp_review_resolve(&h->review, input->path, path, &missing,
                           &h->error)) {
        return false;
    }
    return !missing && cp_platform_path_kind(path) == CP_FS_DIR
        ? take_tree(h, path, input->path, input->kind, input->id)
        : take(h, input->path, input->kind, input->id, input->hash);
}

static bool take_evidence(CpHandoff *h)
{
    const CpReview *review = &h->review;
    for (size_t i = 0U; i < review->row_count; ++i) {
        const CpReviewRow *row = &review->rows[i];
        /* A missing file blocks its row. */
        if (row->evidence_current[0] != '\0'
            && !take(h, row->evidence, "evidence", "",
                     row->evidence_current)) {
            return false;
        }
    }
    return true;
}

/* Roles */

/* A directory of drawings needs the page that shows them. */
static bool is_role_file(const CpHandoffFile *file, const char *role)
{
    return (bool)(cp_text_is(file->role, role)
                  && (!cp_text_is(role, CP_REVIEW_KIND_DRAWINGS)
                      || ends_with(file->path, "/index.html")));
}

/* A file has the role of the first input that names it. So one file cannot be
 * the assumptions and the simulation. */
static bool has_role(const CpHandoff *h, const char *role)
{
    size_t i = 0U;
    while (i < h->files.count && !is_role_file(&h->files.files[i], role)) {
        i++;
    }
    return (bool)(i < h->files.count);
}

static void judge(CpHandoff *h)
{
    static const char *const needed[CP_HANDOFF_ROLES] = {"sheet", "settings",
        "rules", "toolchain", "part", CP_REVIEW_KIND_SCHEMATIC,
        CP_REVIEW_KIND_BOM, CP_REVIEW_KIND_DRAWINGS,
        CP_REVIEW_KIND_ASSUMPTIONS, CP_REVIEW_KIND_SIMULATION,
        CP_REVIEW_KIND_TEST_POINTS, CP_REVIEW_KIND_BENCH};
    h->missing_count = 0U;
    for (size_t i = 0U; i < (size_t)CP_HANDOFF_ROLES; ++i) {
        if (!has_role(h, needed[i])) {
            h->missing[h->missing_count] = needed[i];
            h->missing_count++;
        }
    }
    h->judged = true;
    h->complete = (bool)(h->missing_count == 0U && h->review.blocking == 0U
                         && h->review.blocking_inputs == 0U
                         && !h->review.log.damaged
                         && cp_review_has_gate(&h->review));
    h->approved = (bool)(h->complete && h->review.approved);
    h->mark = h->approved;
}

bool cp_handoff_collect(CpHandoff *h)
{
    const CpReview *review = &h->review;
    const CpReviewInput *requirements =
        &review->inputs[CP_REVIEW_IN_REQUIREMENTS];
    h->files.count = 0U;
    if (!take(h, review->name, "review", "", review->file_hash)
        || !take(h, requirements->path, "requirements", requirements->id,
                 requirements->hash)
        || !take_tree(h, review->project,
                      review->inputs[CP_REVIEW_IN_DESIGN].path, NULL, "")) {
        return false;
    }
    for (size_t i = (size_t)CP_REVIEW_IN_COUNT; i < review->input_count;
         ++i) {
        if (!take_input(h, &review->inputs[i])) {
            return false;
        }
    }
    if (!take_evidence(h)) {
        return false;
    }
    judge(h);
    return true;
}
