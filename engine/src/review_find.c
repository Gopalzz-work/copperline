#include "inspect.h"
#include "review_internal.h"
#include "text.h"

/* The reviews of a project, and the reopening of their decisions. */

enum {
    /* The directory of the user can have many other files. */
    MAX_NAMES = 1024,
    /* The different items and rows in one history. */
    MAX_TARGETS = 4096
};

static bool refuse(CpError *error, const char *reason, const char *message, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *name)
{
    return cp_review_refuse(error, reason, message, name);
}

static bool is_review_name(const char *name)
{
    static const char suffix[] = CP_REVIEW_SUFFIX;
    const size_t tail = sizeof suffix - 1U;
    size_t length = 0U;
    while (name[length] != '\0') {
        length++;
    }
    return (bool)(length > tail && cp_text_is(&name[length - tail], suffix));
}

/* True when the text names this project directory. A file that is not JSON can
 * name each project, so it is an error. */
static bool names_project(const char *parent, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *project, bool *found, CpError *error)
{
    static char text[CP_REVIEW_MAX_BYTES + 1]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    char name[CP_NAME_CAP];
    char named[CP_PATH_CAP];
    size_t length = 0U;
    if (cp_project_read_bounded(parent, path, text, (size_t)CP_REVIEW_MAX_BYTES,
                                &length) != CP_READ_OK
        || !cp_review_parse_project(text, length, name)) {
        return refuse(error, "invalid_review",
            "A review file next to the project cannot be read, so its decisions cannot be reopened.",
            path);
    }
    *found = (bool)(cp_is_relative_name(name)
                    && cp_path_join(named, parent, name)
                    && cp_platform_paths_equal(named, project));
    return true;
}

bool cp_review_find(const char *project,
                    char files[CP_REVIEW_MAX_FILES][CP_PATH_CAP], size_t *count,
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
        || cp_platform_list_names(parent, names, (size_t)MAX_NAMES, &listed)
           != CP_SCAN_OK) {
        return refuse(error, "unreadable_directory",
            "The directory of the project cannot be searched for reviews. It can have 1024 names, each shorter than 128 bytes.",
            NULL);
    }
    for (size_t i = 0U; i < listed; ++i) {
        bool found = false;
        /* The decisions of a review behind a link are at the place of the
         * file, and its project is there too. */
        if (!is_review_name(names[i])
            || !cp_path_join(path, parent, names[i])
            || cp_platform_entry_kind(path) != CP_ENTRY_FILE) {
            continue;
        }
        if (!names_project(parent, path, project, &found, error)) {
            return false;
        }
        if (found && *count >= (size_t)CP_REVIEW_MAX_FILES) {
            return refuse(error, "limit_exceeded",
                          "The project has more than 16 reviews.", NULL);
        }
        if (found) {
            (void)cp_copy(files[*count], CP_PATH_CAP, path);
            *count += 1U;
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

static bool add_records(const char *directory, Targets *t, CpError *error)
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
            reopening.target_count = 0U;
        }
    }
    return good;
}

bool cp_review_reopen_all(const char *file, const char *reason, CpError *error)
{
    char directory[CP_PATH_CAP];
    if (file == NULL || reason == NULL || error == NULL
        || !cp_decision_directory(file, directory)) {
        return false;
    }
    if (!cp_decision_log_read(directory, NULL, &log_work, error)) {
        return false;
    }
    if (log_work.damaged) {
        return refuse(error, "history_damaged",
            "The decision history is damaged, so its decisions cannot be reopened.",
            log_work.problem);
    }
    if (log_work.count == 0U) {
        return true;
    }
    if (!list_targets(&log_work, &target_work)) {
        return refuse(error, "limit_exceeded",
            "The decision history has too many different items and results.",
            NULL);
    }
    if (!start_record(file, reason, &reopening)) {
        cp_error_set(error, CP_STATUS_INTERNAL, "internal", "internal",
                     "A reopening cannot be made.",
                     "Check the clock of this computer.");
        return false;
    }
    return add_records(directory, &target_work, error);
}
