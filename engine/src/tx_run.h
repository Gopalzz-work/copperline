#ifndef COPPERLINE_TX_RUN_H
#define COPPERLINE_TX_RUN_H

#include <stdbool.h>
#include <stddef.h>
#include "platform/platform.h"
#include "project_tx.h"
#include "tx_files.h"
#include "tx_journal.h"

#define CP_TX_PENDING "pending"

/* An open transaction with its pinned directories. The state directory has one
 * directory for each transaction:
 *   journal.json   the plan, complete before the directory becomes "pending"
 *   before/<n>     the old file of entry n, after its move
 *   after/<n>      the new file of entry n, before its move
 *   state-<name>   a marker for the end of an apply or of a recovery
 * The rename of the prepared directory to "pending" starts the transaction. A
 * process that changes something has the lock of the state directory. */
typedef struct {
    CpDirRef parent;
    CpDirRef project;
    CpDirRef state;
    CpDirRef tx;
    CpDirRef before;
    CpDirRef after;
    CpDirIdentity owned;
    char project_name[CP_NAME_CAP];
    char state_name[CP_NAME_CAP];
    char state_path[CP_PATH_CAP];
    /* The current name of the transaction directory. */
    char name[CP_TX_NAME_CAP];
    CpTxJournal journal;
    /* Only one process changes a project and its transactions at a time. */
    CpPlatformFile lock;
    bool locked;
} CpTxRun;

/* False when the step must not run. Only a test can cause this. */
bool cp_tx_step(void);
/* True after a simulated crash: do no further work. */
bool cp_tx_stopped(void);
/* A moment in a read without the lock. Another process can rename the
 * transaction here, and a test does so. This does nothing in the product. */
void cp_tx_look(const CpTxRun *run);

/* Pin the project and its state directory. A missing state directory stays
 * closed. The caller closes the object after each result. */
bool cp_tx_run_open(CpTxRun *run, const char *project);
bool cp_tx_run_has_state(const CpTxRun *run);
/* Make and pin the state directory if it is missing. */
bool cp_tx_run_make_state(CpTxRun *run);
/* Lock the state directory until the object closes. CP_DIR_EXISTS: another
 * process has the lock. */
CpDirResult cp_tx_run_lock(CpTxRun *run);
bool cp_tx_run_close(CpTxRun *run);
/* Pin the directory of one transaction. */
bool cp_tx_run_enter(CpTxRun *run, const char *name);
void cp_tx_run_leave(CpTxRun *run);
/* Rename the transaction directory. An existing name is refused. This closes the
 * directories before and after. */
bool cp_tx_run_publish(CpTxRun *run, const char *name);
/* Flush the new name and open before and after again. No file can move before
 * this succeeds: after a power failure, a file in a directory with its earlier
 * name is hard to find. */
bool cp_tx_run_sync(CpTxRun *run);
/* Remove a prepared directory that did not start. */
bool cp_tx_run_discard(CpTxRun *run);
/* Remove each prepared directory that an interruption left. The caller has the
 * lock. A directory with an old file stays for a person. The result is the
 * number of the removed directories. */
size_t cp_tx_run_discard_prepared(const CpTxRun *run);

/* "0001" to "0999". The result is 0 for another text. */
unsigned cp_tx_number(const char *name);
void cp_tx_number_name(unsigned number, char out[CP_TX_NAME_CAP]);
/* The number after the last checkpoint, or 0 when there is none left. list is
 * NULL or gets the numbers in order. */
unsigned cp_tx_next_number(const CpTxRun *run, unsigned *list, size_t *count);

void cp_tx_entry_name(size_t index, char out[CP_TX_NAME_CAP]);
const char *cp_tx_run_state(const CpTxRun *run);
CpTxPlace cp_tx_run_place(const CpTxRun *run, size_t index);
/* The same, and add all that was read to facts, which can be NULL. Without the
 * lock, the file can move between two reads, and the place is then not true. Two
 * reads with equal facts show that it did not move. */
CpTxPlace cp_tx_run_place_facts(const CpTxRun *run, size_t index,
                                CpSha256 *facts);
/* Move one new file into the project, after its old file. */
bool cp_tx_run_swap(CpTxRun *run, size_t index);
/* Make the directories of the journal in the project. */
bool cp_tx_run_make_dirs(CpTxRun *run);
/* Move back each file with a known place. False when a file of this
 * transaction is not at its earlier place. unknown gets the number of the files
 * that stay for a person. */
bool cp_tx_run_restore(CpTxRun *run, size_t *unknown);
/* Write the marker and give the transaction the next number. */
bool cp_tx_run_finish(CpTxRun *run, const char *state);

#endif
