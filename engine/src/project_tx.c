#include "project_tx.h"
#include "text.h"
#include "tx_run.h"

enum {
    MAX_PREPARED = 9,
    /* Reads of a transaction that another process renames at the same time. */
    MAX_READS = 8
};

/* Too large for the stack. The engine has one thread. */
static CpTxRun tx_run; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpProjectFiles current; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpProjectFiles proposed; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static const char *const look = "Run 'copperline tx <project>' to see the transaction, and follow its next step.";
static const char *const renew = "Make a new preview of the current project, review it, and use its digest.";

static const char *category_of(CpStatus status)
{
    if (status == CP_STATUS_SCOPE) {
        return "stale_preview";
    }
    if (status == CP_STATUS_GATE) {
        return "open_transaction";
    }
    return status == CP_STATUS_INPUT ? "invalid_input" : "io_error";
}

static bool refuse(CpError *error, CpStatus status, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *message, const char *recovery)
{
    cp_error_set(error, status, category_of(status), reason, message, recovery);
    return false;
}

/* Plan */

static bool add_entry(CpTxPlan *plan, CpTxAction action, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *before, const char *after)
{
    if (plan->count >= (size_t)CP_TX_MAX_ENTRIES) {
        return false;
    }
    CpTxEntry *entry = &plan->entries[plan->count];
    cp_zero_bytes(entry, sizeof *entry);
    entry->action = action;
    plan->count++;
    return (bool)(cp_copy(entry->path, sizeof entry->path, path)
                  && cp_copy(entry->before, sizeof entry->before, before)
                  && cp_copy(entry->after, sizeof entry->after, after));
}

bool cp_tx_plan(const CpProjectFiles *before, const CpProjectFiles *after,
                CpTxPlan *plan, CpError *error)
{
    size_t left = 0U;
    size_t right = 0U;
    bool good = true;
    if (before == NULL || after == NULL || plan == NULL || error == NULL) {
        return false;
    }
    plan->count = 0U;
    good = cp_copy(plan->base, sizeof plan->base, before->digest);
    /* Both lists are in order, so one pass finds each difference. */
    while (good && (left < before->count || right < after->count)) {
        int order = left < before->count ? -1 : 1;
        if (left < before->count && right < after->count) {
            order = cp_string_compare(before->names[left],
                                      after->names[right]);
        }
        if (order < 0) {
            good = add_entry(plan, CP_TX_DELETE, before->names[left],
                             before->hashes[left], "");
        } else if (order > 0) {
            good = add_entry(plan, CP_TX_CREATE, after->names[right], "",
                             after->hashes[right]);
        } else if (!cp_text_is(before->hashes[left], after->hashes[right])) {
            good = add_entry(plan, CP_TX_REPLACE, before->names[left],
                             before->hashes[left], after->hashes[right]);
        }
        left += order <= 0 ? 1U : 0U;
        right += order >= 0 ? 1U : 0U;
    }
    return (bool)(good || refuse(error, CP_STATUS_INPUT, "limit_exceeded",
        "The change has more files than one transaction can have.",
        "Divide the change into smaller changes."));
}

/* Checks before the first change */

static bool read_current(const char *project, CpError *error)
{
    if (!cp_project_files_read(project, &current, error)) {
        return false;
    }
    return (bool)(current.lock[0] == '\0'
        || refuse(error, CP_STATUS_INPUT, "project_open",
            "A KiCad editor has the project open.",
            "Save and close the project in KiCad. If KiCad is closed, delete its old lock file (~*.lck). Then run the command again."));
}

/* The plan must fit the bytes that are there now, on both sides. */
static bool compare_files(const CpTxPlan *plan, CpError *error)
{
    for (size_t i = 0U; i < plan->count; ++i) {
        const CpTxEntry *entry = &plan->entries[i];
        const size_t old = cp_project_files_find(&current, entry->path);
        const size_t new = cp_project_files_find(&proposed, entry->path);
        const char *before = old < current.count ? current.hashes[old] : "";
        const char *after = new < proposed.count ? proposed.hashes[new] : "";
        if (!cp_text_is(before, entry->before)) {
            return refuse(error, CP_STATUS_SCOPE, "project_changed",
                "A file of the project changed after the preview.", renew);
        }
        if (!cp_text_is(after, entry->after)) {
            return refuse(error, CP_STATUS_SCOPE, "preview_changed",
                "A file of the preview changed after its review.", renew);
        }
    }
    return true;
}

static bool check_writable(const CpTxRun *run, CpError *error)
{
    const CpTxPlan *plan = &run->journal.plan;
    for (size_t i = 0U; i < plan->count; ++i) {
        CpTxSpot spot;
        bool good = true;
        if (plan->entries[i].action == CP_TX_CREATE) {
            continue;
        }
        good = (bool)(cp_tx_spot_open(&run->project, plan->entries[i].path,
                                      false, &spot) == CP_TX_SPOT_OK
                      && cp_platform_file_writable_at(spot.dir, spot.name));
        good = (bool)(cp_tx_spot_close(&spot) && good);
        if (!good) {
            return refuse(error, CP_STATUS_INPUT, "locked_file",
                "A file of the change is read-only, or another program keeps it open.",
                "Make the files of the project writable, close other programs that use them, and run the command again.");
        }
    }
    return true;
}

static bool add_dir(CpTxJournal *journal, const char *dir)
{
    for (size_t i = 0U; i < journal->dir_count; ++i) {
        if (cp_text_is(journal->dirs[i], dir)) {
            return true;
        }
    }
    if (journal->dir_count >= (size_t)CP_TX_MAX_DIRS
        || !cp_copy(journal->dirs[journal->dir_count],
                    sizeof journal->dirs[0], dir)) {
        return false;
    }
    journal->dir_count++;
    return true;
}

/* A directory of a new file exists, or its name is free and goes to the list. */
static bool dir_ready(CpTxRun *run, const char *dir)
{
    CpTxSpot spot;
    CpEntryKind kind = CP_ENTRY_NONE;
    const CpTxSpotResult found = cp_tx_spot_open(&run->project, dir, false,
                                                 &spot);
    if (found == CP_TX_SPOT_OK) {
        kind = cp_platform_entry_kind_at(spot.dir, spot.name);
    }
    if (!cp_tx_spot_close(&spot) || found == CP_TX_SPOT_REFUSED) {
        return false;
    }
    return (bool)(kind == CP_ENTRY_DIR
                  || (kind == CP_ENTRY_NONE && add_dir(&run->journal, dir)));
}

/* Look at each directory of one new file, from the top. */
static bool find_dirs(CpTxRun *run, const char *path)
{
    char dir[CP_SHEET_FILE_CAP] = {0};
    bool good = true;
    for (size_t i = 0U; i + 1U < sizeof dir && path[i] != '\0' && good; ++i) {
        good = (bool)(path[i] != '/' || dir_ready(run, dir));
        dir[i] = path[i];
    }
    return good;
}

static bool check_dirs(CpTxRun *run, CpError *error)
{
    const CpTxPlan *plan = &run->journal.plan;
    run->journal.dir_count = 0U;
    for (size_t i = 0U; i < plan->count; ++i) {
        if (plan->entries[i].action == CP_TX_CREATE
            && !find_dirs(run, plan->entries[i].path)) {
            return refuse(error, CP_STATUS_INPUT, "invalid_plan",
                "The directory of a new file cannot be made: the name is in use, or there are too many directories.",
                "Correct the names of the files, and make a new preview.");
        }
    }
    return true;
}

static bool refuse_unreadable(CpError *error)
{
    return refuse(error, CP_STATUS_INPUT, "unreadable_transaction",
        "The project or its directory for transactions cannot be read.",
        "Check the path and the rights. A link is not followed.");
}

static bool refuse_pending(CpError *error)
{
    return refuse(error, CP_STATUS_GATE, "transaction_pending",
        "A change of this project is not complete. It was interrupted, or another Copperline command still runs.",
        "Run 'copperline tx <project>' to see the change, and follow its next step.");
}

bool cp_tx_refuse_busy(CpError *error)
{
    return (bool)(error != NULL && refuse(error, CP_STATUS_GATE, "transaction_busy",
        "Another Copperline command changes this project now.",
        "Wait until the other command is complete, and run this command again."));
}

static bool is_open(const CpTxRun *run)
{
    return (bool)(cp_tx_run_has_state(run)
        && cp_platform_entry_kind_at(&run->state, CP_TX_PENDING)
           != CP_ENTRY_NONE);
}

/* The end of each change and recovery needs a number. */
static bool check_number(const CpTxRun *run, CpError *error)
{
    return (bool)(!cp_tx_run_has_state(run)
        || cp_tx_next_number(run, NULL, NULL) > 0U
        || refuse(error, CP_STATUS_INPUT, "limit_exceeded",
            "The project has the maximum number of checkpoints.",
            "Move old checkpoints out of '<project>.copperline', and run the command again."));
}

static bool open_checked(CpTxRun *run, const char *project, CpError *error)
{
    return cp_tx_run_open(run, project) ? check_number(run, error)
                                        : refuse_unreadable(error);
}

static bool lock_state(CpTxRun *run, CpError *error)
{
    const CpDirResult result = cp_tx_run_lock(run);
    if (result == CP_DIR_EXISTS) {
        return cp_tx_refuse_busy(error);
    }
    return (bool)(result == CP_DIR_OK
        || refuse(error, CP_STATUS_INTERNAL, "state_unavailable",
            "The directory for the transactions cannot be locked.",
            "Make '<project>.copperline' writable. The project must be on a file system with file locks. Then run the command again."));
}

static bool make_state(CpTxRun *run, CpError *error)
{
    CpDirIdentity left = {0U, 0U};
    CpDirIdentity right = {0U, 0U};
    if (!cp_tx_run_make_state(run)
        || !cp_platform_dir_identity_ref(&run->project, &left)
        || !cp_platform_dir_identity_ref(&run->state, &right)) {
        return refuse(error, CP_STATUS_INTERNAL, "state_unavailable",
            "The directory for the transactions cannot be made next to the project.",
            "Make the parent directory of the project writable, and run the command again.");
    }
    return (bool)(left.part1 == right.part1
        || refuse(error, CP_STATUS_INPUT, "different_volume",
            "The project and its parent directory are on different volumes, so files cannot move between them safely.",
            "Move the project into a directory of the same volume."));
}

/* Preparation: nothing in the project changes. */

static bool open_prepared(CpTxRun *run, const char *name)
{
    return (bool)(cp_copy(run->name, sizeof run->name, name)
        && cp_platform_dir_open_at(&run->state, name, &run->tx)
        && cp_platform_dir_identity_ref(&run->tx, &run->owned)
        && cp_tx_step()
        && cp_platform_dir_make_at(&run->tx, "before") == CP_DIR_OK
        && cp_platform_dir_make_at(&run->tx, "after") == CP_DIR_OK
        && cp_platform_dir_open_at(&run->tx, "before", &run->before)
        && cp_platform_dir_open_at(&run->tx, "after", &run->after));
}

/* CP_DIR_EXISTS: each name is in use. */
static CpDirResult take_name(const CpTxRun *run, char name[CP_TX_NAME_CAP])
{
    char next[] = "prepare-0";
    CpDirResult made = CP_DIR_EXISTS;
    for (unsigned i = 1U; i <= (unsigned)MAX_PREPARED
         && made == CP_DIR_EXISTS; ++i) {
        next[sizeof next - 2U] = (char)('0' + (int)i);
        made = cp_tx_step() ? cp_platform_dir_make_at(&run->state, next)
                            : CP_DIR_ERROR;
    }
    return cp_copy(name, CP_TX_NAME_CAP, next) ? made : CP_DIR_ERROR;
}

/* Interruptions can leave a directory at each name. They have only copies. */
static bool make_prepared(CpTxRun *run)
{
    char name[CP_TX_NAME_CAP];
    CpDirResult made = take_name(run, name);
    if (made == CP_DIR_EXISTS && cp_tx_run_discard_prepared(run) > 0U) {
        made = take_name(run, name);
    }
    return (bool)(made == CP_DIR_OK && open_prepared(run, name));
}

static bool copy_entry(CpTxRun *run, const CpDirRef *content, size_t index)
{
    const CpTxEntry *entry = &run->journal.plan.entries[index];
    char name[CP_TX_NAME_CAP];
    CpTxSpot from;
    CpTxSpot old;
    cp_tx_entry_name(index, name);
    const bool found = (bool)(cp_tx_spot_open(content, entry->path, false,
                                              &from) == CP_TX_SPOT_OK);
    const bool replaced = (bool)(cp_tx_spot_open(&run->project, entry->path,
        false, &old) == CP_TX_SPOT_OK && entry->action == CP_TX_REPLACE);
    const bool good = (bool)(found && cp_tx_step()
        && cp_tx_file_copy(&from, &run->after, name, entry->after,
                           replaced ? &old : NULL));
    const bool from_closed = cp_tx_spot_close(&from);
    return (bool)(cp_tx_spot_close(&old) && from_closed && good);
}

static bool fill_prepared(CpTxRun *run, const char *content)
{
    CpDirRef source;
    bool good = cp_platform_dir_open(&source, content);
    if (!good) {
        return false;
    }
    for (size_t i = 0U; i < run->journal.plan.count && good; ++i) {
        good = (bool)(run->journal.plan.entries[i].action == CP_TX_DELETE
                      || copy_entry(run, &source, i));
    }
    good = (bool)(good && cp_tx_step()
                  && cp_tx_journal_write(&run->tx, &run->journal)
                  && cp_platform_dir_flush(&run->after)
                  && cp_platform_dir_flush(&run->tx));
    return (bool)(cp_platform_dir_close(&source) && good);
}

/* The rename to "pending" is the start of the transaction. */
static bool prepare(CpTxRun *run, const char *content, CpError *error)
{
    if (!make_prepared(run) || !fill_prepared(run, content)
        || !cp_tx_run_publish(run, CP_TX_PENDING)) {
        if (!cp_tx_stopped() && run->name[0] != '\0') {
            (void)cp_tx_run_discard(run);
        }
        return refuse(error, CP_STATUS_INTERNAL, "prepare_failed",
            "The new files cannot be copied to the transaction. The project is not changed.",
            "Check the free space and the rights of the parent directory. Delete each directory 'prepare-<n>' in '<project>.copperline'. Then run the command again.");
    }
    return true;
}

/* Apply */

static bool swap_all(CpTxRun *run)
{
    bool good = (bool)(cp_tx_run_sync(run) && cp_tx_run_make_dirs(run));
    for (size_t i = 0U; i < run->journal.plan.count && good; ++i) {
        good = cp_tx_run_swap(run, i);
    }
    for (size_t i = 0U; i < run->journal.plan.count && good; ++i) {
        good = (bool)(cp_tx_run_place(run, i) == CP_TX_AT_AFTER);
    }
    return (bool)(good && cp_tx_run_finish(run, "applied"));
}

/* Return each file that this transaction moved. */
static bool roll_back(CpTxRun *run, CpError *error)
{
    size_t unknown = 0U;
    const bool good = (bool)(!cp_tx_stopped()
        && cp_tx_run_restore(run, &unknown)
        && cp_tx_run_finish(run, unknown > 0U ? "review" : "restored"));
    if (!good) {
        return refuse(error, CP_STATUS_INTERNAL, "recovery_required",
            "The change failed, and not all files could go back. The old files are safe in the transaction.",
            look);
    }
    if (unknown > 0U) {
        return refuse(error, CP_STATUS_INTERNAL, "review_required",
            "The change failed because a file of the project changed at the same time. That file stays as it is, and the other files are as before.",
            "Compare the file with its old bytes in the checkpoint. Run 'copperline tx <project>' to see the checkpoint.");
    }
    return refuse(error, CP_STATUS_INTERNAL, "apply_failed",
        "The change failed. All files of the project are as before.",
        "Close other programs that use the project, and run the command again.");
}

/* Another command can change the project before this one has the lock. */
static bool check_again(const CpTxRun *run, const char *project, CpError *error)
{
    if (is_open(run)) {
        return refuse_pending(error);
    }
    return (bool)(check_number(run, error) && read_current(project, error)
        && (cp_text_is(current.digest, run->journal.plan.base)
            || refuse(error, CP_STATUS_SCOPE, "project_changed",
                "A file of the project changed after the preview.", renew)));
}

static bool apply_open(CpTxRun *run, const char *project, const char *content, // NOLINT(bugprone-easily-swappable-parameters)
                       CpError *error)
{
    if (!check_dirs(run, error) || !check_writable(run, error)
        || !make_state(run, error) || !lock_state(run, error)
        || !check_again(run, project, error)
        || !prepare(run, content, error)) {
        return false;
    }
    return (bool)(swap_all(run) || roll_back(run, error));
}

bool cp_tx_apply(const char *project, const char *content,
                 const CpTxPlan *plan, char checkpoint[CP_TX_NAME_CAP],
                 CpError *error)
{
    CpTxRun *run = &tx_run;
    if (project == NULL || content == NULL || plan == NULL
        || checkpoint == NULL || error == NULL) {
        return false;
    }
    checkpoint[0] = '\0';
    if (!cp_tx_is_settled(project, error)) {
        return false;
    }
    run->journal.plan = *plan;
    run->journal.dir_count = 0U;
    if (!cp_tx_journal_ok(&run->journal)) {
        return refuse(error, CP_STATUS_INPUT, "invalid_plan",
            "The change is empty, or it has a path or a hash that is not valid.",
            "Make a new preview. Names that differ only in the case of letters are not supported.");
    }
    if (!read_current(project, error)
        || !cp_project_files_read(content, &proposed, error)
        || !compare_files(plan, error)) {
        return false;
    }
    const bool good = (bool)(open_checked(run, project, error)
                             && apply_open(run, project, content, error));
    if (good) {
        (void)cp_copy(checkpoint, CP_TX_NAME_CAP, run->name);
    }
    (void)cp_tx_run_close(run);
    return good;
}

/* View */

bool cp_tx_is_pending(const char *project)
{
    CpTxRun *run = &tx_run;
    if (project == NULL) {
        return false;
    }
    const bool pending = (bool)(cp_tx_run_open(run, project) && is_open(run));
    cp_tx_look(run);
    (void)cp_tx_run_close(run);
    return pending;
}

bool cp_tx_is_settled(const char *project, CpError *error)
{
    CpTxRun *run = &tx_run;
    if (project == NULL || error == NULL) {
        return false;
    }
    const bool read = cp_tx_run_open(run, project);
    const bool pending = (bool)(read && is_open(run));
    (void)cp_tx_run_close(run);
    return read ? (bool)(!pending || refuse_pending(error))
                : refuse_unreadable(error);
}

static void view_digest(const CpTxRun *run, CpTxView *view)
{
    static const char *const places[] = {"before", "moved", "after",
                                         "unknown"};
    CpSha256 hash;
    cp_sha256_init(&hash);
    cp_sha256_line(&hash, "copperline.tx.v1");
    cp_sha256_line(&hash, view->name);
    cp_sha256_line(&hash, view->state);
    cp_sha256_line(&hash, view->plan.kind);
    cp_sha256_line(&hash, view->plan.preview);
    for (size_t i = 0U; i < run->journal.dir_count; ++i) {
        cp_sha256_line(&hash, run->journal.dirs[i]);
    }
    for (size_t i = 0U; i < view->plan.count; ++i) {
        const CpTxEntry *entry = &view->plan.entries[i];
        cp_sha256_line(&hash, cp_tx_action_name(entry->action));
        cp_sha256_line(&hash, entry->path);
        cp_sha256_line(&hash, entry->before);
        cp_sha256_line(&hash, entry->after);
        cp_sha256_line(&hash, places[view->places[i]]);
    }
    cp_sha256_final(&hash, view->digest);
}

static void fill_view(const CpTxRun *run, CpTxView *view)
{
    CpSha256 facts;
    cp_sha256_init(&facts);
    view->plan = run->journal.plan;
    view->unknown = 0U;
    view->directory = run->owned;
    (void)cp_copy(view->name, sizeof view->name, run->name);
    (void)cp_copy(view->state, sizeof view->state, cp_tx_run_state(run));
    for (size_t i = 0U; i < view->plan.count; ++i) {
        view->places[i] = cp_tx_run_place_facts(run, i, &facts);
        view->unknown += view->places[i] == CP_TX_AT_UNKNOWN ? 1U : 0U;
    }
    cp_sha256_final(&facts, view->facts);
    view_digest(run, view);
}

static bool open_named(CpTxRun *run, const char *project, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                       CpError *error)
{
    if (name != NULL && !cp_text_is(name, CP_TX_PENDING)
        && cp_tx_number(name) == 0U) {
        return refuse(error, CP_STATUS_INPUT, "invalid_checkpoint",
            "The name of the checkpoint is not valid.",
            "Give a name from the list of 'copperline tx <project>', for example 0001.");
    }
    if (!cp_tx_run_open(run, project)) {
        return refuse_unreadable(error);
    }
    return (bool)(cp_tx_run_has_state(run)
        || refuse(error, CP_STATUS_INPUT, "no_transaction",
            "The project has no such transaction.",
            "Run 'copperline tx <project>' to see the transactions."));
}

typedef enum {
    READING_GOOD,
    READING_ABSENT,
    READING_DAMAGED,
    /* The name got another directory or no directory during the read. */
    READING_MOVED
} Reading;

/* The name still has the directory that was read, or an entry that no process
 * can open as a directory. */
static bool still_named(const CpTxRun *run, const char *name)
{
    CpDirRef again;
    CpDirIdentity left = {0U, 0U};
    CpDirIdentity right = {0U, 0U};
    cp_platform_dir_init(&again);
    const bool read = cp_platform_dir_identity_ref(&run->tx, &left);
    const bool found = (bool)(cp_platform_dir_open_at(&run->state, name, &again)
                              && cp_platform_dir_identity_ref(&again, &right));
    const bool closed = cp_platform_dir_close(&again);
    if (!read && !found) {
        return (bool)(cp_platform_entry_kind_at(&run->state, name)
                      != CP_ENTRY_NONE);
    }
    return (bool)(closed && read && found && left.part1 == right.part1
                  && left.part2 == right.part2);
}

static void fill_item(const CpTxRun *run, CpTxCheckpoint *item)
{
    (void)cp_copy(item->state, sizeof item->state, cp_tx_run_state(run));
    (void)cp_copy(item->kind, sizeof item->kind, run->journal.plan.kind);
    item->files = run->journal.plan.count;
}

/* A report has no lock, so another process can rename the transaction between
 * two steps. Only a directory that keeps its name can be damaged. view or item
 * gets the transaction, and the other one is NULL. All that they get is read
 * before the last look at the name. */
static Reading read_once(CpTxRun *run, const char *name, CpTxView *view,
                         CpTxCheckpoint *item)
{
    cp_tx_run_leave(run);
    if (cp_platform_entry_kind_at(&run->state, name) == CP_ENTRY_NONE) {
        return READING_ABSENT;
    }
    cp_tx_look(run);
    const bool good = (bool)(cp_tx_run_enter(run, name)
                             && cp_tx_journal_read(&run->tx, &run->journal));
    if (good && view != NULL) {
        fill_view(run, view);
    }
    if (good && item != NULL) {
        fill_item(run, item);
    }
    cp_tx_look(run);
    const bool named = still_named(run, name);
    cp_tx_look(run);
    if (!named) {
        return READING_MOVED;
    }
    return good ? READING_GOOD : READING_DAMAGED;
}

static bool read_named(CpTxRun *run, const char *name, CpTxView *view,
                       CpError *error)
{
    const char *target = name == NULL ? CP_TX_PENDING : name;
    Reading reading = READING_MOVED;
    for (unsigned i = 0U; i < (unsigned)MAX_READS && reading == READING_MOVED;
         ++i) {
        reading = read_once(run, target, view, NULL);
    }
    if (reading == READING_GOOD) {
        return true;
    }
    cp_zero_bytes(view, sizeof *view);
    if (reading == READING_MOVED) {
        return cp_tx_refuse_busy(error);
    }
    if (reading == READING_ABSENT) {
        return refuse(error, CP_STATUS_INPUT, "no_transaction",
            "The project has no such transaction.",
            "Run 'copperline tx <project>' to see the transactions.");
    }
    return refuse(error, CP_STATUS_INPUT, "damaged_transaction",
        "The journal of the transaction is missing or damaged, so Copperline does not touch the files.",
        "The old files are in the directory 'before' of the transaction in '<project>.copperline'. Move them back by hand. Then move the directory of the transaction out of '<project>.copperline', so that new changes are possible.");
}

bool cp_tx_view(const char *project, const char *name, CpTxView *view, // NOLINT(bugprone-easily-swappable-parameters)
                CpError *error)
{
    CpTxRun *run = &tx_run;
    if (project == NULL || view == NULL || error == NULL) {
        return false;
    }
    cp_zero_bytes(view, sizeof *view);
    const bool good = (bool)(open_named(run, project, name, error)
                             && read_named(run, name, view, error));
    (void)cp_tx_run_close(run);
    return good;
}

/* False when the checkpoint went away after the list. */
static bool describe(CpTxRun *run, unsigned number, CpTxCheckpoint *item)
{
    cp_zero_bytes(item, sizeof *item);
    cp_tx_number_name(number, item->name);
    const Reading reading = read_once(run, item->name, NULL, item);
    if (reading == READING_DAMAGED) {
        (void)cp_copy(item->state, sizeof item->state, "damaged");
    }
    (void)cp_platform_dir_identity_ref(&run->tx, &item->directory);
    cp_tx_run_leave(run);
    return (bool)(reading == READING_DAMAGED || reading == READING_GOOD);
}

/* complete is false when a checkpoint went away. The list is then not good. */
static bool list_once(CpTxRun *run, CpTxCheckpoint *list, size_t *count,
                      bool *complete)
{
    static unsigned numbers[CP_TX_MAX_CHECKPOINTS];
    *count = 0U;
    *complete = true;
    if (!cp_tx_run_has_state(run)) {
        return true;
    }
    const unsigned next = cp_tx_next_number(run, numbers, count);
    for (size_t i = 0U; i < *count && *complete; ++i) {
        *complete = describe(run, numbers[i], &list[i]);
    }
    return (bool)(next > 0U || *count > 0U);
}

bool cp_tx_checkpoints(const char *project,
                       CpTxCheckpoint list[CP_TX_MAX_CHECKPOINTS],
                       size_t *count, CpError *error)
{
    CpTxRun *run = &tx_run;
    bool complete = false;
    if (project == NULL || list == NULL || count == NULL || error == NULL) {
        return false;
    }
    *count = 0U;
    bool good = cp_tx_run_open(run, project);
    for (unsigned i = 0U; i < (unsigned)MAX_READS && good && !complete; ++i) {
        good = list_once(run, list, count, &complete);
    }
    (void)cp_tx_run_close(run);
    if (!good) {
        return refuse_unreadable(error);
    }
    if (!complete) {
        *count = 0U;
        return cp_tx_refuse_busy(error);
    }
    return true;
}

/* Recover */

static bool may_recover(const CpTxRun *run, const CpTxView *view,
                        const char *digest, CpError *error)
{
    const bool open = cp_text_is(view->name, CP_TX_PENDING);
    if (!cp_text_is(view->digest, digest)) {
        return refuse(error, CP_STATUS_SCOPE, "stale_digest",
            "The digest is not that of the current state of the transaction.",
            look);
    }
    if (!open && is_open(run)) {
        return refuse_pending(error);
    }
    /* The last checkpoint gets its own number again. */
    if (cp_tx_number(view->name) != (unsigned)CP_TX_MAX_CHECKPOINTS
        && !check_number(run, error)) {
        return false;
    }
    return (bool)(open || !cp_text_is(view->state, "restored")
        || refuse(error, CP_STATUS_INPUT, "nothing_to_recover",
            "The old files of this checkpoint are already back.",
            "Give the name of an applied checkpoint."));
}

static bool recover_open(CpTxRun *run, CpTxView *view, CpError *error)
{
    size_t unknown = 0U;
    const bool good = (bool)((cp_text_is(run->name, CP_TX_PENDING)
                              || (cp_tx_run_publish(run, CP_TX_PENDING)
                                  && cp_tx_run_sync(run)))
        && cp_tx_run_restore(run, &unknown)
        && cp_tx_run_finish(run, unknown > 0U ? "review" : "restored"));
    fill_view(run, view);
    return (bool)(good || refuse(error, CP_STATUS_INTERNAL,
        "recovery_required",
        "Not all files could go back. The old files are safe in the transaction.",
        "Close other programs that use the project. Then run 'copperline tx <project>' and follow its next step."));
}

static bool give_notice(const CpTxNotice *notice, const CpTxView *view,
                        CpError *error)
{
    return (bool)(notice == NULL || notice->before == NULL
                  || notice->before(notice->context, view, error));
}

bool cp_tx_recover(const char *project, const char *name, const char *digest, // NOLINT(bugprone-easily-swappable-parameters)
                   const CpTxNotice *notice, CpTxView *view, CpError *error)
{
    CpTxRun *run = &tx_run;
    if (project == NULL || digest == NULL || view == NULL || error == NULL) {
        return false;
    }
    cp_zero_bytes(view, sizeof *view);
    const bool good = (bool)(open_named(run, project, name, error)
        && lock_state(run, error) && read_named(run, name, view, error)
        && may_recover(run, view, digest, error)
        && read_current(project, error) && give_notice(notice, view, error)
        && recover_open(run, view, error));
    (void)cp_tx_run_close(run);
    return good;
}
