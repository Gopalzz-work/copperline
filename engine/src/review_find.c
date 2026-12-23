#include "inspect.h"
#include "review_internal.h"
#include "text.h"

/* The reviews of a project, and the reopening of their decisions. */

enum {
    /* Reviews of each project. Other files in the directory do not count. */
    MAX_NAMES = 1024,
    /* The different items and rows in one history. */
    MAX_TARGETS = 4096
};

static bool refuse(CpError *error, const char *reason, const char *message, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *name)
{
    return cp_review_refuse(error, reason, message, name);
}

typedef enum {
    FILE_OF_PROJECT = 0,
    /* It was not read completely. */
    FILE_UNREADABLE = 1,
    /* It is not a review of a project, so its repair can name each project. */
    FILE_INVALID = 2,
    FILE_KINDS = 3,
    FILE_OTHER = 3
} FileKind;

static FileKind file_kind(const char *parent, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *project)
{
    static char text[CP_REVIEW_MAX_BYTES + 1]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    char name[CP_NAME_CAP];
    char named[CP_PATH_CAP];
    size_t length = 0U;
    const CpEntryKind kind = cp_platform_entry_kind(path);
    /* The decisions of a review behind a link are at the place of the file, and
     * its project is there too. */
    if (kind != CP_ENTRY_FILE && kind != CP_ENTRY_ERROR) {
        return FILE_OTHER;
    }
    const CpReadStatus status = cp_project_read_bounded(parent, path, text,
        (size_t)CP_REVIEW_MAX_BYTES, &length);
    if (status != CP_READ_OK) {
        return status == CP_READ_MISSING ? FILE_OTHER : FILE_UNREADABLE;
    }
    if (!cp_review_parse_project(text, length, name)
        || !cp_review_project_name_ok(name)) {
        return FILE_INVALID;
    }
    return cp_path_join(named, parent, name)
        && cp_platform_paths_equal(named, project) ? FILE_OF_PROJECT
                                                   : FILE_OTHER;
}

/* A directory that cannot be examined can have an approval. */
static bool has_history(const char *path)
{
    char directory[CP_PATH_CAP];
    return (bool)(!cp_decision_directory(path, directory)
        || cp_platform_entry_kind(directory) != CP_ENTRY_NONE);
}

static bool add_found(const char *path, FileKind kind,
                      CpReviewFound files[CP_REVIEW_MAX_FILES], size_t *count,
                      CpError *error)
{
    const char *const problem = kind == FILE_UNREADABLE ? "unreadable_review"
        : (kind == FILE_INVALID ? "invalid_review" : "");
    if (*count >= (size_t)CP_REVIEW_MAX_FILES) {
        return refuse(error, "limit_exceeded",
            "The project has more than 16 reviews, or files with such a name that are not reviews.",
            NULL);
    }
    CpReviewFound *found = &files[*count];
    *count += 1U;
    found->can_return = (bool)(kind == FILE_UNREADABLE
        || (kind == FILE_INVALID && has_history(path)));
    return (bool)(cp_copy(found->path, sizeof found->path, path)
        && cp_copy(found->problem, sizeof found->problem, problem));
}

bool cp_review_find(const char *project,
                    CpReviewFound files[CP_REVIEW_MAX_FILES], size_t *count,
                    CpError *error)
{
    static char names[MAX_NAMES][CP_NAME_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    char parent[CP_PATH_CAP];
    char base[CP_NAME_CAP];
    char path[CP_PATH_CAP];
    size_t listed = 0U;
    if (project == NULL || files == NULL || count == NULL || error == NULL) {
        return false;
    }
    *count = 0U;
    if (!cp_path_split_parent(parent, base, project)
        || cp_platform_list_matching(parent, CP_REVIEW_SUFFIX, names,
                                     (size_t)MAX_NAMES, &listed)
           != CP_SCAN_OK) {
        return refuse(error, "unreadable_directory",
            "The directory of the project cannot be searched for reviews. It can have 1024 files '*.review.json', each with a name shorter than 128 bytes.",
            NULL);
    }
    /* The files with a problem must not take the place of a review. */
    for (size_t i = 0U; i < (size_t)FILE_KINDS * listed; ++i) {
        const FileKind wanted = (FileKind)(i / listed);
        if (cp_path_join(path, parent, names[i % listed])
            && file_kind(parent, path, project) == wanted
            && !add_found(path, wanted, files, count, error)) {
            return false;
        }
    }
    return true;
}

/* Reopening */

typedef struct {
    const CpDecisionTarget *targets[MAX_TARGETS];
    bool open[MAX_TARGETS];
    size_t count;
} Targets;

/* Too large for the stack. The engine has one thread. */
static CpDecisionLog log_work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static Targets target_work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpDecision reopening; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

/* The caller goes from the newest record to the oldest. */
static bool note_target(Targets *t, const CpDecisionTarget *target, bool open)
{
    size_t i = 0U;
    while (i < t->count && !cp_text_is(t->targets[i]->id, target->id)) {
        i++;
    }
    if (i < t->count) {
        return true;
    }
    if (t->count >= (size_t)MAX_TARGETS) {
        return false;
    }
    t->targets[t->count] = target;
    t->open[t->count] = open;
    t->count++;
    return true;
}

static bool note_record(Targets *t, const CpDecision *decision)
{
    const bool open = (bool)(decision->action != CP_DECISION_REOPEN);
    bool good = true;
    for (size_t i = 0U; good && i < decision->target_count; ++i) {
        good = note_target(t, &decision->targets[i], open);
    }
    return good;
}

/* A record without a proof counts too. It can get its proof later. */
static bool list_targets(const CpDecisionLog *log, Targets *t)
{
    bool good = true;
    t->count = 0U;
    for (size_t i = log->count; good && i > 0U; --i) {
        good = note_record(t, &log->entries[i - 1U].decision);
    }
    return good;
}

static bool start_record(const char *file, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                         CpDecision *decision)
{
    char parent[CP_PATH_CAP];
    cp_zero_bytes(decision, sizeof *decision);
    decision->action = CP_DECISION_REOPEN;
    /* The files of this moment have no known manifest. */
    return (bool)(cp_path_split_parent(parent, decision->review, file)
        && cp_copy(decision->manifest, sizeof decision->manifest,
                   log_work.entries[log_work.count - 1U].decision.manifest)
        && cp_copy(decision->reviewer, sizeof decision->reviewer,
                   "copperline")
        && cp_copy(decision->reason, sizeof decision->reason, reason)
        && cp_decision_today(decision->date));
}

static bool add_records(const char *directory, const Targets *t, size_t *added,
                        CpError *error)
{
    char file[CP_PATH_CAP];
    bool good = true;
    for (size_t i = 0U; good && i < t->count; ++i) {
        if (t->open[i]) {
            reopening.targets[reopening.target_count] = *t->targets[i];
            reopening.target_count++;
        }
        if (reopening.target_count == (size_t)CP_DECISION_TARGETS
            || (i + 1U == t->count && reopening.target_count > 0U)) {
            good = cp_decision_log_add(directory, &reopening, file, error);
            *added += good ? 1U : 0U;
            reopening.target_count = 0U;
        }
    }
    return good;
}

/* Read the history into log_work and the last decisions into target_work. */
static bool read_decisions(const char *directory, CpError *error)
{
    target_work.count = 0U;
    if (!cp_decision_log_read(directory, NULL, &log_work, error)) {
        return false;
    }
    if (log_work.damaged) {
        return refuse(error, "history_damaged",
            "The decision history is damaged, so its decisions cannot be reopened.",
            log_work.problem);
    }
    return (bool)(list_targets(&log_work, &target_work)
        || refuse(error, "limit_exceeded",
            "The decision history has too many different items and results.",
            NULL));
}

bool cp_review_can_reopen(const char *file, CpError *error)
{
    char directory[CP_PATH_CAP];
    size_t open = 0U;
    if (file == NULL || error == NULL || !cp_decision_directory(file, directory)
        || !read_decisions(directory, error)) {
        return false;
    }
    for (size_t i = 0U; i < target_work.count; ++i) {
        open += target_work.open[i] ? 1U : 0U;
    }
    const size_t records = (open + (size_t)CP_DECISION_TARGETS - 1U)
        / (size_t)CP_DECISION_TARGETS;
    return (bool)(log_work.count + records <= (size_t)CP_DECISION_MAX
        || refuse(error, "limit_exceeded",
            "The history of the decisions has no place for another record.",
            NULL));
}

bool cp_review_reopen_all(const char *file, const char *reason,
                          CpReviewReopening *result, CpError *error)
{
    char directory[CP_PATH_CAP];
    if (file == NULL || reason == NULL || result == NULL || error == NULL
        || !cp_decision_directory(file, directory)) {
        return false;
    }
    *result = (CpReviewReopening){0U, 0U};
    if (!read_decisions(directory, error)) {
        return false;
    }
    result->earlier = log_work.count;
    if (log_work.count == 0U) {
        return true;
    }
    if (!start_record(file, reason, &reopening)) {
        cp_error_set(error, CP_STATUS_INTERNAL, "internal", "internal",
                     "A reopening cannot be made.",
                     "Check the clock of this computer.");
        return false;
    }
    return add_records(directory, &target_work, &result->added, error);
}
