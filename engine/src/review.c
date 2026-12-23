#include "review_internal.h"
#include "inspect.h"
#include "json_pull.h"
#include "project_files.h"
#include "project_tx.h"
#include "text.h"

#define RECORD_NAME "copperline-toolchain.json"
#define UPGRADE_NAME "copperline-upgrade.json"

/* Too large for the stack. The engine has one thread. */
static CpReviewFile review_file; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpProjectFiles project_files; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char file_text[CP_REVIEW_MAX_BYTES + 1]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpContext sheets; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpJsonPull project_text; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char check_text[CP_REVIEW_MAX_CHECK_BYTES + 1]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static bool refuse(CpReview *review, const char *reason, const char *message, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *name)
{
    return cp_review_refuse(&review->error, reason, message, name);
}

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
    return (bool)(length > tail && cp_text_is(&text[length - tail], suffix));
}

static void hash_text(const char *text, size_t length, char out[CP_SHA256_CAP])
{
    CpSha256 hash;
    cp_sha256_init(&hash);
    cp_sha256_update(&hash, text, length);
    cp_sha256_final(&hash, out);
}

/* Paths */

bool cp_review_resolve(const CpReview *review, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                       char out[CP_PATH_CAP], bool *missing, CpError *error)
{
    char joined[CP_PATH_CAP];
    *missing = false;
    if (!cp_path_join(joined, review->root, path)) {
        return cp_review_refuse(error, "limit_exceeded",
                                "A path of the review is too long.", path);
    }
    if (cp_platform_canonical(out, joined)) {
        return (bool)(cp_platform_is_within(review->root, out)
            || cp_review_refuse(error, "path_escape",
                "A link leaves the directory of the review file.", path));
    }
    /* A link without a target can point to each place. */
    if (cp_platform_entry_kind(joined) != CP_ENTRY_NONE) {
        return cp_review_refuse(error, "path_escape",
            "A path of the review is a link without a target, or it cannot be read.",
            path);
    }
    *missing = true;
    return true;
}

static bool read_text_file(CpReview *review, const char *root, // NOLINT(bugprone-easily-swappable-parameters)
                           const char *path, size_t cap, size_t *length)
{
    const CpReadStatus status = cp_project_read_bounded(root, path,
        file_text, cap, length);
    if (status == CP_READ_OK) {
        return true;
    }
    return refuse(review, status == CP_READ_LIMIT ? "limit_exceeded"
        : (status == CP_READ_MISSING ? "missing_file" : "unreadable_file"),
        status == CP_READ_LIMIT ? "A file of the review is too large."
                                : "A file of the review cannot be read.", path);
}

static bool find_file(CpReview *review, const char *path)
{
    if (!cp_platform_path_ok(path)
        || !cp_platform_canonical(review->file, path)) {
        review->file[0] = '\0';
        return refuse(review, "missing_file",
                      "The review file does not exist.", NULL);
    }
    if (cp_platform_path_kind(review->file) != CP_FS_FILE
        || !ends_with(review->file, CP_REVIEW_SUFFIX)
        || !cp_path_split_parent(review->root, review->name, review->file)) {
        return refuse(review, "invalid_path",
            "The review must be a file with the name '<name>" CP_REVIEW_SUFFIX "'.",
            NULL);
    }
    return true;
}

/* Project */

static bool find_project(CpReview *review, const char *name)
{
    char joined[CP_PATH_CAP];
    bool missing = false;
    if (!cp_review_resolve(review, name, review->project, &missing,
                           &review->error)) {
        review->project[0] = '\0';
        return false;
    }
    if (missing || cp_platform_path_kind(review->project) != CP_FS_DIR) {
        review->project[0] = '\0';
        return refuse(review, "missing_project",
            "The directory of the project does not exist next to the review file.",
            name);
    }
    if (!cp_path_join(joined, review->root, name)
        || !cp_platform_paths_equal(joined, review->project)) {
        return refuse(review, "path_escape",
                      "The directory of the project is a link.", name);
    }
    if (cp_tx_is_pending(review->project)) {
        cp_error_set(&review->error, CP_STATUS_GATE, "open_transaction",
            "transaction_pending",
            "An interrupted change of this project waits for a recovery.",
            "Run 'copperline tx <project>' to see the change, and follow its next step.");
        return false;
    }
    return true;
}

/* The digest of the design covers only the files of the project directory. A
 * sheet at another place could change without a change of the digest, and an
 * approval would stay. */
static bool refuse_sheets(CpReview *review, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *message)
{
    char text[CP_ERROR_CAP];
    CpText out;
    cp_text_init(&out, text, sizeof text);
    cp_text_add(&out, "The digest of the design cannot cover each sheet, so this review cannot be approved. ");
    cp_text_add(&out, message);
    cp_error_set(&review->error, CP_STATUS_INPUT, "invalid_input", reason,
        out.failed ? message : text,
        "Put each sheet in the project directory, not in '.history' or '.git', with a name that ends with '.kicad_sch'. Correct the project in KiCad, save it, and run the command again.");
    return false;
}

/* One entry of the list of top-level sheets: true for the root sheet only. */
static bool is_root_entry(void)
{
    bool found = false;
    bool same = true;
    if (!cp_json_pull_object(&project_text)) {
        return false;
    }
    while (cp_json_pull_member(&project_text)) {
        const bool name = cp_text_is(project_text.text, "filename");
        if (!cp_json_pull_value(&project_text)
            || (name && !cp_json_pull_string(&project_text))) {
            return false;
        }
        found = (bool)(found || name);
        same = (bool)(same && (!name || cp_text_is(project_text.text,
                                                   sheets.root_file)));
        if (!cp_json_pull_skip(&project_text)) {
            return false;
        }
    }
    return (bool)(found && same && !project_text.failed);
}

static bool root_entries_only(void)
{
    bool good = cp_json_pull_array(&project_text);
    while (good && cp_json_pull_item(&project_text)) {
        good = is_root_entry();
    }
    return (bool)(good && !project_text.failed);
}

/* Go to the value of the next member with this name in the open object. */
static bool next_member(const char *key)
{
    while (cp_json_pull_member(&project_text)) {
        const bool found = cp_text_is(project_text.text, key);
        if (!cp_json_pull_value(&project_text) || found) {
            return (bool)!project_text.failed;
        }
        if (!cp_json_pull_skip(&project_text)) {
            return false;
        }
    }
    return false;
}

/* A program can read the first or the last of two members with one name, so each
 * one must be good. */
static bool root_sheet_only(void)
{
    bool good = cp_json_pull_object(&project_text);
    while (good && next_member("schematic")) {
        good = cp_json_pull_object(&project_text);
        while (good && next_member("top_level_sheets")) {
            good = root_entries_only();
        }
    }
    return (bool)(good && !project_text.failed);
}

/* KiCad 10 can read more top-level sheets than the root sheet. Copperline does
 * not read them, so it does not know the files of their sheets. */
static bool check_top_level(CpReview *review)
{
    size_t length = 0U;
    return (bool)((cp_project_read_bounded(sheets.root_dir, sheets.project_path,
                       file_text, (size_t)CP_MAX_PROJECT_BYTES, &length)
                       == CP_READ_OK
                   && cp_json_pull_init(&project_text, file_text, length)
                   && root_sheet_only())
        || refuse_sheets(review, "unsupported_top_level_sheet",
            "The project file lists another top-level sheet than the root sheet, or this list cannot be read."));
}

static bool check_sheets(CpReview *review, const char *directory)
{
    CpError error;
    cp_error_clear(&error);
    cp_context_init(&sheets);
    if (!cp_project_open_files(&sheets, directory, CP_SHEET_FORMATS_UPGRADE,
                               &error)
        || !cp_project_files_have_sheets(&project_files, &sheets, &error)) {
        return refuse_sheets(review, error.reason, error.message);
    }
    return check_top_level(review);
}

/* The files of the design. The two records of the toolchain are not in it. */
static bool hash_design(CpReview *review, const char *directory)
{
    CpSha256 hash;
    bool found = false;
    if (!cp_project_files_read(directory, &project_files, &review->error)) {
        return false;
    }
    cp_sha256_init(&hash);
    for (size_t i = 0U; i < project_files.count; ++i) {
        const char *name = project_files.names[i];
        if (cp_text_is(name, RECORD_NAME) || cp_text_is(name, UPGRADE_NAME)) {
            continue;
        }
        found = (bool)(found || ends_with(name, ".kicad_pro"));
        cp_sha256_line(&hash, project_files.hashes[i]);
        cp_sha256_line(&hash, name);
    }
    cp_sha256_final(&hash, review->inputs[CP_REVIEW_IN_DESIGN].hash);
    if (!found) {
        return refuse(review, "invalid_project",
            "The directory of the project has no KiCad project file.",
            review->inputs[CP_REVIEW_IN_DESIGN].path);
    }
    return check_sheets(review, directory);
}

/* The path stays empty for a project without a record. */
static bool hash_toolchain(CpReview *review, const char *directory)
{
    CpReviewInput *input = &review->inputs[CP_REVIEW_IN_TOOLCHAIN];
    RecordedProfile profile;
    CpSha256 hash;
    char path[CP_PATH_CAP];
    size_t length = 0U;
    const bool recorded = (bool)(cp_project_files_find(&project_files,
                                     RECORD_NAME) < project_files.count);
    cp_sha256_init(&hash);
    cp_sha256_line(&hash, recorded ? "toolchain" : "toolchain absent");
    if (recorded) {
        if (!cp_path_join(path, directory, RECORD_NAME)
            || !read_text_file(review, directory, path,
                               (size_t)CP_MAX_PROFILE_BYTES, &length)
            || !cp_recorded_profile_parse(file_text, length, &profile,
                                          &review->error)
            || !cp_copy(input->path, sizeof input->path,
                        review->inputs[CP_REVIEW_IN_DESIGN].path)
            || !cp_append(input->path, sizeof input->path, "/" RECORD_NAME)) {
            return false;
        }
        cp_sha256_line(&hash, profile.build_version);
        cp_sha256_line(&hash, profile.build_commit);
        cp_sha256_line(&hash, profile.symbols_fingerprint);
        cp_sha256_line(&hash, profile.footprints_fingerprint);
    }
    cp_sha256_final(&hash, input->hash);
    return true;
}

/* Files */

static bool read_requirements(CpReview *review)
{
    CpReviewInput *input = &review->inputs[CP_REVIEW_IN_REQUIREMENTS];
    char path[CP_PATH_CAP];
    bool missing = false;
    size_t length = 0U;
    if (!cp_review_resolve(review, input->path, path, &missing,
                           &review->error)) {
        return false;
    }
    if (missing) {
        return refuse(review, "missing_file",
                      "The requirements file does not exist.", input->path);
    }
    if (!read_text_file(review, review->root, path,
                        (size_t)CP_REQ_JSON_MAX_BYTES, &length)) {
        return false;
    }
    hash_text(file_text, length, input->hash);
    const CpRequirementsLoadStatus status =
        cp_requirements_load(file_text, length, &review->requirements);
    if (status != CP_REQ_LOAD_OK) {
        cp_error_set(&review->error, CP_STATUS_INPUT, "invalid_requirements",
            cp_requirements_load_status_name(status),
            "The requirements file is not valid, so no requirement is checked.",
            "Run 'copperline check requirements <file>' and correct each problem.");
        return false;
    }
    return true;
}

/* The digest and the result come from the same bytes. */
static bool read_check(CpReview *review, const char *path, CpReviewInput *input)
{
    size_t length = 0U;
    if (cp_project_read_bounded(review->root, path, check_text,
                                (size_t)CP_REVIEW_MAX_CHECK_BYTES, &length)
        != CP_READ_OK) {
        return refuse(review, "unreadable_input",
            "The report of a check is not a file that can be read, or it is larger than 4 MiB.",
            input->path);
    }
    hash_text(check_text, length, input->hash);
    input->failed = (bool)!cp_review_check_passed(input->kind, check_text,
                                                  length);
    return true;
}

/* Read a file again into check_text. False if it is too large or does not have
 * this digest. */
static bool read_again(const CpReview *review, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *hash, size_t *length)
{
    char found[CP_SHA256_CAP];
    if (cp_project_read_bounded(review->root, path, check_text,
                                (size_t)CP_REVIEW_MAX_CHECK_BYTES, length)
        != CP_READ_OK) {
        return false;
    }
    hash_text(check_text, *length, found);
    return cp_text_is(found, hash);
}

/* The drawings need their report at the top of the directory. */
static bool drawings_passed(const CpReview *review, const char *directory)
{
    char path[CP_PATH_CAP];
    size_t length = 0U;
    size_t i = 0U;
    while (i < project_files.count
           && !cp_text_is(project_files.names[i], "drawings.json")) {
        i++;
    }
    return (bool)(i < project_files.count
                  && cp_path_join(path, directory, project_files.names[i])
                  && read_again(review, path, project_files.hashes[i], &length)
                  && cp_review_drawings_passed(check_text, length));
}

/* A simulation can have files of another program. Each report of Copperline
 * must have a result, at each place in the directory. */
static bool simulation_passed(const CpReview *review, const char *directory)
{
    char path[CP_PATH_CAP];
    bool passed = true;
    for (size_t i = 0U; passed && i < project_files.count; ++i) {
        const char *name = project_files.names[i];
        size_t length = 0U;
        if (cp_review_is_json_name(name)) {
            passed = (bool)(cp_path_join(path, directory, name)
                && read_again(review, path, project_files.hashes[i], &length)
                && cp_review_simulation_passed(name, check_text, length));
        }
    }
    return passed;
}

static bool directory_passed(const CpReview *review, const char *directory,
                             const char *kind)
{
    if (cp_text_is(kind, CP_REVIEW_KIND_DRAWINGS)) {
        return drawings_passed(review, directory);
    }
    return (bool)(!cp_text_is(kind, CP_REVIEW_KIND_SIMULATION)
                  || simulation_passed(review, directory));
}

/* The drawings are always a directory. A simulation can be one file. */
static bool file_passed(const CpReview *review, const char *path,
                        const CpReviewInput *input)
{
    size_t length = 0U;
    if (cp_text_is(input->kind, CP_REVIEW_KIND_DRAWINGS)) {
        return false;
    }
    return (bool)(!cp_text_is(input->kind, CP_REVIEW_KIND_SIMULATION)
                  || !cp_review_is_json_name(input->path)
                  || (read_again(review, path, input->hash, &length)
                      && cp_review_simulation_passed(input->path, check_text,
                                                     length)));
}

/* An input can be a directory, for example the drawings. Its digest has the hash
 * and the name of each file. */
static bool hash_input(CpReview *review, const char *path, CpReviewInput *input)
{
    if (cp_review_is_check_kind(input->kind)) {
        return read_check(review, path, input);
    }
    if (cp_platform_path_kind(path) == CP_FS_DIR) {
        if (!cp_project_files_read(path, &project_files, &review->error)) {
            return false;
        }
        if (project_files.count == 0U) {
            return refuse(review, "unreadable_input",
                "The directory of an input has no files.", input->path);
        }
        input->failed = (bool)!directory_passed(review, path, input->kind);
        return cp_copy(input->hash, sizeof input->hash, project_files.digest);
    }
    if (!cp_project_file_hash(review->root, path, input->hash)) {
        return refuse(review, "unreadable_input",
            "An input is not a file that can be read, or it is larger than 16 MiB.",
            input->path);
    }
    input->failed = (bool)!file_passed(review, path, input);
    return true;
}

static bool hash_inputs(CpReview *review)
{
    char path[CP_PATH_CAP];
    for (size_t i = (size_t)CP_REVIEW_IN_COUNT; i < review->input_count; ++i) {
        CpReviewInput *input = &review->inputs[i];
        bool missing = false;
        if (!cp_review_resolve(review, input->path, path, &missing,
                               &review->error)) {
            return false;
        }
        if (missing) {
            return refuse(review, "missing_input",
                          "The file of an input does not exist.", input->path);
        }
        if (!hash_input(review, path, input)) {
            return false;
        }
    }
    return true;
}

/* Review */

static void reset(CpReview *review)
{
    /* The rows and the entries of the history are large. The code that adds one
     * of them sets it. */
    cp_zero_bytes(review, offsetof(CpReview, rows));
    review->row_count = 0U;
    cp_zero_bytes(review->items, sizeof review->items);
    review->item_count = 0U;
    review->manifest[0] = '\0';
    review->log.count = 0U;
    review->log.damaged = false;
    review->log.problem[0] = '\0';
    review->today[0] = '\0';
    review->blocking = 0U;
    review->blocking_inputs = 0U;
    review->approved = false;
    cp_error_clear(&review->error);
}

static bool read_history(CpReview *review, const CpAuthoritySource *source)
{
    char directory[CP_PATH_CAP];
    if (!cp_decision_today(review->today)
        || !cp_decision_directory(review->file, directory)) {
        cp_error_set(&review->error, CP_STATUS_INTERNAL, "internal",
            "internal", "The date or the place of the decisions is not known.",
            "Check the clock of this computer, and use a shorter path.");
        return false;
    }
    return cp_decision_log_read(directory, source, &review->log,
                                &review->error);
}

/* design is NULL for the files of the project itself. */
static bool read_all(const char *path, const char *design, // NOLINT(bugprone-easily-swappable-parameters)
                     const CpAuthoritySource *source, CpReview *review)
{
    size_t length = 0U;
    if (!find_file(review, path)
        || !read_text_file(review, review->root, review->file,
                           (size_t)CP_REVIEW_MAX_BYTES, &length)) {
        return false;
    }
    hash_text(file_text, length, review->file_hash);
    if (!cp_review_parse(file_text, length, review, &review_file,
                         &review->error)
        || !find_project(review, review_file.project)
        || !read_requirements(review)
        || !hash_design(review, design != NULL ? design : review->project)
        || !hash_toolchain(review, design != NULL ? design : review->project)
        || !hash_inputs(review)
        || !cp_review_make_rows(review, &review_file)
        || !read_history(review, source)) {
        return false;
    }
    cp_review_make_digests(review);
    cp_review_apply(review);
    return true;
}

bool cp_review_read_with(const char *path, const char *design, // NOLINT(bugprone-easily-swappable-parameters)
                         const CpAuthoritySource *source, CpReview *review)
{
    if (review == NULL) {
        return false;
    }
    reset(review);
    if (path != NULL && read_all(path, design, source, review)) {
        return true;
    }
    if (review->error.status == CP_STATUS_OK) {
        cp_error_set(&review->error, CP_STATUS_INTERNAL, "internal", "internal",
                     "The review cannot be made.", "Run the command again.");
    }
    /* A part of a review can look like a result. */
    review->row_count = 0U;
    review->item_count = 0U;
    review->log.count = 0U;
    review->manifest[0] = '\0';
    review->approved = false;
    return false;
}

bool cp_review_read(const char *path, const CpAuthoritySource *source,
                    CpReview *review)
{
    return cp_review_read_with(path, NULL, source, review);
}
