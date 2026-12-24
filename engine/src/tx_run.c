#include "tx_run.h"
#include "text.h"
#ifdef COPPERLINE_TEST_FAULTS
#include <stdlib.h>
#endif

#define STATE_SUFFIX ".copperline"
#define PREPARE_PREFIX "prepare-"
#define LOCK_NAME "lock"

enum {
    /* Checkpoints, prepared directories and the open transaction. */
    STATE_ENTRIES = CP_TX_MAX_CHECKPOINTS + 32,
    DIGITS = 4,
    TEST_EXIT = 99
};

/* Too large for the stack. The engine has one thread. */
static char state_names[STATE_ENTRIES][CP_NAME_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

#ifdef COPPERLINE_TEST_FAULTS
typedef struct {
    unsigned stop;
    unsigned fail;
    unsigned wait;
    unsigned count;
    bool ready;
    bool ends_process;
} TxFaults;

static TxFaults faults; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static void (*look_hook)(void);
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static void (*file_hook)(void);
static unsigned looks; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static unsigned fault_number(const char *key)
{
    char text[16];
    unsigned value = 0U;
    if (cp_platform_env_get(key, text, sizeof text) != CP_ENV_OK) {
        return 0U;
    }
    for (size_t i = 0U; i < 6U && text[i] >= '0' && text[i] <= '9'; ++i) {
        value = value * 10U + (unsigned)(text[i] - '0');
    }
    return value;
}

void cp_tx_test_faults(unsigned stop, unsigned fail) // NOLINT(bugprone-easily-swappable-parameters)
{
    faults = (TxFaults){stop, fail, 0U, 0U, true, false};
}

/* Wait at a step until a file appears, so that a test can run a second process
 * at that moment. */
static void wait_at_step(void)
{
    char path[CP_PATH_CAP];
    if (faults.wait == 0U || faults.count != faults.wait
        || cp_platform_env_get("COPPERLINE_TEST_TX_GO", path, sizeof path)
           != CP_ENV_OK) {
        return;
    }
    for (unsigned i = 0U; i < 6000U
         && cp_platform_entry_kind(path) != CP_ENTRY_FILE; ++i) {
        cp_platform_sleep_ms(10U);
    }
}

unsigned cp_tx_test_steps(void)
{
    return faults.count;
}

bool cp_tx_stopped(void)
{
    return (bool)(faults.stop > 0U && faults.count >= faults.stop);
}

bool cp_tx_step(void)
{
    if (!faults.ready) {
        cp_tx_test_faults(fault_number("COPPERLINE_TEST_TX_STOP"),
                          fault_number("COPPERLINE_TEST_TX_FAIL"));
        faults.wait = fault_number("COPPERLINE_TEST_TX_WAIT");
        faults.ends_process = true;
    }
    if (cp_tx_stopped()) {
        return false;
    }
    faults.count++;
    wait_at_step();
    if (cp_tx_stopped()) {
        if (faults.ends_process) {
            _Exit(TEST_EXIT);
        }
        return false;
    }
    return (bool)(faults.count != faults.fail);
}

void cp_tx_test_look(void (*names)(void), void (*files)(void)) // NOLINT(bugprone-easily-swappable-parameters)
{
    look_hook = names;
    file_hook = files;
}

static void look_at_file(void)
{
    if (file_hook != NULL) {
        file_hook();
    }
}

static bool has_pending(const CpTxRun *run)
{
    return (bool)(cp_platform_entry_kind_at(&run->state, CP_TX_PENDING)
                  != CP_ENTRY_NONE);
}

/* Let the other process of a test complete or open its transaction now. */
static void let_other_go(const CpTxRun *run)
{
    char path[CP_PATH_CAP];
    char parent[CP_PATH_CAP];
    char root[CP_PATH_CAP];
    CpPlatformFile file = {-1, NULL, false, {0}};
    const bool pending = has_pending(run);
    if (cp_platform_env_get("COPPERLINE_TEST_TX_GO", path, sizeof path)
            != CP_ENV_OK || !cp_path_dirname(parent, path)
        || !cp_platform_canonical(root, parent)
        || cp_platform_file_create(&file, root, path) != CP_FILE_OK
        || !cp_platform_file_close(&file)) {
        return;
    }
    for (unsigned i = 0U; i < 6000U && has_pending(run) == pending; ++i) {
        cp_platform_sleep_ms(10U);
    }
}

void cp_tx_look(const CpTxRun *run)
{
    looks++;
    if (look_hook != NULL) {
        look_hook();
    } else if (looks == fault_number("COPPERLINE_TEST_TX_LOOK")) {
        let_other_go(run);
    }
}
#else
bool cp_tx_step(void)
{
    return true;
}

bool cp_tx_stopped(void)
{
    return false;
}

void cp_tx_look(const CpTxRun *run)
{
    (void)run;
}

static void look_at_file(void)
{
}
#endif

/* Names */

unsigned cp_tx_number(const char *name)
{
    unsigned value = 0U;
    if (name == NULL) {
        return 0U;
    }
    for (size_t i = 0U; i < (size_t)DIGITS; ++i) {
        if (name[i] < '0' || name[i] > '9') {
            return 0U;
        }
        value = value * 10U + (unsigned)(name[i] - '0');
    }
    return name[DIGITS] == '\0' && value <= (unsigned)CP_TX_MAX_CHECKPOINTS
        ? value : 0U;
}

void cp_tx_number_name(unsigned number, char out[CP_TX_NAME_CAP])
{
    unsigned rest = number;
    for (size_t i = (size_t)DIGITS; i > 0U; --i) {
        out[i - 1U] = (char)('0' + (int)(rest % 10U));
        rest /= 10U;
    }
    out[DIGITS] = '\0';
}

void cp_tx_entry_name(size_t index, char out[CP_TX_NAME_CAP])
{
    cp_tx_number_name((unsigned)index, out);
}

static bool is_prepared(const char *name)
{
    static const char prefix[] = PREPARE_PREFIX;
    size_t i = 0U;
    while (prefix[i] != '\0' && prefix[i] == name[i]) {
        i++;
    }
    return (bool)(prefix[i] == '\0');
}

static bool list_state(const CpTxRun *run, size_t *count)
{
    return (bool)(cp_platform_list_names_at(&run->state, state_names,
                      (size_t)STATE_ENTRIES, count) == CP_SCAN_OK);
}

/* The names are in order, so the last number is the largest. */
unsigned cp_tx_next_number(const CpTxRun *run, unsigned *list, size_t *count)
{
    size_t names = 0U;
    unsigned last = 0U;
    size_t used = 0U;
    if (!list_state(run, &names)) {
        return 0U;
    }
    for (size_t i = 0U; i < names; ++i) {
        const unsigned number = cp_tx_number(state_names[i]);
        if (number <= last || used >= (size_t)CP_TX_MAX_CHECKPOINTS) {
            continue;
        }
        last = number;
        if (list != NULL) {
            list[used] = number;
        }
        used++;
    }
    if (count != NULL) {
        *count = used;
    }
    return last < (unsigned)CP_TX_MAX_CHECKPOINTS ? last + 1U : 0U;
}

/* Directories */

static bool find_paths(CpTxRun *run, const char *project,
                       char parent[CP_PATH_CAP])
{
    return (bool)(cp_path_split_parent(parent, run->project_name, project)
        && cp_copy(run->state_name, sizeof run->state_name, run->project_name)
        && cp_append(run->state_name, sizeof run->state_name, STATE_SUFFIX)
        && cp_path_join(run->state_path, parent, run->state_name));
}

static bool open_state(CpTxRun *run)
{
    const CpEntryKind kind = cp_platform_entry_kind_at(&run->parent,
                                                       run->state_name);
    return (bool)(kind == CP_ENTRY_NONE
                  || (kind == CP_ENTRY_DIR
                      && cp_platform_dir_open_at(&run->parent, run->state_name,
                                                 &run->state)));
}

bool cp_tx_run_open(CpTxRun *run, const char *project)
{
    char parent[CP_PATH_CAP];
    CpDirRef *const dirs[] = {&run->parent, &run->project, &run->state,
                              &run->tx, &run->before, &run->after};
    for (size_t i = 0U; i < sizeof dirs / sizeof dirs[0]; ++i) {
        cp_platform_dir_init(dirs[i]);
    }
    run->name[0] = '\0';
    run->lock = (CpPlatformFile){-1, NULL, false, {0}};
    run->locked = false;
    return (bool)(find_paths(run, project, parent)
        && cp_platform_dir_open(&run->parent, parent)
        && cp_platform_dir_open_at(&run->parent, run->project_name,
                                   &run->project)
        && open_state(run));
}

bool cp_tx_run_has_state(const CpTxRun *run)
{
    CpDirIdentity identity = {0U, 0U};
    return cp_platform_dir_identity_ref(&run->state, &identity);
}

bool cp_tx_run_make_state(CpTxRun *run)
{
    return (bool)(cp_tx_run_has_state(run)
        || (cp_tx_step()
            && cp_platform_dir_make_at(&run->parent, run->state_name)
               != CP_DIR_ERROR
            && cp_platform_dir_flush(&run->parent) && open_state(run)));
}

CpDirResult cp_tx_run_lock(CpTxRun *run)
{
    const CpDirResult result = cp_tx_step()
        ? cp_platform_lock_at(&run->state, LOCK_NAME, &run->lock)
        : CP_DIR_ERROR;
    run->locked = (bool)(result == CP_DIR_OK);
    return result;
}

/* Windows does not rename a directory with an open child. */
static bool close_sides(CpTxRun *run)
{
    const bool before = cp_platform_dir_close(&run->before);
    const bool after = cp_platform_dir_close(&run->after);
    return (bool)(before && after);
}

static bool open_sides(CpTxRun *run)
{
    return (bool)(cp_platform_dir_open_at(&run->tx, "before", &run->before)
                  && cp_platform_dir_open_at(&run->tx, "after", &run->after));
}

void cp_tx_run_leave(CpTxRun *run)
{
    (void)close_sides(run);
    (void)cp_platform_dir_close(&run->tx);
    run->name[0] = '\0';
}

bool cp_tx_run_close(CpTxRun *run)
{
    cp_tx_run_leave(run);
    const bool lock = (bool)(!run->locked
                             || cp_platform_file_close(&run->lock));
    run->locked = false;
    const bool state = cp_platform_dir_close(&run->state);
    const bool project = cp_platform_dir_close(&run->project);
    const bool parent = cp_platform_dir_close(&run->parent);
    return (bool)(lock && state && project && parent);
}

bool cp_tx_run_enter(CpTxRun *run, const char *name)
{
    if (!cp_copy(run->name, sizeof run->name, name)
        || !cp_platform_dir_open_at(&run->state, name, &run->tx)
        || !cp_platform_dir_identity_ref(&run->tx, &run->owned)) {
        return false;
    }
    cp_tx_look(run);
    return open_sides(run);
}

bool cp_tx_run_publish(CpTxRun *run, const char *name)
{
    if (!close_sides(run) || !cp_tx_step()
        || !cp_platform_publish(&run->state, run->name, &run->tx, &run->owned,
                                name)) {
        (void)open_sides(run);
        return false;
    }
    return cp_copy(run->name, sizeof run->name, name);
}

bool cp_tx_run_sync(CpTxRun *run)
{
    return (bool)(cp_platform_dir_flush(&run->state) && open_sides(run));
}

bool cp_tx_run_discard(CpTxRun *run)
{
    char path[CP_PATH_CAP];
    return (bool)(close_sides(run) && cp_tx_step()
        && cp_path_join(path, run->state_path, run->name)
        && cp_platform_remove_owned_at(&run->state, run->name, path, &run->tx,
                                       &run->owned));
}

/* A prepared directory has only copies. If it has an old file, then a power
 * failure took back its name, and it must stay for a person. */
static bool has_only_copies(const CpDirRef *dir)
{
    static char old_name[1][CP_NAME_CAP];
    CpDirRef before;
    size_t count = 0U;
    if (cp_platform_entry_kind_at(dir, "before") == CP_ENTRY_NONE) {
        return true;
    }
    cp_platform_dir_init(&before);
    const bool empty = (bool)(cp_platform_dir_open_at(dir, "before", &before)
        && cp_platform_list_names_at(&before, old_name, 1U, &count)
           == CP_SCAN_OK && count == 0U);
    return (bool)(cp_platform_dir_close(&before) && empty);
}

/* This process has the lock, so no other one prepares or starts a transaction. */
static bool remove_prepared(const CpTxRun *run, const char *name)
{
    CpDirRef old;
    CpDirIdentity owned = {0U, 0U};
    char path[CP_PATH_CAP];
    cp_platform_dir_init(&old);
    const bool good = (bool)(cp_tx_step()
        && cp_platform_dir_open_at(&run->state, name, &old)
        && cp_platform_dir_identity_ref(&old, &owned)
        && has_only_copies(&old)
        && cp_path_join(path, run->state_path, name)
        && cp_platform_remove_owned_at(&run->state, name, path, &old, &owned));
    return (bool)(cp_platform_dir_close(&old) && good);
}

size_t cp_tx_run_discard_prepared(const CpTxRun *run)
{
    size_t count = 0U;
    size_t removed = 0U;
    if (!list_state(run, &count)) {
        return 0U;
    }
    for (size_t i = 0U; i < count; ++i) {
        if (is_prepared(state_names[i])
            && remove_prepared(run, state_names[i])) {
            removed++;
        }
    }
    return removed;
}

/* Files */

/* The place of a file that the plan replaces or creates. */
static CpTxPlace place_of_new(const CpTxEntry *entry, CpTxFileState project, // NOLINT(bugprone-easily-swappable-parameters)
                              CpTxFileState before, CpTxFileState after)
{
    const bool replace = (bool)(entry->action == CP_TX_REPLACE);
    if (project == CP_TX_FILE_ABSENT) {
        if (!replace) {
            return CP_TX_AT_BEFORE;
        }
        return before == CP_TX_FILE_SAME ? CP_TX_AT_MOVED : CP_TX_AT_UNKNOWN;
    }
    /* A new file that is still in the transaction is not the file in the
     * project, also when a person made the same bytes there. */
    return project == CP_TX_FILE_SAME && after == CP_TX_FILE_ABSENT
        && (!replace || before == CP_TX_FILE_SAME) ? CP_TX_AT_AFTER
                                                   : CP_TX_AT_UNKNOWN;
}

/* One file that was read. hash is empty when there is no readable file. */
typedef struct {
    CpTxFileState state;
    char hash[CP_SHA256_CAP];
} FoundFile;

static CpTxFileState compare_found(const FoundFile *file, const char *hash)
{
    return file->state == CP_TX_FILE_SAME && !cp_text_is(file->hash, hash)
        ? CP_TX_FILE_OTHER : file->state;
}

static void read_file(const CpDirRef *dir, const char *name, FoundFile *file)
{
    file->state = cp_tx_file_read(dir, name, file->hash);
}

static void add_fact(CpSha256 *facts, const FoundFile *file)
{
    static const char *const states[] = {"0", "1", "2"};
    cp_sha256_line(facts, states[(size_t)file->state]);
    cp_sha256_line(facts, file->hash);
}

CpTxPlace cp_tx_run_place(const CpTxRun *run, size_t index)
{
    return cp_tx_run_place_facts(run, index, NULL);
}

CpTxPlace cp_tx_run_place_facts(const CpTxRun *run, size_t index,
                                CpSha256 *facts)
{
    const CpTxEntry *entry = &run->journal.plan.entries[index];
    char name[CP_TX_NAME_CAP];
    CpTxSpot spot;
    FoundFile inside = {CP_TX_FILE_ABSENT, ""};
    FoundFile stored = {CP_TX_FILE_ABSENT, ""};
    FoundFile next = {CP_TX_FILE_ABSENT, ""};
    const CpTxSpotResult found = cp_tx_spot_open(&run->project, entry->path,
                                                 false, &spot);
    if (found == CP_TX_SPOT_OK) {
        read_file(spot.dir, spot.name, &inside);
    }
    (void)cp_tx_spot_close(&spot);
    cp_tx_entry_name(index, name);
    if (facts != NULL) {
        look_at_file();
    }
    read_file(&run->before, name, &stored);
    if (facts != NULL) {
        look_at_file();
    }
    read_file(&run->after, name, &next);
    if (facts != NULL) {
        cp_sha256_line(facts, found == CP_TX_SPOT_REFUSED ? "refused" : "");
        add_fact(facts, &inside);
        add_fact(facts, &stored);
        add_fact(facts, &next);
    }
    const CpTxFileState old = compare_found(&inside, entry->before);
    const CpTxFileState before = compare_found(&stored, entry->before);
    if (found == CP_TX_SPOT_REFUSED) {
        return CP_TX_AT_UNKNOWN;
    }
    if (entry->action != CP_TX_CREATE && old == CP_TX_FILE_SAME) {
        return CP_TX_AT_BEFORE;
    }
    if (entry->action != CP_TX_DELETE) {
        return place_of_new(entry, compare_found(&inside, entry->after),
                            before, compare_found(&next, entry->after));
    }
    return old == CP_TX_FILE_ABSENT && before == CP_TX_FILE_SAME
        ? CP_TX_AT_AFTER : CP_TX_AT_UNKNOWN;
}

/* One end of a move. */
typedef struct {
    const CpDirRef *dir;
    const char *name;
} End;

/* Move a file, and read it again at its new place. A file that changed after
 * the last look at it goes back. */
static bool move_checked(End from, End to, const char *hash) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (!cp_tx_step()
        || !cp_platform_file_move_at(from.dir, from.name, to.dir, to.name)) {
        return false;
    }
    if (cp_tx_file_state(to.dir, to.name, hash) != CP_TX_FILE_SAME) {
        if (cp_tx_step()) {
            (void)cp_platform_file_move_at(to.dir, to.name, from.dir,
                                           from.name);
        }
        return false;
    }
    const bool added = cp_platform_dir_flush(to.dir);
    return (bool)(cp_platform_dir_flush(from.dir) && added);
}

bool cp_tx_run_swap(CpTxRun *run, size_t index)
{
    const CpTxEntry *entry = &run->journal.plan.entries[index];
    char name[CP_TX_NAME_CAP];
    CpTxSpot spot;
    cp_tx_entry_name(index, name);
    bool good = (bool)(cp_tx_spot_open(&run->project, entry->path, false,
                                       &spot) == CP_TX_SPOT_OK);
    if (good && entry->action != CP_TX_CREATE) {
        good = (bool)(cp_tx_file_state(spot.dir, spot.name, entry->before)
                      == CP_TX_FILE_SAME
            && move_checked((End){spot.dir, spot.name},
                            (End){&run->before, name}, entry->before));
    }
    if (good && entry->action != CP_TX_DELETE) {
        good = move_checked((End){&run->after, name},
                            (End){spot.dir, spot.name}, entry->after);
    }
    return (bool)(cp_tx_spot_close(&spot) && good);
}

static bool restore_step(CpTxRun *run, size_t index, CpTxPlace place) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpTxEntry *entry = &run->journal.plan.entries[index];
    const bool new_first = (bool)(place == CP_TX_AT_AFTER
                                  && entry->action != CP_TX_DELETE);
    char name[CP_TX_NAME_CAP];
    CpTxSpot spot;
    /* The step protects a directory that the walk can make. */
    if (!cp_tx_step()) {
        return false;
    }
    cp_tx_entry_name(index, name);
    bool good = (bool)(cp_tx_spot_open(&run->project, entry->path,
                           (bool)!new_first, &spot) == CP_TX_SPOT_OK);
    if (good && new_first) {
        good = move_checked((End){spot.dir, spot.name},
                            (End){&run->after, name}, entry->after);
    } else if (good) {
        good = move_checked((End){&run->before, name},
                            (End){spot.dir, spot.name}, entry->before);
    }
    return (bool)(cp_tx_spot_close(&spot) && good);
}

/* At most two moves: the new file out, and the old file in. */
static void restore_entry(CpTxRun *run, size_t index)
{
    for (unsigned i = 0U; i < 2U; ++i) {
        const CpTxPlace place = cp_tx_run_place(run, index);
        if (place == CP_TX_AT_BEFORE || place == CP_TX_AT_UNKNOWN
            || !restore_step(run, index, place)) {
            return;
        }
    }
}

bool cp_tx_run_make_dirs(CpTxRun *run)
{
    bool good = true;
    for (size_t i = 0U; i < run->journal.dir_count && good; ++i) {
        CpTxSpot spot;
        good = (bool)(cp_tx_spot_open(&run->project, run->journal.dirs[i],
                                      false, &spot) == CP_TX_SPOT_OK
                      && cp_tx_step() && cp_tx_dir_make(spot.dir, spot.name));
        good = (bool)(cp_tx_spot_close(&spot) && good);
    }
    return good;
}

/* A directory with a file of a person is not empty, so it stays. */
static void remove_dirs(CpTxRun *run)
{
    for (size_t i = run->journal.dir_count; i > 0U; --i) {
        CpTxSpot spot;
        if (cp_tx_spot_open(&run->project, run->journal.dirs[i - 1U], false,
                            &spot) == CP_TX_SPOT_OK
            && cp_platform_entry_kind_at(spot.dir, spot.name) == CP_ENTRY_DIR
            && cp_tx_step() && cp_platform_rmdir_at(spot.dir, spot.name)) {
            (void)cp_platform_dir_flush(spot.dir);
        }
        (void)cp_tx_spot_close(&spot);
    }
}

bool cp_tx_run_restore(CpTxRun *run, size_t *unknown)
{
    size_t left = 0U;
    *unknown = 0U;
    for (size_t i = run->journal.plan.count; i > 0U; --i) {
        restore_entry(run, i - 1U);
    }
    remove_dirs(run);
    for (size_t i = 0U; i < run->journal.plan.count; ++i) {
        const CpTxPlace place = cp_tx_run_place(run, i);
        *unknown += place == CP_TX_AT_UNKNOWN ? 1U : 0U;
        left += place != CP_TX_AT_UNKNOWN && place != CP_TX_AT_BEFORE
            ? 1U : 0U;
    }
    return (bool)(left == 0U);
}

/* State */

static const char *const markers[3][2] = {
    {"state-restored", "restored"},
    {"state-review", "review"},
    {"state-applied", "applied"}};

const char *cp_tx_run_state(const CpTxRun *run)
{
    for (size_t i = 0U; i < 3U; ++i) {
        if (cp_platform_entry_kind_at(&run->tx, markers[i][0])
            == CP_ENTRY_FILE) {
            return markers[i][1];
        }
    }
    return "prepared";
}

static bool mark(CpTxRun *run, const char *state)
{
    for (size_t i = 0U; i < 3U; ++i) {
        if (!cp_text_is(markers[i][1], state)) {
            continue;
        }
        if (cp_platform_entry_kind_at(&run->tx, markers[i][0])
            == CP_ENTRY_FILE) {
            return true;
        }
        return (bool)(cp_tx_step()
                      && cp_tx_file_put(&run->tx, markers[i][0], "\n", 1U)
                      && cp_platform_dir_flush(&run->tx));
    }
    return false;
}

bool cp_tx_run_finish(CpTxRun *run, const char *state)
{
    char name[CP_TX_NAME_CAP];
    if (!mark(run, state)) {
        return false;
    }
    (void)cp_tx_run_discard_prepared(run);
    const unsigned number = cp_tx_next_number(run, NULL, NULL);
    cp_tx_number_name(number, name);
    if (number == 0U || !cp_tx_run_publish(run, name)) {
        return false;
    }
    /* If the new name is lost, the transaction is open again and complete. */
    (void)cp_tx_run_sync(run);
    return true;
}
