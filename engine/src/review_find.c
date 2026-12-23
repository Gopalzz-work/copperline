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
    /* It is not a review of a project that exists, so its repair can name each
     * project. */
    FILE_INVALID = 2,
    /* Copperline cannot use the name of the file. */
    FILE_BAD_NAME = 3,
    FILE_OTHER = 4
} FileKind;

/* The search in this order: a file with a problem must not take the place of a
 * review, and a file without a history has no place when the list is full. */
typedef enum {
    PASS_PROJECT = 0,
    PASS_HISTORY = 1,
    PASS_NO_HISTORY = 2,
    PASSES = 3
} FindPass;

/* The names next to the project. Too large for the stack. */
static char review_names[MAX_NAMES][CP_NAME_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char history_names[MAX_NAMES][CP_NAME_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

/* A name that a report can show: a "?" for each character that Copperline cannot
 * use on each system. */
static void shown_name(const char *name, char out[CP_NAME_CAP])
{
    size_t i = 0U;
    while (i + 1U < (size_t)CP_NAME_CAP && name[i] != '\0') {
        const bool good = (bool)(name[i] >= ' ' && name[i] <= '~'
                                 && name[i] != '"');
        out[i] = '?';
        if (good) {
            out[i] = name[i];
        }
        i++;
    }
    out[i] = '\0';
}

/* The project of this file. A link and a file system without a difference between
 * "A" and "a" can give it another name. */
static FileKind project_kind(const char *parent, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                             const char *project)
{
    char named[CP_PATH_CAP];
    char real[CP_PATH_CAP];
    if (!cp_path_join(named, parent, name)) {
        return FILE_INVALID;
    }
    if (cp_platform_paths_equal(named, project)
        || (cp_platform_canonical(real, named)
            && cp_platform_paths_equal(real, project))) {
        return FILE_OF_PROJECT;
    }
    return cp_platform_entry_kind(named) == CP_ENTRY_DIR ? FILE_OTHER
                                                         : FILE_INVALID;
}

static FileKind file_kind(const char *parent, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *project)
{
    static char text[CP_REVIEW_MAX_BYTES + 1]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    char name[CP_NAME_CAP];
    size_t length = 0U;
    const CpEntryKind kind = cp_platform_entry_kind(path);
    /* Windows lists a name with other characters than it has, so the file is not
     * there. */
    if (!cp_platform_path_ok(path) || kind == CP_ENTRY_NONE) {
        return FILE_BAD_NAME;
    }
    /* The decisions of a review behind a link are at the place of the file, and
     * its project is there too. */
    if (kind != CP_ENTRY_FILE && kind != CP_ENTRY_ERROR) {
        return FILE_OTHER;
    }
    if (cp_project_read_bounded(parent, path, text, (size_t)CP_REVIEW_MAX_BYTES,
                                &length) != CP_READ_OK) {
        return FILE_UNREADABLE;
    }
    return cp_review_parse_project(text, length, name)
        && cp_review_project_name_ok(name)
        ? project_kind(parent, name, project) : FILE_INVALID;
}

static char lower(char c)
{
    return (char)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
}

/* "<name>.review.json" and "<name>.decisions", as a report shows them. */
static bool same_start(const char *review, const char *history)
{
    char left[CP_NAME_CAP];
    char right[CP_NAME_CAP];
    size_t i = 0U;
    shown_name(review, left);
    shown_name(history, right);
    while (left[i] != '\0' && lower(left[i]) == lower(right[i])) {
        i++;
    }
    /* Both have the "." of the ending. */
    return (bool)(i > 0U && cp_text_is(&left[i], &CP_REVIEW_SUFFIX[1])
                  && cp_text_is(&right[i], &CP_DECISION_SUFFIX[1]));
}

/* Look for the directory by its name in the list, because no path is possible. */
static bool has_listed_history(const char *parent, const char *name) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t count = 0U;
    if (cp_platform_list_matching(parent, CP_DECISION_SUFFIX, history_names,
                                  (size_t)MAX_NAMES, &count) != CP_SCAN_OK) {
        return true;
    }
    for (size_t i = 0U; i < count; ++i) {
        if (same_start(name, history_names[i])) {
            return true;
        }
    }
    return false;
}

/* A directory that cannot be examined can have an approval. */
static bool has_history(const char *path)
{
    char directory[CP_PATH_CAP];
    return (bool)(!cp_decision_directory(path, directory)
        || cp_platform_entry_kind(directory) != CP_ENTRY_NONE);
}

static bool add_found(const char *path, FileKind kind, bool can_return,
                      CpReviewFound files[CP_REVIEW_MAX_FILES], size_t *count)
{
    const char *problem = "";
    if (kind == FILE_UNREADABLE) {
        problem = "unreadable_review";
    } else if (kind == FILE_INVALID) {
        problem = "invalid_review";
    } else if (kind == FILE_BAD_NAME) {
        problem = "invalid_path";
    }
    if (*count >= (size_t)CP_REVIEW_MAX_FILES) {
        return false;
    }
    CpReviewFound *found = &files[*count];
    *count += 1U;
    found->can_return = can_return;
    return (bool)(cp_copy(found->path, sizeof found->path, path)
        && cp_copy(found->problem, sizeof found->problem, problem));
}

/* It is in the list only when its directory can be there. */
static bool add_bad_name(const char *parent, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                         CpReviewFound files[CP_REVIEW_MAX_FILES],
                         size_t *count)
{
    char path[CP_PATH_CAP];
    char shown[CP_NAME_CAP];
    shown_name(name, shown);
    return (bool)(!has_listed_history(parent, name)
        || ((cp_path_join(path, parent, shown)
             || cp_copy(path, sizeof path, shown))
            && add_found(path, FILE_BAD_NAME, true, files, count)));
}

/* Add the file with this number if its turn is in this pass. */
static bool find_one(const char *parent, const char *project, size_t at, // NOLINT(bugprone-easily-swappable-parameters)
                     FindPass pass, CpReviewFound files[CP_REVIEW_MAX_FILES],
                     size_t *count)
{
    char path[CP_PATH_CAP];
    const char *name = review_names[at];
    /* Windows can give two files the same name. */
    const FileKind kind = !cp_path_join(path, parent, name)
        || (at > 0U && cp_text_is(name, review_names[at - 1U]))
        ? FILE_BAD_NAME : file_kind(parent, path, project);
    if (kind == FILE_OTHER || (kind == FILE_OF_PROJECT) != (pass == PASS_PROJECT)) {
        return true;
    }
    if (kind == FILE_OF_PROJECT) {
        return add_found(path, kind, false, files, count);
    }
    if (kind == FILE_BAD_NAME) {
        return (bool)(pass != PASS_HISTORY
                      || add_bad_name(parent, name, files, count));
    }
    const bool history = has_history(path);
    if (history != (pass == PASS_HISTORY)) {
        return true;
    }
    return (bool)(add_found(path, kind, history, files, count) || !history);
}

bool cp_review_find(const char *project,
                    CpReviewFound files[CP_REVIEW_MAX_FILES], size_t *count,
                    CpError *error)
{
    char parent[CP_PATH_CAP];
    char base[CP_NAME_CAP];
    size_t listed = 0U;
    if (project == NULL || files == NULL || count == NULL || error == NULL) {
        return false;
    }
    *count = 0U;
    if (!cp_path_split_parent(parent, base, project)
        || cp_platform_list_matching(parent, CP_REVIEW_SUFFIX, review_names,
                                     (size_t)MAX_NAMES, &listed)
           != CP_SCAN_OK) {
        return refuse(error, "unreadable_directory",
            "The directory of the project cannot be searched for reviews. It can have 1024 files '*.review.json', each with a name shorter than 128 bytes.",
            NULL);
    }
    for (size_t i = 0U; i < (size_t)PASSES * listed; ++i) {
        if (!find_one(parent, project, i % listed, (FindPass)(i / listed),
                      files, count)) {
            return refuse(error, "limit_exceeded",
                "The project has more than 16 reviews, or files with a history that are not reviews.",
                NULL);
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
    if (file == NULL || error == NULL) {
        return false;
    }
    if (!cp_decision_directory(file, directory)) {
        return refuse(error, "invalid_path",
                      "The review file must have the name <name>.review.json.",
                      NULL);
    }
    if (!read_decisions(directory, error)) {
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
