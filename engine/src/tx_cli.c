#include "tx_cli.h"
#include "command_text.h"
#include "json_write.h"
#include "project_tx.h"
#include "review.h"
#include "text.h"
#include "tx_journal.h"
#include "tx_run.h"

enum {
    NEXT_CAP = CP_PATH_CAP * 4 + 256,
    /* Reports of a project that another process changes at the same time. */
    MAX_REPORTS = 8
};

typedef struct {
    const char *input;
    const char *checkpoint;
    const char *digest;
    const char *problem;
    bool help;
} Arguments;

/* A review next to the project, and what the recovery did with its decisions. */
typedef struct {
    /* Empty when the directory cannot be searched. */
    char file[CP_NAME_CAP];
    bool open;
    size_t records;
    /* The text of the new records, or why there is none. */
    char reason[CP_ERROR_CAP];
} Reopened;

typedef struct {
    char project[CP_PATH_CAP];
    char summary[CP_SUMMARY_CAP];
    char next[NEXT_CAP];
    CpTxView view;
    bool have_view;
    CpTxCheckpoint checkpoints[CP_TX_MAX_CHECKPOINTS];
    size_t checkpoint_count;
    /* The list could not be read, so an empty list would not be true. */
    bool list_unknown;
    /* The second list of a report. */
    CpTxCheckpoint later[CP_TX_MAX_CHECKPOINTS];
    size_t later_count;
    CpError list_error;
    CpError locate_error;
    Reopened reviews[CP_REVIEW_MAX_FILES + 1];
    size_t review_count;
    /* The recovery started, so an old approval can be for the files again. */
    bool started;
    CpError error;
    CpStatus status;
} Report;

/* Too large for the stack. One process runs one command. */
static Report report; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static const char *const usage =
    "Usage: copperline tx <project> [--checkpoint <name>] [--recover <digest>]";

static const char *const help_text =
    "\nShow the open transaction of a project and its checkpoints. An open\n"
    "transaction is a change that was interrupted. The report shows where each file\n"
    "is and what a recovery does with it. This changes nothing.\n"
    "  --checkpoint NAME  Show the undo of a finished change, for example 0001.\n"
    "  --recover DIGEST   Put the old files back. DIGEST is that of the report.\n"
    "A file that another program changed stays as it is. A recovery does not\n"
    "restore an approval: it first reopens each decision in the reviews next to the\n"
    "project. If that is not possible, the undo of a finished change does not start.\n"
    "Review and confirm the project again.\n"
    "Exits: 0 success, 1 internal error, 2 invalid input, 3 a file needs a review\n"
    "       or a transaction is open, or an undo cannot reopen a review, or another\n"
    "       Copperline command changes the project now (transaction_busy),\n"
    "       4 the digest is not current.\n";

/* Arguments */

static bool value_ok(const char *value)
{
    size_t length = 0U;
    while (length < (size_t)CP_PATH_CAP && value[length] != '\0') {
        length++;
    }
    return (bool)(length > 0U && length < (size_t)CP_PATH_CAP
                  && value[0] != '-' && cp_platform_path_ok(value));
}

/* Return the index of the last argument that was used. */
static int read_argument(int argc, char **argv, int index, Arguments *a)
{
    const char *arg = argv[index];
    const char **slot = NULL;
    if (cp_text_is(arg, "--help") || cp_text_is(arg, "-h")) {
        a->help = true;
        return index;
    }
    if (arg[0] != '-') {
        a->problem = a->input != NULL || !value_ok(arg)
            ? "Provide exactly one project path." : NULL;
        a->input = arg;
        return index;
    }
    if (cp_text_is(arg, "--checkpoint")) {
        slot = &a->checkpoint;
    } else if (cp_text_is(arg, "--recover")) {
        slot = &a->digest;
    }
    if (slot == NULL || *slot != NULL || index + 1 >= argc
        || !value_ok(argv[index + 1])) {
        a->problem = "Unknown or repeated option, or an option without a value.";
        return index;
    }
    *slot = argv[index + 1];
    return index + 1;
}

/* Project */

static bool has_suffix(const char *text, const char *suffix) // NOLINT(bugprone-easily-swappable-parameters)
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

/* The canonical directory of the project. An interruption can leave the project
 * without the file that the user names. */
static bool find_directory(const char *input, char out[CP_PATH_CAP])
{
    char path[CP_PATH_CAP];
    char local[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    CpText text;
    if (cp_platform_canonical(path, input)
        && cp_platform_path_kind(path) == CP_FS_DIR) {
        return cp_copy(out, CP_PATH_CAP, path);
    }
    if (!has_suffix(input, ".kicad_pro") && !has_suffix(input, ".kicad_sch")) {
        return false;
    }
    /* A name without a directory is in the working directory. */
    cp_text_init(&text, local, sizeof local);
    cp_text_add(&text, "./");
    cp_text_add(&text, input);
    return (bool)((cp_path_split_parent(path, name, input)
                   || (!text.failed && cp_path_split_parent(path, name, local)))
                  && cp_platform_canonical(out, path));
}

static bool read_list(CpError *error)
{
    report.list_unknown = (bool)!cp_tx_checkpoints(report.project,
        report.checkpoints, &report.checkpoint_count, error);
    return (bool)!report.list_unknown;
}

static bool read_later_list(void)
{
    return cp_tx_checkpoints(report.project, report.later, &report.later_count,
                             &report.list_error);
}

/* A transaction gets its number, or an undo takes it away, between the two looks.
 * The second pair of looks finds it then. False when the list cannot be read. */
static bool find_transaction(bool *any)
{
    *any = false;
    for (unsigned i = 0U; i < 2U && !*any; ++i) {
        *any = cp_tx_is_pending(report.project);
        if (!*any && !read_list(&report.error)) {
            return false;
        }
        *any = (bool)(*any || report.checkpoint_count > 0U);
    }
    return true;
}

static bool find_project(const char *input, CpContext *context)
{
    const bool found = find_directory(input, report.project);
    bool any = false;
    if (found && !find_transaction(&any)) {
        return false;
    }
    if (any) {
        return true;
    }
    /* Without a transaction, the path must be that of a complete project. */
    if (cp_project_locate(context, input, &report.locate_error)) {
        return cp_copy(report.project, sizeof report.project,
                       context->root_dir);
    }
    /* The first change of the project can start after the look for it, and its
     * files are then not in the project. */
    if (found && !find_transaction(&any)) {
        return false;
    }
    if (!any) {
        report.error = report.locate_error;
    }
    return any;
}

/* Next command */

static void set_next(const Arguments *a, const char *checkpoint, // NOLINT(bugprone-easily-swappable-parameters)
                     const char *digest)
{
    CpText text;
    cp_text_init(&text, report.next, sizeof report.next);
    cp_text_add(&text, "copperline tx");
    cp_command_argument(&text, a->input);
    cp_command_option(&text, "--checkpoint", checkpoint);
    cp_command_option(&text, "--recover", digest);
}

/* Commands */

static void set_summary(const char *first, size_t number, const char *last) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpText text;
    cp_text_init(&text, report.summary, sizeof report.summary);
    cp_text_add(&text, first);
    cp_text_uint(&text, (unsigned long long)number);
    cp_text_add(&text, last);
}

static bool same_directory(const CpDirIdentity *left,
                           const CpDirIdentity *right)
{
    return (bool)(left->part1 == right->part1 && left->part2 == right->part2);
}

static bool same_lists(void)
{
    bool same = (bool)(report.checkpoint_count == report.later_count);
    for (size_t i = 0U; i < report.checkpoint_count && same; ++i) {
        const CpTxCheckpoint *left = &report.checkpoints[i];
        const CpTxCheckpoint *right = &report.later[i];
        same = (bool)(cp_text_is(left->name, right->name)
                      && cp_text_is(left->state, right->state)
                      && cp_text_is(left->kind, right->kind)
                      && left->files == right->files
                      && same_directory(&left->directory, &right->directory));
    }
    return same;
}

/* The transaction of the view has one name: an open one is not in the list, and
 * a checkpoint is there with its name. A transaction that is not found has no
 * name at all. */
static bool view_fits(const char *target, bool pending)
{
    const CpTxView *view = &report.view;
    bool named = (bool)(pending && cp_text_is(target, "pending"));
    if (!report.have_view
        && !cp_text_is(report.error.reason, "no_transaction")) {
        return true;
    }
    for (size_t i = 0U; i < report.checkpoint_count; ++i) {
        const CpTxCheckpoint *item = &report.checkpoints[i];
        const bool here = cp_text_is(item->name, target);
        if (report.have_view
            && here != same_directory(&item->directory, &view->directory)) {
            return false;
        }
        named = (bool)(named || here);
    }
    return (bool)(named == report.have_view);
}

/* What identifies one read of a view, also one that failed. */
typedef struct {
    bool good;
    char digest[CP_SHA256_CAP];
    char facts[CP_SHA256_CAP];
    CpDirIdentity directory;
    char reason[sizeof report.error.reason];
} ViewMark;

static void read_view(const char *target, ViewMark *mark)
{
    cp_error_clear(&report.error);
    report.have_view = cp_tx_view(report.project, target, &report.view,
                                  &report.error);
    mark->good = report.have_view;
    mark->directory = report.view.directory;
    (void)cp_copy(mark->digest, sizeof mark->digest, report.view.digest);
    (void)cp_copy(mark->facts, sizeof mark->facts, report.view.facts);
    (void)cp_copy(mark->reason, sizeof mark->reason, report.error.reason);
}

static bool same_views(const ViewMark *left, const ViewMark *right)
{
    return (bool)(left->good == right->good
                  && cp_text_is(left->digest, right->digest)
                  && cp_text_is(left->facts, right->facts)
                  && cp_text_is(left->reason, right->reason)
                  && same_directory(&left->directory, &right->directory));
}

/* A report has no lock. Read all of the state, and then read all of it again in
 * the same order: the list, "pending", and the view if there is one. All first
 * reads are before all second reads. A transaction moves each file only one time
 * in each direction, so equal reads are the state between the two. stable is true
 * then. False when a list cannot be read. */
static bool read_state(const Arguments *a, bool *pending, bool *stable)
{
    const char *target = a->checkpoint == NULL ? "pending" : a->checkpoint;
    ViewMark first = {false, "", "", {0U, 0U}, ""};
    ViewMark second = {false, "", "", {0U, 0U}, ""};
    cp_error_clear(&report.error);
    report.have_view = false;
    if (!read_list(&report.error)) {
        return false;
    }
    *pending = cp_tx_is_pending(report.project);
    const bool wanted = (bool)(*pending || a->checkpoint != NULL);
    if (wanted) {
        read_view(target, &first);
    }
    if (!read_later_list()) {
        report.error = report.list_error;
        report.list_unknown = true;
        return false;
    }
    *stable = (bool)(cp_tx_is_pending(report.project) == *pending
                     && same_lists());
    if (wanted && *stable) {
        read_view(target, &second);
        *stable = (bool)(same_views(&first, &second)
                         && view_fits(target, *pending));
    }
    return true;
}

static bool read_stable_state(const Arguments *a, bool *pending)
{
    bool stable = false;
    bool good = true;
    for (unsigned i = 0U; i < (unsigned)MAX_REPORTS && good && !stable; ++i) {
        good = read_state(a, pending, &stable);
    }
    if (good && !stable) {
        report.list_unknown = true;
        cp_error_clear(&report.error);
        good = cp_tx_refuse_busy(&report.error);
    }
    report.have_view = (bool)(report.have_view && good);
    return (bool)(good && report.error.status == CP_STATUS_OK);
}

static bool show(const Arguments *a)
{
    const CpTxView *view = &report.view;
    bool pending = false;
    if (!read_stable_state(a, &pending)) {
        return false;
    }
    if (!report.have_view) {
        set_summary("No transaction is open. Checkpoints: ",
                    report.checkpoint_count, ".");
        return true;
    }
    if (pending && !cp_text_is(view->name, "pending")) {
        set_summary("A transaction is open. Recover it before the undo of a checkpoint. Checkpoints: ",
                    report.checkpoint_count, ".");
        set_next(a, NULL, NULL);
        return true;
    }
    if (!pending && cp_text_is(view->state, "restored")) {
        set_summary("The old files of this checkpoint are already back. Files: ",
                    view->plan.count, ".");
        return true;
    }
    set_summary(pending
        ? "A change is not complete. If no other Copperline command runs, it was interrupted, and a recovery puts the old files back. Files that stay for a review: "
        : "An undo puts the old files of this checkpoint back. Files that stay for a review: ",
        view->unknown, ".");
    set_next(a, pending ? NULL : view->name, view->digest);
    return true;
}

/* Approvals */

/* The reason of each new record names the transaction. */
static void set_reason(const CpTxView *view, char out[CP_ERROR_CAP])
{
    CpText text;
    cp_text_init(&text, out, CP_ERROR_CAP);
    if (cp_tx_number(view->name) > 0U) {
        cp_text_add(&text, "The undo of checkpoint ");
        cp_text_add(&text, view->name);
    } else {
        cp_text_add(&text, "The recovery of the interrupted transaction");
    }
    cp_text_add(&text, " puts the old files back. Its change has the kind ");
    cp_text_add(&text, view->plan.kind);
    cp_text_add(&text, " and the preview ");
    cp_text_add(&text, view->plan.preview);
    cp_text_char(&text, '.');
}

/* reason is the text of the new records, or why there is none. */
static void note_review(const char *path, bool open, size_t records, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *reason)
{
    Reopened *item = &report.reviews[report.review_count];
    cp_zero_bytes(item, sizeof *item);
    if (path != NULL && cp_path_basename(item->file, path) != CP_PATH_NAME_OK) {
        item->file[0] = '\0';
    }
    item->open = open;
    item->records = records;
    (void)cp_copy(item->reason, sizeof item->reason, reason);
    report.review_count++;
}

/* What a person can do first. The last step is always possible. */
static void add_repair(const CpError *cause, CpText *text)
{
    static const struct {
        const char *reason;
        const char *step;
    } steps[] = {
        {"history_damaged", "Repair the '.decisions' directory: put missing or changed records back, and move each other file out of it. 'copperline review' names the first file with a problem."},
        {"invalid_review", "Correct the review file. Its project must be a directory next to it. 'copperline review' shows other problems."},
        {"invalid_path", "The name has a character that Copperline cannot use, shown as '?'. Give the review file and its '.decisions' directory their earlier name. Each record has it in the member 'review'."},
        {"unreadable_review", "Make the review file readable. It can have 256 KiB."},
        {"limit_exceeded", "The history has no place for another record."}};
    const char *step = cause->recovery;
    for (size_t i = 0U; i < sizeof steps / sizeof steps[0]; ++i) {
        if (cp_text_is(cause->reason, steps[i].reason)) {
            step = steps[i].step;
        }
    }
    cp_text_add(text, step);
    cp_text_add(text, " If this is not possible, move the review file and its '.decisions' directory together to another place, and keep them. Then run the undo again.");
}

/* The undo of a finished change can wait. path is NULL when the directory cannot
 * be searched. */
static bool refuse_undo(const char *path, const CpError *cause, CpError *error)
{
    char message[CP_ERROR_CAP];
    char recovery[CP_ERROR_CAP];
    char name[CP_NAME_CAP];
    CpText text;
    CpText next;
    cp_text_init(&text, message, sizeof message);
    cp_text_init(&next, recovery, sizeof recovery);
    cp_text_add(&text, "The undo did not start, because an old approval could then apply again. No file of the project changed. The decisions of a review cannot be reopened (");
    cp_text_add(&text, cause->reason[0] == '\0' ? "internal" : cause->reason);
    cp_text_add(&text, "). ");
    if (path == NULL) {
        cp_text_add(&next, "Move reviews of other projects and files that are not reviews out of the directory of the project. It can have 1024 files '*.review.json', each with a name shorter than 128 bytes, and 16 of them for this project or with a problem and a '.decisions' directory. Then run the undo again.");
    } else {
        add_repair(cause, &next);
        if (cp_path_basename(name, path) == CP_PATH_NAME_OK) {
            cp_text_add(&text, "Name: ");
            cp_text_add(&text, name);
        }
    }
    cp_error_set(error, CP_STATUS_GATE, "gate", "approval_not_reopened",
        text.failed ? "The undo did not start, because the decisions of a review cannot be reopened."
                    : message,
        next.failed ? "Move the review file and its '.decisions' directory together to another place, and keep them. Then run the undo again."
                    : recovery);
    return false;
}

/* Find each reason to refuse the undo that needs no write, so that a refused undo
 * normally adds no record. */
static bool check_undo(const CpReviewFound *files, size_t count,
                       const CpError *search, CpError *error)
{
    if (search->status != CP_STATUS_OK) {
        note_review(NULL, false, 0U, search->reason);
        return refuse_undo(NULL, search, error);
    }
    for (size_t i = 0U; i < count; ++i) {
        CpError problem;
        cp_error_clear(&problem);
        (void)cp_copy(problem.reason, sizeof problem.reason, files[i].problem);
        if (files[i].problem[0] == '\0'
                ? !cp_review_can_reopen(files[i].path, &problem)
                : files[i].can_return) {
            note_review(files[i].path, false, 0U, problem.reason);
            return refuse_undo(files[i].path, &problem, error);
        }
    }
    return true;
}

/* Without the reopening, the old files would have their old approval again. */
static bool reopen_review(const CpReviewFound *found, const char *reason,
                          CpError *error)
{
    CpReviewReopening result = {0U, 0U};
    if (found->problem[0] != '\0') {
        note_review(found->path, false, 0U, found->problem);
        return true;
    }
    const bool open = cp_review_reopen_all(found->path, reason, &result, error);
    if (!open && error->status == CP_STATUS_OK) {
        cp_error_set(error, CP_STATUS_INTERNAL, "internal", "internal",
                     "The decisions cannot be reopened.",
                     "Run the command again.");
    }
    /* A review without a decision has nothing to reopen. */
    if (!open || result.earlier > 0U) {
        note_review(found->path, open, result.added,
                    open ? reason : error->reason);
    }
    return open;
}

/* An interrupted change must always have a way back, so there the report names
 * each review that is not open. The undo of a finished change stops before its
 * first step. */
static bool reopen_reviews(void *context, const CpTxView *view, CpError *error)
{
    static CpReviewFound files[CP_REVIEW_MAX_FILES]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    const bool undo = (bool)(cp_tx_number(view->name) > 0U);
    char reason[CP_ERROR_CAP];
    size_t count = 0U;
    CpError search;
    (void)context;
    cp_error_clear(&search);
    set_reason(view, reason);
    const bool complete = cp_review_find(report.project, files, &count,
                                         &search);
    if (undo && !check_undo(files, count, &search, error)) {
        return false;
    }
    for (size_t i = 0U; i < count; ++i) {
        CpError problem;
        cp_error_clear(&problem);
        if (!reopen_review(&files[i], reason, &problem) && undo) {
            return refuse_undo(files[i].path, &problem, error);
        }
    }
    if (!complete) {
        note_review(NULL, false, 0U, search.reason);
    }
    report.started = true;
    return true;
}

static void add_unopened(void)
{
    size_t count = 0U;
    for (size_t i = 0U; i < report.review_count; ++i) {
        count += report.reviews[i].open ? 0U : 1U;
    }
    if (count > 0U) {
        CpText text;
        char line[CP_SUMMARY_CAP];
        cp_text_init(&text, line, sizeof line);
        cp_text_add(&text, " The decisions of some reviews could not be reopened, so an old approval can apply again. A person must examine approvals_not_reopened. Reviews: ");
        cp_text_uint(&text, (unsigned long long)count);
        cp_text_char(&text, '.');
        (void)cp_append(report.summary, sizeof report.summary, line);
    }
}

/* The list after a recovery, without the lock. Two equal lists are the state of
 * one moment. */
static bool read_stable_list(void)
{
    bool stable = false;
    bool good = true;
    for (unsigned i = 0U; i < (unsigned)MAX_REPORTS && good && !stable; ++i) {
        good = (bool)(read_list(&report.list_error) && read_later_list());
        stable = (bool)(good && same_lists());
    }
    report.list_unknown = (bool)!stable;
    return stable;
}

/* The recovery is done, also if another process changes the list now. */
static void add_unlisted(const Arguments *a)
{
    (void)cp_append(report.summary, sizeof report.summary,
        " The recovery is complete, but the list of the checkpoints could not be read after it.");
    if (report.next[0] == '\0') {
        set_next(a, NULL, NULL);
    }
}

static bool recover(const Arguments *a)
{
    const CpTxNotice notice = {reopen_reviews, NULL};
    CpTxView *view = &report.view;
    const bool good = cp_tx_recover(report.project, a->checkpoint, a->digest,
                                    &notice, view, &report.error);
    report.have_view = (bool)(view->name[0] != '\0');
    /* The first list is from the time before the recovery. */
    const bool listed = read_stable_list();
    if (!good) {
        set_next(a, a->checkpoint, NULL);
        if (cp_tx_is_pending(report.project)) {
            set_next(a, NULL, NULL);
        }
        return false;
    }
    if (view->unknown > 0U) {
        report.status = CP_STATUS_GATE;
        set_summary("The old files are back, but some files have other bytes than the transaction knows. They stay as they are. Files for a review: ",
                    view->unknown, ".");
        set_next(a, view->name, NULL);
    } else {
        set_summary("The project has its old files again. Review and confirm it again before you use it. Files: ",
                    view->plan.count, ".");
    }
    if (!listed) {
        add_unlisted(a);
    }
    return true;
}

/* Report */

static const char *place_name(CpTxPlace place)
{
    static const char *const names[] = {"before", "moved", "after",
                                        "unknown"};
    return names[place];
}

/* What a recovery does with the file. */
static const char *recovery_name(const CpTxEntry *entry, CpTxPlace place)
{
    if (place == CP_TX_AT_UNKNOWN) {
        return "leave_for_review";
    }
    if (place == CP_TX_AT_BEFORE) {
        return "none";
    }
    if (place == CP_TX_AT_MOVED || entry->action == CP_TX_DELETE) {
        return "restore_old_file";
    }
    return entry->action == CP_TX_CREATE ? "remove_new_file"
                                         : "replace_with_old_file";
}

static void write_view(CpJsonWriter *w)
{
    const CpTxView *view = &report.view;
    if (!report.have_view) {
        cp_json_write_null(w, "transaction");
        return;
    }
    cp_json_write_object(w, "transaction");
    cp_json_write_text(w, "name", view->name);
    cp_json_write_text(w, "state", view->state);
    cp_json_write_text(w, "kind", view->plan.kind);
    cp_json_write_text(w, "preview", view->plan.preview);
    cp_json_write_text(w, "digest", view->digest);
    cp_json_write_uint(w, "unknown", view->unknown);
    cp_json_write_array(w, "files");
    for (size_t i = 0U; i < view->plan.count; ++i) {
        const CpTxEntry *entry = &view->plan.entries[i];
        /* The name of the file in the directories before and after. */
        char stored[CP_TX_NAME_CAP];
        cp_tx_entry_name(i, stored);
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "path", entry->path);
        cp_json_write_text(w, "action", cp_tx_action_name(entry->action));
        cp_json_write_text(w, "place", place_name(view->places[i]));
        cp_json_write_text(w, "recovery",
                           recovery_name(entry, view->places[i]));
        cp_json_write_text(w, "stored_as", stored);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

static void write_checkpoints(CpJsonWriter *w)
{
    if (report.list_unknown) {
        cp_json_write_null(w, "checkpoints");
        return;
    }
    cp_json_write_array(w, "checkpoints");
    for (size_t i = 0U; i < report.checkpoint_count; ++i) {
        const CpTxCheckpoint *item = &report.checkpoints[i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "name", item->name);
        cp_json_write_text(w, "state", item->state);
        cp_json_write_optional(w, "kind", item->kind);
        cp_json_write_uint(w, "files", item->files);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_reviews(CpJsonWriter *w, bool open)
{
    cp_json_write_array(w, open ? "approvals_reopened"
                                : "approvals_not_reopened");
    for (size_t i = 0U; i < report.review_count; ++i) {
        const Reopened *item = &report.reviews[i];
        if (item->open != open) {
            continue;
        }
        cp_json_write_object(w, NULL);
        cp_json_write_optional(w, "file", item->file);
        cp_json_write_text(w, "reason", item->reason);
        cp_json_write_uint(w, "new_records", item->records);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
}

static void write_error(CpJsonWriter *w, const CpError *error)
{
    if (error->status == CP_STATUS_OK) {
        cp_json_write_null(w, "error");
        return;
    }
    cp_json_write_object(w, "error");
    cp_json_write_text(w, "category", error->category);
    cp_json_write_uint(w, "code", (unsigned long long)error->status);
    cp_json_write_text(w, "reason", error->reason);
    cp_json_write_text(w, "message", error->message);
    cp_json_write_text(w, "recovery", error->recovery);
    cp_json_write_end(w);
}

static int write_report(const Arguments *a, FILE *out)
{
    CpJsonWriter w;
    if (report.error.status != CP_STATUS_OK) {
        report.status = report.error.status;
        (void)cp_copy(report.summary, sizeof report.summary,
                      report.error.message);
    }
    if (report.started) {
        add_unopened();
    }
    cp_json_write_init(&w, out);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", "copperline.tx.v1");
    cp_json_write_text(&w, "operation", a->digest != NULL ? "tx_recover"
                                                          : "tx_status");
    cp_json_write_bool(&w, "ok", (bool)(report.status == CP_STATUS_OK));
    cp_json_write_text(&w, "summary", report.summary);
    cp_json_write_optional(&w, "next", report.next);
    cp_json_write_optional(&w, "project", report.project);
    cp_json_write_bool(&w, "approvals_restored", false);
    write_reviews(&w, true);
    write_reviews(&w, false);
    write_view(&w);
    write_checkpoints(&w);
    write_error(&w, &report.error);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w) && fflush(out) == 0
        ? (int)report.status : (int)CP_STATUS_INTERNAL;
}

int cp_tx_cli_run(int argc, char **argv, CpContext *context, FILE *out)
{
    Arguments a = {NULL, NULL, NULL, NULL, false};
    if (argc < 2 || argv == NULL || context == NULL || out == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    cp_zero_bytes(&report, sizeof report);
    for (int i = 2; i < argc && a.problem == NULL && !a.help; ++i) {
        i = read_argument(argc, argv, i, &a);
    }
    if (a.help) {
        return fputs(usage, out) == EOF || fputs(help_text, out) == EOF
            || fflush(out) != 0 ? (int)CP_STATUS_INTERNAL : (int)CP_STATUS_OK;
    }
    if (a.problem == NULL && a.input == NULL) {
        a.problem = "A project path is required.";
    }
    if (a.problem != NULL) {
        cp_error_set(&report.error, CP_STATUS_INPUT, "invalid_input", "usage",
                     a.problem, usage);
        return write_report(&a, out);
    }
    const bool good = (bool)(find_project(a.input, context)
                             && (a.digest != NULL ? recover(&a) : show(&a)));
    if (!good && report.error.status == CP_STATUS_OK) {
        cp_error_set(&report.error, CP_STATUS_INTERNAL, "internal", "internal",
                     "The transaction cannot be read.",
                     "Run the command again.");
    }
    return write_report(&a, out);
}

#ifdef COPPERLINE_TEST_FAULTS
int cp_tx_cli_test_apply(int argc, char **argv, FILE *out)
{
    static CpProjectFiles before; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static CpProjectFiles after; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static CpTxPlan plan; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    char content[CP_PATH_CAP];
    char checkpoint[CP_TX_NAME_CAP] = {0};
    CpError error;
    CpJsonWriter w;
    cp_error_clear(&error);
    if (argc != 4 || !cp_platform_canonical(report.project, argv[2])
        || !cp_platform_canonical(content, argv[3])) {
        return (int)CP_STATUS_INPUT;
    }
    const bool good = (bool)(cp_project_files_read(report.project, &before,
                                                   &error)
        && cp_project_files_read(content, &after, &error)
        && cp_tx_plan(&before, &after, &plan, &error)
        && cp_copy(plan.kind, sizeof plan.kind, "test")
        && cp_copy(plan.preview, sizeof plan.preview, after.digest)
        && cp_tx_apply(report.project, content, &plan, checkpoint, &error));
    cp_json_write_init(&w, out);
    cp_json_write_object(&w, NULL);
    cp_json_write_bool(&w, "ok", good);
    cp_json_write_optional(&w, "checkpoint", checkpoint);
    write_error(&w, &error);
    cp_json_write_end(&w);
    return cp_json_write_finish(&w) && fflush(out) == 0
        ? (int)error.status : (int)CP_STATUS_INTERNAL;
}
#endif
