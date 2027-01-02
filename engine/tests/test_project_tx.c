#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/platform/platform.h"
#include "../src/project_tx.h"
#include "../src/text.h"
#include "../src/tx_cli.h"
#include "../src/tx_journal.h"
#include "unit_root.h"

/* The transaction of a project. The program copperline-tx-fault-tests has the
 * same source with the test faults: it stops the transaction at each step. */
static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpProjectFiles original; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpProjectFiles wanted; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpProjectFiles now; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpTxPlan plan; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpTxView view; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpTxCheckpoint checkpoints[CP_TX_MAX_CHECKPOINTS]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char root[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char project[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char content[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char state[CP_PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpError error; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

#ifdef COPPERLINE_TEST_FAULTS
static bool flush_skipped; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void skip_flush(bool skip)
{
    flush_skipped = skip;
}

#ifdef fsync
#include <fcntl.h>
/* On Linux, CMakeLists.txt gives this name to each fsync of this program. A flush changes nothing
 * that another process reads, so a test can leave it out. */
#undef fsync
int fsync(int fd);
int cp_test_fsync(int fd);

int cp_test_fsync(int fd)
{
    /* A flush of a descriptor that is not open is still an error. */
    return flush_skipped ? (fcntl(fd, F_GETFD) < 0 ? -1 : 0) : fsync(fd);
}
#endif
#endif

static void check(bool condition, const char *label, const char *detail)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s\n", label, detail) < 0) {
            failures++;
        }
    }
}

static void make_dir(const char *parent, const char *name)
{
    char path[CP_PATH_CAP];
    check((bool)(cp_path_join(path, parent, name)
                 && cp_platform_mkdir(path) != CP_DIR_ERROR), "make", name);
}

static void put(const char *directory, const char *name, const char *text)
{
    char path[CP_PATH_CAP];
    CpPlatformFile file = {-1, NULL, false, {0}};
    const bool good = (bool)(cp_path_join(path, directory, name)
        && cp_platform_unlink(path)
        && cp_platform_file_create(&file, directory, path) == CP_FILE_OK
        && cp_platform_file_write(&file, text, strlen(text)) == CP_FILE_OK
        && cp_platform_file_close(&file));
    check(good, "put", name);
}

static void take(const char *directory, const char *name)
{
    char path[CP_PATH_CAP];
    check((bool)(cp_path_join(path, directory, name)
                 && cp_platform_unlink(path)), "take", name);
}

/* On Windows, a file that a virus scanner or an indexer reads keeps its name
 * until that program closes it, so its directory is not empty yet. Only that wait
 * is permitted: an entry that the engine leaves open stays, and the clear fails
 * after two seconds. The number of the waits is in the output. */
static unsigned clear_waits; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

#ifdef _WIN32
/* What a scanner has open in a test, and the wait after which it closes that. */
static CpDirRef scanned; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static unsigned scanned_until; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static bool wait_for_scanner(unsigned turn)
{
    clear_waits++;
    cp_platform_sleep_ms(50U);
    if (scanned_until > 0U && turn == scanned_until) {
        (void)cp_platform_dir_close(&scanned);
    }
    return (bool)(turn < 40U);
}
#else
static bool wait_for_scanner(unsigned turn)
{
    (void)turn;
    return false;
}
#endif

static bool try_clear(const char *path)
{
    CpDirIdentity owned = {0U, 0U};
    if (cp_platform_entry_kind(path) != CP_ENTRY_DIR) {
        return true;
    }
    if (!cp_platform_dir_identity(path, &owned)) {
        return false;
    }
    bool good = cp_platform_remove_owned_tree(path, &owned);
    for (unsigned i = 0U; !good && wait_for_scanner(i); ++i) {
        good = (bool)(cp_platform_entry_kind(path) == CP_ENTRY_NONE
                      || cp_platform_remove_owned_tree(path, &owned));
    }
    return good;
}

static void clear(const char *path)
{
    check(try_clear(path), "clear", path);
}

static void read_files(const char *directory, CpProjectFiles *files)
{
    cp_error_clear(&error);
    check(cp_project_files_read(directory, files, &error), "read",
          error.message);
}

static void start(void)
{
    clear(project);
    clear(content);
    clear(state);
    make_dir(root, "p");
    make_dir(root, "c");
}

#ifdef _WIN32
/* A handle that another program closes only delays the clear. A handle that
 * nobody closes makes it fail. */
static void test_clear(void)
{
    CpDirRef parent;
    for (unsigned until = 0U; until < 4U; until += 3U) {
        start();
        make_dir(content, "sub");
        cp_platform_dir_init(&parent);
        check((bool)(cp_platform_dir_open(&parent, content)
                     && cp_platform_dir_open_at(&parent, "sub", &scanned)
                     && cp_platform_dir_close(&parent)), "scanner", "open");
        scanned_until = until;
        clear_waits = 0U;
        check((bool)(try_clear(content) == (until > 0U) && clear_waits > until),
              "scanner", until > 0U ? "a short read" : "a lost handle");
        scanned_until = 0U;
        check(cp_platform_dir_close(&scanned), "scanner", "close");
    }
    clear_waits = 0U;
}
#endif

/* One file for each action. The new file needs two new directories. */
static void three_files(void)
{
    start();
    put(project, "p.kicad_pro", "{}");
    put(project, "p.kicad_sch", "old root");
    put(project, "gone.kicad_sch", "old sheet");
    make_dir(content, "sub");
    make_dir(content, "sub/deep");
    put(content, "p.kicad_pro", "{}");
    put(content, "p.kicad_sch", "new root");
    put(content, "sub/deep/new.kicad_sch", "new sheet");
}

static bool make_plan(void)
{
    read_files(project, &original);
    read_files(content, &wanted);
    cp_error_clear(&error);
    return (bool)(cp_tx_plan(&original, &wanted, &plan, &error)
        && cp_copy(plan.kind, sizeof plan.kind, "test")
        && cp_copy(plan.preview, sizeof plan.preview, wanted.digest));
}

static bool apply(char name[CP_TX_NAME_CAP])
{
    cp_error_clear(&error);
    return cp_tx_apply(project, content, &plan, name, &error);
}

static void project_is(const CpProjectFiles *files, const char *label,
                       const char *detail)
{
    read_files(project, &now);
    check(cp_text_is(now.digest, files->digest), label, detail);
}

static bool recover(const char *name)
{
    char digest[CP_SHA256_CAP];
    cp_error_clear(&error);
    return (bool)(cp_tx_view(project, name, &view, &error)
        && cp_copy(digest, sizeof digest, view.digest)
        && cp_tx_recover(project, name, digest, NULL, &view, &error));
}

static void refused(bool good, const char *label, const char *reason)
{
    check((bool)!good, label, "was not refused");
    check(cp_text_is(error.reason, reason), label, error.reason);
}

static void test_plan(void)
{
    char name[CP_TX_NAME_CAP];
    three_files();
    check(make_plan(), "plan", error.message);
    check((bool)(plan.count == 3U && plan.entries[0].action == CP_TX_DELETE
                 && cp_text_is(plan.entries[0].path, "gone.kicad_sch")
                 && plan.entries[0].after[0] == '\0'
                 && plan.entries[1].action == CP_TX_REPLACE
                 && plan.entries[2].action == CP_TX_CREATE
                 && cp_text_is(plan.entries[2].path, "sub/deep/new.kicad_sch")
                 && plan.entries[2].before[0] == '\0'), "plan", "entries");
    check((bool)(cp_tx_plan(&original, &original, &plan, &error)
                 && plan.count == 0U), "plan", "equal");
    refused(apply(name), "plan", "invalid_plan");
}

static void test_apply(void)
{
    char name[CP_TX_NAME_CAP];
    size_t count = 0U;
    three_files();
    check((bool)(make_plan() && apply(name)), "apply", error.message);
    check(cp_text_is(name, "0001"), "apply", name);
    project_is(&wanted, "apply", "content");
    check((bool)!cp_tx_is_pending(project), "apply", "pending");
    check((bool)(cp_tx_view(project, "0001", &view, &error)
                 && cp_text_is(view.state, "applied")
                 && view.unknown == 0U && view.places[0] == CP_TX_AT_AFTER
                 && view.places[2] == CP_TX_AT_AFTER), "apply", "view");
    refused(cp_tx_view(project, NULL, &view, &error), "view",
            "no_transaction");
    refused(cp_tx_view(project, "0002", &view, &error), "view",
            "no_transaction");
    refused(cp_tx_view(project, "../p", &view, &error), "view",
            "invalid_checkpoint");
    refused(cp_tx_recover(project, "0001", wanted.digest, NULL, &view, &error),
            "undo", "stale_digest");
    project_is(&wanted, "undo", "refused");
    check(recover("0001"), "undo", error.message);
    check((bool)(cp_text_is(view.name, "0001")
                 && cp_text_is(view.state, "restored")), "undo", view.name);
    project_is(&original, "undo", "content");
    refused(recover("0001"), "undo", "nothing_to_recover");
    check((bool)(make_plan() && apply(name) && cp_text_is(name, "0002")),
          "second", error.message);
    check((bool)(cp_tx_checkpoints(project, checkpoints, &count, &error)
                 && count == 2U && checkpoints[0].files == 3U
                 && cp_text_is(checkpoints[0].state, "restored")
                 && cp_text_is(checkpoints[1].state, "applied")
                 && cp_text_is(checkpoints[1].kind, "test")),
          "checkpoints", "list");
}

/* The work before a recovery runs one time, before the first move. */
static bool note_recovery(void *context, const CpTxView *seen,
                          CpError *reason)
{
    unsigned *calls = context;
    *calls += cp_text_is(seen->name, "0001") ? 1U : 100U;
    project_is(&wanted, "notice", "a file moved before");
    if (*calls == 1U) {
        cp_error_set(reason, CP_STATUS_GATE, "gate", "test_refused", "Test.",
                     "Test.");
    }
    return (bool)(*calls != 1U);
}

static void test_notice(void)
{
    char name[CP_TX_NAME_CAP];
    char digest[CP_SHA256_CAP];
    unsigned calls = 0U;
    const CpTxNotice notice = {note_recovery, &calls};
    three_files();
    check((bool)(make_plan() && apply(name)
                 && cp_tx_view(project, "0001", &view, &error)
                 && cp_copy(digest, sizeof digest, view.digest)), "notice",
          error.message);
    refused(cp_tx_recover(project, "0001", wanted.digest, &notice, &view,
                          &error), "notice", "stale_digest");
    put(project, "~p.kicad_sch.lck", "{}");
    refused(cp_tx_recover(project, "0001", digest, &notice, &view, &error),
            "notice", "project_open");
    take(project, "~p.kicad_sch.lck");
    check((bool)(calls == 0U), "notice", "refused");
    /* The work can stop the undo: nothing moved, and nothing is open. */
    refused(cp_tx_recover(project, "0001", digest, &notice, &view, &error),
            "notice", "test_refused");
    project_is(&wanted, "notice", "refused by the work");
    check((bool)(calls == 1U && !cp_tx_is_pending(project)), "notice",
          "refused by the work");
    cp_error_clear(&error);
    check((bool)(cp_tx_recover(project, "0001", digest, &notice, &view, &error)
                 && calls == 2U), "notice", error.message);
    project_is(&original, "notice", "content");
    check((bool)(cp_tx_view(project, "0001", &view, &error)
                 && cp_copy(digest, sizeof digest, view.digest)), "notice",
          "view");
    refused(cp_tx_recover(project, "0001", digest, &notice, &view, &error),
            "notice", "nothing_to_recover");
    check((bool)(calls == 2U), "notice", "nothing to recover");
}

/* An undo leaves a file that changed after the apply, and keeps its old bytes
 * in the checkpoint. A later undo is complete when the file is back. */
static void test_changed_undo(void)
{
    char name[CP_TX_NAME_CAP];
    char hash[CP_SHA256_CAP];
    char path[CP_PATH_CAP];
    three_files();
    check((bool)(make_plan() && apply(name)), "changed", error.message);
    put(project, "p.kicad_sch", "work of a person");
    check(recover("0001"), "changed", error.message);
    check((bool)(view.unknown == 1U && cp_text_is(view.state, "review")
                 && view.places[1] == CP_TX_AT_UNKNOWN), "changed", "view");
    read_files(project, &now);
    check((bool)(now.count == 3U
                 && cp_text_is(now.names[0], "gone.kicad_sch")
                 && !cp_text_is(now.hashes[2], original.hashes[2])
                 && !cp_text_is(now.hashes[2], wanted.hashes[1])),
          "changed", "files");
    check((bool)(cp_path_join(path, state, "0001/before/0001")
                 && cp_project_file_hash(state, path, hash)
                 && cp_text_is(hash, original.hashes[2])), "changed", "old");
    put(project, "p.kicad_sch", "new root");
    take(state, "0001/after/0001");
    check(recover("0001"), "again", error.message);
    check(cp_text_is(view.state, "restored"), "again", view.state);
    project_is(&original, "again", "content");
}

static void test_refusals(void)
{
    char name[CP_TX_NAME_CAP];
    three_files();
    check(make_plan(), "refusal", error.message);
    put(project, "~p.kicad_sch.lck", "{}");
    refused(apply(name), "lock", "project_open");
    take(project, "~p.kicad_sch.lck");
    put(project, "p.kicad_sch", "changed");
    refused(apply(name), "project", "project_changed");
    put(project, "p.kicad_sch", "old root");
    put(content, "p.kicad_sch", "changed");
    refused(apply(name), "content", "preview_changed");
    put(content, "p.kicad_sch", "new root");
    put(project, "sub", "a file");
    refused(apply(name), "directory", "invalid_plan");
    take(project, "sub");
    check((bool)(cp_platform_entry_kind(state) == CP_ENTRY_NONE), "refusal",
          "state directory");
    check(apply(name), "refusal", error.message);
    put(project, "~p.kicad_sch.lck", "{}");
    refused(recover("0001"), "undo lock", "project_open");
    take(project, "~p.kicad_sch.lck");
    project_is(&wanted, "refusal", "content");
}

static void test_bad_plans(void)
{
    static const char *const paths[] = {"", "/p.kicad_sch", "../p.kicad_sch",
        "sub/../p.kicad_sch", "./p.kicad_sch", "sub//p.kicad_sch",
        "p.kicad_prl", "P.KICAD_SCH"};
    char name[CP_TX_NAME_CAP];
    three_files();
    for (size_t i = 0U; i < sizeof paths / sizeof paths[0]; ++i) {
        check((bool)(make_plan()
                     && cp_copy(plan.entries[2].path,
                                sizeof plan.entries[2].path, paths[i])),
              "bad plan", paths[i]);
        refused(apply(name), paths[i], "invalid_plan");
    }
    check(make_plan(), "bad plan", error.message);
    plan.entries[1].before[0] = 'x';
    refused(apply(name), "hash", "invalid_plan");
    check(make_plan(), "bad plan", error.message);
    check(cp_copy(plan.entries[1].after, sizeof plan.entries[1].after,
                  plan.entries[1].before), "bad plan", "copy");
    refused(apply(name), "equal hashes", "invalid_plan");
    check(make_plan(), "bad plan", error.message);
    plan.preview[0] = '\0';
    refused(apply(name), "preview", "invalid_plan");
    project_is(&original, "bad plan", "content");
}

/* Hostile or damaged journals. Each one is refused, and no file moves. */
static void test_journals(void)
{
#define HASH_A "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
#define HEAD "{\"schema\":\"copperline.transaction.v1\",\"kind\":\"test\",\"preview\":\"" HASH_A "\""
#define FILE_OF(path) "{\"path\":\"" path "\",\"action\":\"create\",\"before\":\"\",\"after\":\"" HASH_A "\"}"
    static const char *const bad[] = {
        "",
        "{}",
        "[]",
        HEAD "}",
        HEAD ",\"directories\":[],\"files\":[]}",
        HEAD ",\"directories\":[],\"files\":[" FILE_OF("../out") "]}",
        HEAD ",\"directories\":[],\"files\":[" FILE_OF("/out") "]}",
        HEAD ",\"directories\":[],\"files\":[" FILE_OF("a") "," FILE_OF("A") "]}",
        HEAD ",\"directories\":[\"b\"],\"files\":[" FILE_OF("a/b") "]}",
        HEAD ",\"directories\":[\"..\"],\"files\":[" FILE_OF("a/b") "]}",
        HEAD ",\"directories\":[],\"files\":[" FILE_OF("a") "],\"more\":1}",
        HEAD ",\"directories\":[],\"directories\":[],\"files\":[" FILE_OF("a") "]}",
        HEAD ",\"directories\":[],\"files\":[" FILE_OF("a") "]} x",
        HEAD ",\"directories\":[],\"files\":[" FILE_OF("a") "]",
        HEAD ",\"directories\":[],\"files\":[{\"path\":\"a\",\"action\":\"move\",\"before\":\"\",\"after\":\"" HASH_A "\"}]}",
        HEAD ",\"directories\":[],\"files\":[{\"path\":\"a\",\"action\":\"delete\",\"before\":\"\",\"after\":\"" HASH_A "\"}]}",
        HEAD ",\"directories\":[],\"files\":[{\"path\":\"a\",\"action\":\"create\",\"after\":\"" HASH_A "\"}]}"};
    char name[CP_TX_NAME_CAP];
    size_t count = 0U;
    three_files();
    check((bool)(make_plan() && apply(name)), "journal", error.message);
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        put(state, "0001/journal.json", bad[i]);
        refused(recover("0001"), bad[i], "damaged_transaction");
    }
    check((bool)(cp_tx_checkpoints(project, checkpoints, &count, &error)
                 && count == 1U && cp_text_is(checkpoints[0].state, "damaged")),
          "journal", "list");
    put(state, "0001/journal.json",
        HEAD ",\"directories\":[\"a\"],\"files\":[" FILE_OF("a/b") "]}");
    check(cp_tx_view(project, "0001", &view, &error), "journal",
          error.message);
    project_is(&wanted, "journal", "content");
}

static void test_numbers(void)
{
    char name[CP_TX_NAME_CAP];
    three_files();
    make_dir(root, "p.copperline");
    make_dir(state, "0998");
    make_dir(state, "notes");
    check((bool)(make_plan() && apply(name) && cp_text_is(name, "0999")),
          "number", error.message);
    /* The undo takes the last number, and gives it back. */
    check((bool)(recover("0999") && cp_text_is(view.name, "0999")), "number",
          error.message);
    refused((bool)(make_plan() && apply(name)), "number", "limit_exceeded");
    project_is(&original, "number", "content");
    /* Another checkpoint cannot get a number at the end of its undo. */
    three_files();
    check((bool)(make_plan() && apply(name)), "number", error.message);
    make_dir(state, "0999");
    refused(recover("0001"), "last number", "limit_exceeded");
    check((bool)!cp_tx_is_pending(project), "last number", "open");
    project_is(&wanted, "last number", "content");
}

/* What nine interrupted preparations leave. The old file in one of them stays. */
static void leave_prepared(void)
{
    char name[] = "prepare-0";
    char path[CP_PATH_CAP];
    make_dir(root, "p.copperline");
    for (unsigned i = 1U; i <= 9U; ++i) {
        name[sizeof name - 2U] = (char)('0' + (int)i);
        make_dir(state, name);
        check(cp_path_join(path, state, name), "leave", name);
        if (i % 3U != 0U) {
            make_dir(path, "before");
            make_dir(path, "after");
            put(path, "after/0001", "copy");
        }
    }
    check(cp_path_join(path, state, "prepare-4"), "leave", "path");
    put(path, "before/0001", "old bytes");
}

/* Interrupted preparations never stop the next change. */
static void test_leftovers(void)
{
    char name[CP_TX_NAME_CAP];
    char path[CP_PATH_CAP];
    three_files();
    leave_prepared();
    check((bool)(make_plan() && apply(name) && cp_text_is(name, "0001")),
          "leftovers", error.message);
    project_is(&wanted, "leftovers", "content");
    check((bool)(cp_path_join(path, state, "prepare-4/before/0001")
                 && cp_platform_entry_kind(path) == CP_ENTRY_FILE),
          "leftovers", "the old file stays");
    check((bool)(cp_path_join(path, state, "prepare-3")
                 && cp_platform_entry_kind(path) == CP_ENTRY_NONE),
          "leftovers", "a copy stays");
}

#ifdef COPPERLINE_TEST_FAULTS

enum { NAMES = 9, MAX_STEPS = 80, RANDOM_CASES = 400 };

static uint32_t random_state; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static unsigned pick(unsigned limit)
{
    random_state ^= random_state << 13U;
    random_state ^= random_state >> 17U;
    random_state ^= random_state << 5U;
    return random_state % limit;
}

static void describe(char out[96], const char *what, unsigned first, // NOLINT(bugprone-easily-swappable-parameters)
                     unsigned second)
{
    CpText text;
    cp_text_init(&text, out, 96U);
    cp_text_add(&text, what);
    cp_text_char(&text, ' ');
    cp_text_uint(&text, first);
    cp_text_char(&text, ' ');
    cp_text_uint(&text, second);
}

/* Stop the apply at each step, and stop each recovery at each step. */
static void test_each_stop(void)
{
    char name[CP_TX_NAME_CAP];
    char label[96];
    bool applied = false;
    unsigned stops = 0U;
    for (unsigned stop = 1U; stop < (unsigned)MAX_STEPS && !applied; ++stop) {
        bool recovered = false;
        for (unsigned again = 1U; again < (unsigned)MAX_STEPS && !recovered;
             ++again) {
            describe(label, "stop", stop, again);
            three_files();
            check(make_plan(), label, error.message);
            cp_tx_test_faults(stop, 0U);
            applied = apply(name);
            cp_tx_test_faults(again, 0U);
            recovered = (bool)(applied || !cp_tx_is_pending(project)
                               || recover(NULL));
            cp_tx_test_faults(0U, 0U);
            if (cp_tx_is_pending(project)) {
                check(recover(NULL), label, error.message);
                check((bool)(view.unknown == 0U
                             && cp_text_is(view.state, "restored")),
                      label, view.state);
            }
            project_is(applied ? &wanted : &original, label, "content");
            stops++;
        }
        check(recovered, label, "the recovery has no end");
    }
    check((bool)(applied && stops > 60U), "stop", "each step");
}

/* A failure at each step of the apply. The project is as before, and the next
 * apply works. */
static void test_each_failure(void)
{
    char name[CP_TX_NAME_CAP];
    char label[96];
    bool applied = false;
    for (unsigned fail = 1U; fail < (unsigned)MAX_STEPS && !applied; ++fail) {
        describe(label, "fail", fail, 0U);
        three_files();
        check(make_plan(), label, error.message);
        cp_tx_test_faults(0U, fail);
        applied = apply(name);
        cp_tx_test_faults(0U, 0U);
        check((bool)!cp_tx_is_pending(project), label, "pending");
        project_is(applied ? &wanted : &original, label, error.reason);
        check((bool)(applied || apply(name)), label, error.message);
        project_is(&wanted, label, "second apply");
    }
    check(applied, "fail", "each step");
}

/* A stop at each step while all names are in use. The next change works. */
static void test_leftover_stops(void)
{
    char name[CP_TX_NAME_CAP];
    char label[96];
    bool applied = false;
    for (unsigned stop = 1U; stop < 2U * (unsigned)MAX_STEPS && !applied;
         ++stop) {
        describe(label, "leftover stop", stop, 0U);
        three_files();
        leave_prepared();
        check(make_plan(), label, error.message);
        cp_tx_test_faults(stop, 0U);
        applied = apply(name);
        cp_tx_test_faults(0U, 0U);
        if (cp_tx_is_pending(project)) {
            check(recover(NULL), label, error.message);
        }
        project_is(applied ? &wanted : &original, label, "content");
        check((bool)(applied || (make_plan() && apply(name))), label,
              error.message);
    }
    check(applied, "leftover stop", "each step");
}

/* A flush that fails does not leave a change behind. */
static void test_flush(void)
{
    char name[CP_TX_NAME_CAP];
    three_files();
    check(make_plan(), "flush", error.message);
    cp_test_fail_next_flush();
    refused(apply(name), "flush", "state_unavailable");
    cp_test_fail_next_flush();
    refused(apply(name), "flush", "prepare_failed");
    project_is(&original, "flush", "content");
    check((bool)(apply(name) && cp_text_is(name, "0001")), "flush",
          error.message);
}

static const char *const random_names[NAMES] = {"a.kicad_sch", "b.kicad_sch",
    "p.kicad_pro", "sub/a.kicad_sch", "sub/b.kicad_sch", "sub/deep/c.txt",
    "other/a.kicad_sch", "other/x/y.txt", "z"};

static void random_tree(const char *directory)
{
    static const char *const dirs[] = {"sub", "sub/deep", "other", "other/x"};
    char text[] = "text 0";
    for (size_t i = 0U; i < sizeof dirs / sizeof dirs[0]; ++i) {
        make_dir(directory, dirs[i]);
    }
    for (size_t i = 0U; i < (size_t)NAMES; ++i) {
        if (pick(3U) > 0U) {
            text[sizeof text - 2U] = (char)('0' + (int)pick(4U));
            put(directory, random_names[i], text);
        }
    }
    /* Only the directories with a file stay. */
    for (size_t i = sizeof dirs / sizeof dirs[0]; i > 0U; --i) {
        char path[CP_PATH_CAP];
        if (cp_path_join(path, directory, dirs[i - 1U])) {
            (void)cp_platform_rmdir(path);
        }
    }
}

/* A person changes one file after the interruption. Return its index. */
static size_t random_person(bool *removed)
{
    const size_t index = (size_t)pick((unsigned)NAMES);
    char path[CP_PATH_CAP];
    char parent[CP_PATH_CAP];
    *removed = (bool)(pick(4U) == 0U);
    if (!cp_path_join(path, project, random_names[index])
        || !cp_path_dirname(parent, path)
        || cp_platform_entry_kind(parent) != CP_ENTRY_DIR) {
        return (size_t)NAMES;
    }
    if (*removed) {
        take(project, random_names[index]);
    } else {
        put(project, random_names[index], "the work of a person");
    }
    return index;
}

static const char *hash_of(const CpProjectFiles *files, const char *name)
{
    const size_t at = cp_project_files_find(files, name);
    return at < files->count ? files->hashes[at] : "";
}

/* If a file of the plan is not back and its old bytes were in the transaction,
 * then they are still there. */
static void check_old_bytes(const CpTxPlace places[NAMES], const char *label)
{
    for (size_t i = 0U; i < view.plan.count && i < (size_t)NAMES; ++i) {
        const CpTxEntry *entry = &view.plan.entries[i];
        char number[] = "0000";
        char relative[CP_PATH_CAP];
        char path[CP_PATH_CAP];
        char hash[CP_SHA256_CAP] = {0};
        if (entry->action == CP_TX_CREATE || places[i] == CP_TX_AT_BEFORE
            || cp_text_is(hash_of(&now, entry->path), entry->before)) {
            continue;
        }
        number[3] = (char)('0' + (int)i);
        check((bool)(cp_copy(relative, sizeof relative, view.name)
                     && cp_append(relative, sizeof relative, "/before/")
                     && cp_append(relative, sizeof relative, number)
                     && cp_path_join(path, state, relative)
                     && cp_project_file_hash(state, path, hash)
                     && cp_text_is(hash, entry->before)), label, entry->path);
    }
}

static void random_recovery(const char *label)
{
    CpTxPlace places[NAMES] = {CP_TX_AT_BEFORE};
    bool removed = false;
    size_t person = (size_t)NAMES;
    check(cp_tx_view(project, NULL, &view, &error), label, error.message);
    for (size_t i = 0U; i < view.plan.count && i < (size_t)NAMES; ++i) {
        places[i] = view.places[i];
    }
    if (pick(2U) == 0U) {
        person = random_person(&removed);
    }
    for (unsigned i = 0U; i < 4U && cp_tx_is_pending(project); ++i) {
        cp_tx_test_faults(pick(24U) + 1U, 0U);
        (void)recover(NULL);
    }
    cp_tx_test_faults(0U, 0U);
    if (cp_tx_is_pending(project)) {
        check(recover(NULL), label, error.message);
    }
    read_files(project, &now);
    for (size_t i = 0U; i < (size_t)NAMES; ++i) {
        const char *found = hash_of(&now, random_names[i]);
        const char *old = hash_of(&original, random_names[i]);
        if (i != person) {
            check(cp_text_is(found, old), label, random_names[i]);
        } else if (removed) {
            check((bool)(found[0] == '\0' || cp_text_is(found, old)), label,
                  random_names[i]);
        } else {
            check((bool)(found[0] != '\0' && !cp_text_is(found, old)
                         && !cp_text_is(found,
                                hash_of(&wanted, random_names[i]))),
                  label, "the file of a person");
        }
    }
    if (cp_tx_view(project, "0001", &view, &error)) {
        check_old_bytes(places, label);
    }
}

/* Random projects, changes, interruptions and work of a person. */
static void test_random(void)
{
    char name[CP_TX_NAME_CAP];
    char label[96];
    for (unsigned i = 0U; i < (unsigned)RANDOM_CASES; ++i) {
        random_state = 2463534242U + i * 7919U;
        describe(label, "random", i, 0U);
        /* A part of the cases waits for the disk, as a person does. */
        skip_flush((bool)(i % 64U != 0U));
        start();
        random_tree(project);
        random_tree(content);
        check(make_plan(), label, error.message);
        if (plan.count == 0U) {
            continue;
        }
        cp_tx_test_faults(pick(3U) == 0U ? 0U : pick(60U) + 1U,
                          pick(3U) == 0U ? pick(40U) + 1U : 0U);
        const bool applied = apply(name);
        cp_tx_test_faults(0U, 0U);
        if (applied) {
            project_is(&wanted, label, "applied");
            cp_tx_test_faults(pick(40U) + 1U, 0U);
            (void)recover(name);
            cp_tx_test_faults(0U, 0U);
        }
        if (cp_tx_is_pending(project)) {
            random_recovery(label);
        } else {
            read_files(project, &now);
            check((bool)(cp_text_is(now.digest, original.digest)
                         || (applied && cp_text_is(now.digest, wanted.digest))),
                  label, "content");
        }
    }
}

/* Another process that renames transactions while this one reads them without the
 * lock. The hook has no context, so its orders are here. */
typedef struct {
    /* The look with this number, or each look with this rest of the division by
     * the number of looks in one attempt. */
    unsigned at;
    bool repeat;
    /* Pairs of names: from, to. */
    const char *names[6];
    /* NULL, or the looks count only after this entry exists. */
    const char *after;
    /* The other process also puts the old files back. */
    bool restored;
    unsigned count;
    unsigned moved;
} Renames;

enum { LOOKS = 4, MAX_LOOKS_SEEN = 64 };

static Renames renames; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpContext context; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char report_text[32768]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static bool rename_tx(const char *from, const char *to) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpDirRef parent;
    CpDirRef dir;
    CpDirIdentity owned = {0U, 0U};
    cp_platform_dir_init(&parent);
    cp_platform_dir_init(&dir);
    const bool good = (bool)(cp_platform_dir_open(&parent, state)
        && cp_platform_dir_open_at(&parent, from, &dir)
        && cp_platform_dir_identity_ref(&dir, &owned)
        && cp_platform_publish(&parent, from, &dir, &owned, to));
    const bool closed = cp_platform_dir_close(&dir);
    return (bool)(cp_platform_dir_close(&parent) && closed && good);
}

static bool exists_in_state(const char *name)
{
    char path[CP_PATH_CAP];
    return (bool)(cp_path_join(path, state, name)
                  && cp_platform_entry_kind(path) != CP_ENTRY_NONE);
}

/* Windows refuses the rename while the reader has a file or a directory in the
 * transaction open. Then nothing changes at this look. */
static void rename_at_look(void)
{
    if (renames.count == 0U && renames.after != NULL
        && !exists_in_state(renames.after)) {
        return;
    }
    renames.count++;
    const bool now_due = renames.repeat
        ? (bool)(renames.count % (unsigned)LOOKS == renames.at)
        : (bool)(renames.count == renames.at);
    size_t done = 0U;
    bool good = now_due;
    while (good && done + 1U < 6U && renames.names[done] != NULL) {
        good = rename_tx(renames.names[done], renames.names[done + 1U]);
        done += good ? 2U : 0U;
    }
    if (now_due && !good) {
        for (; done > 0U; done -= 2U) {
            check(rename_tx(renames.names[done - 1U], renames.names[done - 2U]),
                  "rename", "back");
        }
        return;
    }
    renames.moved += (unsigned)(done / 2U);
    if (now_due && renames.restored) {
        put(state, "pending/state-restored", "\n");
    }
}

static void start_renames(unsigned at, bool repeat, const char *from, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *to)
{
    renames = (Renames){at, repeat, {from, to, NULL, NULL, NULL, NULL}, NULL,
                        false, 0U, 0U};
    cp_error_clear(&error);
    cp_tx_test_look(rename_at_look, NULL);
}

/* Leave an open transaction with three files, as a process that still works. */
static void open_three(const char *label)
{
    char name[CP_TX_NAME_CAP];
    three_files();
    check(make_plan(), label, error.message);
    cp_tx_test_faults(14U, 0U);
    check((bool)(!apply(name) && cp_tx_is_pending(project)), label, "open");
    cp_tx_test_faults(0U, 0U);
}

/* Another complete transaction, with one file. */
static void put_second(const char *name)
{
    char path[CP_PATH_CAP];
    make_dir(state, name);
    check(cp_path_join(path, state, name), "second", name);
    make_dir(path, "before");
    make_dir(path, "after");
    put(path, "journal.json",
        HEAD ",\"directories\":[],\"files\":[" FILE_OF("a") "]}");
}

/* The open transaction completes at the look, and maybe another one opens. The
 * last look is after the read, so its result is that of the time before. */
static bool view_at_look(unsigned at, bool next, const char *journal)
{
    char label[96];
    describe(label, next ? "next view" : "view", at, 0U);
    open_three(label);
    if (next) {
        put_second("second");
    }
    if (journal != NULL) {
        put(state, "pending/journal.json", journal);
    }
    start_renames(at, false, "pending", "0001");
    renames.names[2] = next ? "second" : NULL;
    renames.names[3] = next ? "pending" : NULL;
    const bool good = cp_tx_view(project, NULL, &view, &error);
    cp_tx_test_look(NULL, NULL);
    if (renames.moved == 0U || at == (unsigned)LOOKS) {
        check((bool)(journal != NULL
                     ? !good && cp_text_is(error.reason, "damaged_transaction")
                     : good && view.plan.count == 3U), label, error.reason);
    } else if (next) {
        check((bool)(good && cp_text_is(view.name, "pending")
                     && view.plan.count == 1U), label, error.reason);
    } else {
        refused(good, label, "no_transaction");
    }
    return (bool)(renames.count >= at);
}

/* The list has the checkpoint with its name of that moment, or not at all while
 * its undo is open. */
static bool list_at_look(unsigned at, const char *to)
{
    char name[CP_TX_NAME_CAP];
    char label[96];
    size_t count = 0U;
    const bool undo = cp_text_is(to, "pending");
    describe(label, undo ? "undo list" : "list", at, 0U);
    three_files();
    check((bool)(make_plan() && apply(name)), label, error.message);
    start_renames(at, false, "0001", to);
    renames.restored = undo;
    const bool good = cp_tx_checkpoints(project, checkpoints, &count, &error);
    const bool seen = (bool)(renames.count >= at);
    const bool changed = (bool)(renames.moved > 0U && at < (unsigned)LOOKS);
    cp_tx_test_look(NULL, NULL);
    check(good, label, error.reason);
    if (undo && changed) {
        check((bool)(count == 0U), label, "an open undo is in the list");
        return seen;
    }
    check((bool)(count == 1U && cp_text_is(checkpoints[0].state, "applied")
                 && cp_text_is(checkpoints[0].name,
                               changed ? to : "0001")
                 && checkpoints[0].files == 3U), label, checkpoints[0].state);
    return seen;
}

/* A view of a checkpoint whose undo starts at the look. */
static void undo_at_look(unsigned at)
{
    char name[CP_TX_NAME_CAP];
    char label[96];
    describe(label, "undo view", at, 0U);
    three_files();
    check((bool)(make_plan() && apply(name)), label, error.message);
    start_renames(at, false, "0001", "pending");
    const bool good = cp_tx_view(project, "0001", &view, &error);
    cp_tx_test_look(NULL, NULL);
    if (renames.moved > 0U && at < (unsigned)LOOKS) {
        refused(good, label, "no_transaction");
    } else {
        check((bool)(good && view.plan.count == 3U), label, error.reason);
    }
}

/* The name gets another directory in each attempt. The read must stop. */
static void test_endless_renames(void)
{
    size_t count = 0U;
    open_three("endless");
    put_second("second");
    start_renames(2U, true, "pending", "third");
    renames.names[2] = "second";
    renames.names[3] = "pending";
    renames.names[4] = "third";
    renames.names[5] = "second";
    refused(cp_tx_view(project, NULL, &view, &error), "endless view",
            "transaction_busy");
    check((bool)(renames.count <= (unsigned)MAX_LOOKS_SEEN
                 && view.name[0] == '\0'), "endless view", "looks");
    cp_tx_test_look(NULL, NULL);
    check((bool)(rename_tx("pending", "0001")), "endless", "rename");
    start_renames(2U, true, "0001", "third");
    renames.names[2] = "second";
    renames.names[3] = "0001";
    renames.names[4] = "third";
    renames.names[5] = "second";
    refused(cp_tx_checkpoints(project, checkpoints, &count, &error),
            "endless list", "transaction_busy");
    check((bool)(renames.count <= (unsigned)MAX_LOOKS_SEEN && count == 0U),
          "endless list", "looks");
    cp_tx_test_look(NULL, NULL);
}

/* Damage that stays is damage, also when each look is there. */
static void test_real_damage(void)
{
    size_t count = 0U;
    open_three("damage");
    start_renames(0U, false, "pending", "0001");
    put(state, "pending/journal.json", "{}");
    refused(cp_tx_view(project, NULL, &view, &error), "damaged journal",
            "damaged_transaction");
    take(state, "pending/journal.json");
    refused(cp_tx_view(project, NULL, &view, &error), "no journal",
            "damaged_transaction");
    check(rename_tx("pending", "0001"), "damage", "rename");
    check((bool)(cp_tx_checkpoints(project, checkpoints, &count, &error)
                 && count == 1U && cp_text_is(checkpoints[0].state, "damaged")),
          "damaged checkpoint", "list");
    make_dir(state, "pending");
    refused(cp_tx_view(project, NULL, &view, &error), "empty directory",
            "damaged_transaction");
    check(rename_tx("pending", "kept"), "damage", "rename");
    put(state, "pending", "a file");
    refused(cp_tx_view(project, NULL, &view, &error), "a file",
            "damaged_transaction");
    cp_tx_test_look(NULL, NULL);
}

/* The command 'copperline tx' for the project. The result is its exit code. */
static int run_report(const char *digest)
{
    char command[] = "copperline";
    char tx[] = "tx";
    char recovery[] = "--recover";
    char option[] = "--checkpoint";
    char name[] = "0001";
    char value[CP_SHA256_CAP];
    char *arguments[] = {command, tx, project, option, name, recovery, value,
                         NULL};
    size_t length = 0U;
    FILE *file = tmpfile();
    report_text[0] = '\0';
    if (file == NULL || !cp_copy(value, sizeof value,
                                 digest == NULL ? "" : digest)) {
        check(false, "report", "file");
        return -1;
    }
    const int result = cp_tx_cli_run(digest == NULL ? 3 : 7, arguments,
                                     &context, file);
    if (fseek(file, 0L, SEEK_SET) == 0) {
        length = fread(report_text, 1U, sizeof report_text - 1U, file);
    }
    report_text[length] = '\0';
    check((bool)(fclose(file) == 0 && length > 0U), "report", "text");
    return result;
}

static bool reports(const char *text)
{
    return (bool)(strstr(report_text, text) != NULL);
}

#define OPEN_ONE "\"transaction\":{\"name\":\"pending\""
#define ITEM(name) "{\"name\":\"" name "\",\"state\":"

/* Another process completes, or starts an undo, at one moment of the report. The
 * moved transaction is open or in the list, and never both or none of them. Only
 * a change after the last read can be absent. */
static bool report_at_look(unsigned at, bool undo)
{
    char name[CP_TX_NAME_CAP];
    char label[96];
    describe(label, undo ? "undo report" : "report", at, 0U);
    if (undo) {
        three_files();
        check((bool)(make_plan() && apply(name)), label, error.message);
    } else {
        open_three(label);
    }
    put_second("0009");
    start_renames(at, false, undo ? "0001" : "pending",
                  undo ? "pending" : "0010");
    const int result = run_report(NULL);
    const bool later = (bool)(renames.moved > 0U && renames.count > at);
    cp_tx_test_look(NULL, NULL);
    const bool open = reports(OPEN_ONE);
    const bool listed = reports(undo ? ITEM("0001") : ITEM("0010"));
    check((bool)(result == 0 && reports(ITEM("0009")) && open != listed), label,
          report_text);
    check((bool)(open == (undo == later)), label, "the state before");
    return (bool)(renames.count >= at);
}

/* Two transactions exchange their names, so only the directories differ. */
static bool exchange_at_look(unsigned at)
{
    char label[96];
    describe(label, "exchange report", at, 0U);
    open_three(label);
    put_second("0009");
    start_renames(at, false, "pending", "third");
    renames.names[2] = "0009";
    renames.names[3] = "pending";
    renames.names[4] = "third";
    renames.names[5] = "0009";
    const int result = run_report(NULL);
    cp_tx_test_look(NULL, NULL);
    check((bool)(result == 0 && reports(OPEN_ONE)
                 && reports("\"path\":\"a\"") == reports("\"files\":3}")),
          label, report_text);
    return (bool)(renames.count >= at);
}

static bool number_name(unsigned number, char out[CP_TX_NAME_CAP])
{
    CpText text;
    cp_text_init(&text, out, CP_TX_NAME_CAP);
    cp_text_add(&text, number < 10U ? "000" : "00");
    cp_text_uint(&text, number);
    return (bool)!text.failed;
}

/* The only checkpoint gets the next number in each attempt, always between the
 * look for "pending" and the second list. */
static void number_at_look(void)
{
    char from[CP_TX_NAME_CAP];
    char to[CP_TX_NAME_CAP];
    renames.count++;
    if (renames.count % ((unsigned)LOOKS * 2U + 2U) != 0U) {
        return;
    }
    renames.moved++;
    check(number_name(renames.moved, from), "number", "name");
    check(number_name(renames.moved + 1U, to), "number", "name");
    check(rename_tx(from, to), "number", from);
}

static void test_endless_reports(void)
{
    char name[CP_TX_NAME_CAP];
    char digest[CP_SHA256_CAP];
    three_files();
    check((bool)(make_plan() && apply(name)), "endless report", error.message);
    start_renames(0U, false, NULL, NULL);
    cp_tx_test_look(number_at_look, NULL);
    check((bool)(run_report(NULL) == 3 && reports("\"transaction_busy\"")
                 && reports("\"checkpoints\":null")
                 && reports("\"transaction\":null") && renames.moved == 8U),
          "endless report", report_text);
    cp_tx_test_look(NULL, NULL);
    /* The recovery is done before the list becomes endless. */
    three_files();
    check((bool)(make_plan() && apply(name)
                 && cp_tx_view(project, "0001", &view, &error)
                 && cp_copy(digest, sizeof digest, view.digest)),
          "recovery", error.message);
    put_second("second");
    start_renames(2U, true, "0001", "third");
    renames.names[2] = "second";
    renames.names[3] = "0001";
    renames.names[4] = "third";
    renames.names[5] = "second";
    renames.after = "0001/state-restored";
    check((bool)(run_report(digest) == 0 && reports("\"ok\":true")
                 && reports("The recovery is complete")
                 && reports("\"checkpoints\":null")
                 && reports("\"error\":null") && renames.moved > 0U),
          "recovery", report_text);
    cp_tx_test_look(NULL, NULL);
    project_is(&original, "recovery", "content");
}

/* The moves of a change with the three files, in their order. An undo makes them
 * in the other order and direction. The position is the number of moves that are
 * done, and the hook has no context. */
typedef struct {
    const char *from;
    const char *from_name;
    const char *to;
    const char *to_name;
} Move;

enum { MOVES = 4, FILE_LOOKS = 6 };

static const Move moves[MOVES] = {
    {"p", "gone.kicad_sch", "p.copperline/pending/before", "0000"},
    {"p", "p.kicad_sch", "p.copperline/pending/before", "0001"},
    {"p.copperline/pending/after", "0001", "p", "p.kicad_sch"},
    {"p.copperline/pending/after", "0002", "p/sub/deep", "new.kicad_sch"}};

typedef struct {
    /* The look between two reads of a file, or the look of each view. */
    unsigned at;
    bool repeat;
    /* The next position after the look. A repeated look goes back and forth. */
    unsigned target;
    unsigned position;
    unsigned count;
    unsigned moved;
} Mover;

static Mover mover; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void make_move(const Move *move, bool forward)
{
    char path[CP_PATH_CAP];
    CpDirRef from;
    CpDirRef to;
    cp_platform_dir_init(&from);
    cp_platform_dir_init(&to);
    bool good = (bool)(cp_path_join(path, root, forward ? move->from : move->to)
                       && cp_platform_dir_open(&from, path));
    good = (bool)(good && cp_path_join(path, root,
                                       forward ? move->to : move->from)
        && cp_platform_dir_open(&to, path)
        && cp_platform_file_move_at(&from,
               forward ? move->from_name : move->to_name, &to,
               forward ? move->to_name : move->from_name));
    const bool closed = cp_platform_dir_close(&from);
    check((bool)(cp_platform_dir_close(&to) && closed && good), "move",
          move->from_name);
}

static void move_to(unsigned target)
{
    while (mover.position < target) {
        make_move(&moves[mover.position], true);
        mover.position++;
    }
    while (mover.position > target) {
        mover.position--;
        make_move(&moves[mover.position], false);
    }
}

static void move_at_look(void)
{
    mover.count++;
    if (mover.repeat ? mover.count % (unsigned)FILE_LOOKS == mover.at
                     : mover.count == mover.at) {
        const unsigned last = mover.position;
        move_to(mover.target);
        mover.target = mover.repeat ? last : mover.target;
        mover.moved++;
    }
}

/* One move back in each view, between the reads of the replaced file. */
static void walk_back_at_look(void)
{
    mover.count++;
    if (mover.count % (unsigned)FILE_LOOKS == 3U && mover.position > 0U) {
        move_to(mover.position - 1U);
    }
}

static bool place_is(const char *path, const char *action, const char *place) // NOLINT(bugprone-easily-swappable-parameters)
{
    char wanted_text[128];
    CpText text;
    cp_text_init(&text, wanted_text, sizeof wanted_text);
    cp_text_add(&text, "\"path\":\"");
    cp_text_add(&text, path);
    cp_text_add(&text, "\",\"action\":\"");
    cp_text_add(&text, action);
    cp_text_add(&text, "\",\"place\":\"");
    cp_text_add(&text, place);
    cp_text_char(&text, '"');
    return (bool)(!text.failed && reports(wanted_text));
}

/* The places of the report are those of the position. */
static bool places_are(unsigned position, bool person)
{
    static const char *const replaced[] = {"before", "before", "moved", "after",
                                           "after"};
    return (bool)(place_is("gone.kicad_sch", "delete",
                           position > 0U ? "after" : "before")
        && place_is("p.kicad_sch", "replace",
                    person ? "unknown" : replaced[position])
        && place_is("sub/deep/new.kicad_sch", "create",
                    position > 3U ? "after" : "before")
        && reports("leave_for_review") == person
        && reports(person ? "\"unknown\":1" : "\"unknown\":0"));
}

/* Another process moves files from one position to another one between two reads
 * of a file. The report has one of the two positions, and only a move after the
 * first view can be absent. */
static void files_at_looks(unsigned from, unsigned to, bool person) // NOLINT(bugprone-easily-swappable-parameters)
{
    bool more = true;
    unsigned at = 1U;
    for (; at <= (unsigned)MAX_LOOKS_SEEN && more; ++at) {
        char label[96];
        describe(label, person ? "person" : "files", from * 10U + to, at);
        move_to(from);
        mover.at = at;
        mover.repeat = false;
        mover.target = to;
        mover.count = 0U;
        cp_tx_test_look(NULL, move_at_look);
        const int result = run_report(NULL);
        cp_tx_test_look(NULL, NULL);
        more = (bool)(mover.count >= at);
        check((bool)(result == 0
                     && ((more && places_are(to, person))
                         || ((!more || at > (unsigned)FILE_LOOKS)
                             && places_are(from, person)))), label,
              report_text);
    }
    check((bool)(!more && at == 2U * (unsigned)FILE_LOOKS + 2U), "files",
          "looks");
}

static void test_moved_files(void)
{
    char name[CP_TX_NAME_CAP];
    three_files();
    check((bool)(make_plan() && apply(name) && rename_tx("0001", "pending")),
          "files", error.message);
    mover = (Mover){0U, false, 0U, (unsigned)MOVES, 0U, 0U};
    for (unsigned i = 0U; i < (unsigned)MOVES; ++i) {
        files_at_looks(i, i + 1U, false);
        files_at_looks(i + 1U, i, false);
    }
    files_at_looks(0U, (unsigned)MOVES, false);
    files_at_looks((unsigned)MOVES, 0U, false);
    files_at_looks(3U, 1U, false);
    /* Two views see another move of the same file. Each of the two makes the place
     * unknown, so equal places do not show that the file did not move. */
    move_to(3U);
    mover.count = 0U;
    cp_tx_test_look(NULL, walk_back_at_look);
    check((bool)(run_report(NULL) == 0 && places_are(0U, false)), "walk back",
          report_text);
    cp_tx_test_look(NULL, NULL);
    /* One move in each view, for all time. */
    move_to((unsigned)MOVES);
    mover = (Mover){1U, true, 3U, (unsigned)MOVES, 0U, 0U};
    cp_tx_test_look(NULL, move_at_look);
    check((bool)(run_report(NULL) == 3 && reports("\"transaction_busy\"")
                 && reports("\"transaction\":null")
                 && reports("\"checkpoints\":null") && mover.moved == 16U),
          "endless files", report_text);
    cp_tx_test_look(NULL, NULL);
    /* A file with the work of a person stays unknown, also during a move. */
    move_to((unsigned)MOVES);
    put(project, "p.kicad_sch", "work of a person");
    files_at_looks((unsigned)MOVES, 3U, true);
    files_at_looks(3U, (unsigned)MOVES, true);
}

/* The first change of the project starts at a look, and its only file is that of
 * the project. With done, it is complete at once. */
static const char *first_name; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void start_first_change(void)
{
    renames.count++;
    if (renames.count == renames.at) {
        check(rename_tx("ready", first_name), "first change", "rename");
        take(project, "p.kicad_pro");
        renames.moved++;
    }
}

static bool first_change_at_look(unsigned at, const char *name)
{
    char label[96];
    const bool open = cp_text_is(name, "pending");
    describe(label, open ? "first change" : "first checkpoint", at, 0U);
    start();
    put(project, "p.kicad_pro", "{}");
    put(project, "p.kicad_sch", "root");
    make_dir(root, "p.copperline");
    put_second("ready");
    start_renames(at, false, NULL, NULL);
    first_name = name;
    cp_tx_test_look(start_first_change, NULL);
    const int result = run_report(NULL);
    cp_tx_test_look(NULL, NULL);
    const bool later = (bool)(renames.moved > 0U && renames.count > at);
    check((bool)(result == 0
                 && reports(open ? OPEN_ONE : ITEM("0001")) == later), label,
          report_text);
    return (bool)(renames.count >= at);
}

/* The files of a first change are not in the project, but the project is good. */
static void test_first_change(void)
{
    unsigned at = 1U;
    while (at <= (unsigned)MAX_LOOKS_SEEN && first_change_at_look(at, "pending")) {
        (void)first_change_at_look(at, "0001");
        at++;
    }
    check((bool)(at > 4U), "first change", "looks");
    start();
    check((bool)(run_report(NULL) == 2 && reports("\"missing_project\"")),
          "no project", report_text);
}

/* The whole report is the state of one moment. */
static void test_reports(void)
{
    bool more = true;
    unsigned at = 1U;
    for (; at <= (unsigned)MAX_LOOKS_SEEN && more; ++at) {
        const bool complete = report_at_look(at, false);
        const bool undo = report_at_look(at, true);
        const bool exchange = exchange_at_look(at);
        more = (bool)(complete || undo || exchange);
    }
    check((bool)(!more && at > (unsigned)LOOKS * 4U), "reports", "looks");
    test_endless_reports();
    test_moved_files();
    test_first_change();
}

/* A report reads without the lock, so another process can complete, undo or open
 * a transaction at each moment of the read (#159). */
static void test_renames_during_read(void)
{
    unsigned at = 1U;
    while (at <= (unsigned)MAX_LOOKS_SEEN && view_at_look(at, false, NULL)) {
        (void)view_at_look(at, true, NULL);
        (void)view_at_look(at, false, "{}");
        (void)list_at_look(at, "0002");
        (void)list_at_look(at, "pending");
        undo_at_look(at);
        at++;
    }
    check((bool)(at == (unsigned)LOOKS + 1U), "looks", "number");
    test_endless_renames();
    test_real_damage();
    test_reports();
}
#endif

int main(void)
{
    if (!cp_unit_root(root, "copperline-tx")
        || !cp_path_join(project, root, "p")
        || !cp_path_join(content, root, "c")
        || !cp_path_join(state, root, "p.copperline")) {
        return 1;
    }
#ifdef COPPERLINE_TEST_FAULTS
    /* unit_project_tx does the first tests with each flush. Here the tests repeat the same steps
     * some thousand times, and the flushes were 99% of the time: 419 seconds on a busy disk and
     * 4 seconds in memory. So on Linux, only a part of test_random waits for the disk. */
    skip_flush(true);
#endif
#ifdef _WIN32
    test_clear();
#endif
    test_plan();
    test_apply();
    test_notice();
    test_changed_undo();
    test_refusals();
    test_bad_plans();
    test_journals();
    test_numbers();
    test_leftovers();
#ifdef COPPERLINE_TEST_FAULTS
    test_each_stop();
    test_each_failure();
    test_leftover_stops();
    test_flush();
    test_random();
    skip_flush(true);
    test_renames_during_read();
    skip_flush(false);
#endif
    clear(root);
    if (clear_waits > 0U && printf("waits of the clear: %u\n", clear_waits) < 0) {
        return 1;
    }
    if (failures == 0 && printf("PASS unit_project_tx\n") < 0) {
        return 1;
    }
    return failures == 0 ? 0 : 1;
}
