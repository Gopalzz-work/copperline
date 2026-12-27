#ifndef COPPERLINE_PROJECT_TX_H
#define COPPERLINE_PROJECT_TX_H

#include <stdbool.h>
#include <stddef.h>
#include "platform/platform.h"
#include "project_files.h"
#include "status.h"

/* A transaction that changes several files of one project in place.
 *
 * The state directory is "<project directory>.copperline", next to the
 * project, so that KiCad and a copy of the project never see it. An open
 * transaction is in "pending". A finished one is a checkpoint with a number.
 *
 * No step replaces or deletes the bytes of a file. The old file moves to the
 * transaction directory, and the new file moves to its place. Both moves refuse
 * an existing destination. Thus the place of each file shows how far an
 * interrupted transaction came, and a file with other bytes than the journal
 * states is never touched. */
enum {
    CP_TX_MAX_ENTRIES = CP_MAX_TREE_FILES,
    CP_TX_MAX_CHECKPOINTS = 999,
    CP_TX_NAME_CAP = 32
};

typedef enum {
    CP_TX_REPLACE = 0,
    CP_TX_CREATE = 1,
    CP_TX_DELETE = 2
} CpTxAction;

/* before is empty for a new file. after is empty for a deleted file. */
typedef struct {
    char path[CP_SHEET_FILE_CAP];
    CpTxAction action;
    char before[CP_SHA256_CAP];
    char after[CP_SHA256_CAP];
} CpTxEntry;

typedef struct {
    /* The purpose, for example "edit". */
    char kind[16];
    /* The digest of the confirmed preview. */
    char preview[CP_SHA256_CAP];
    /* The digest of all files before the change. cp_tx_plan sets it, and only
     * cp_tx_apply uses it. The journal does not have it. */
    char base[CP_SHA256_CAP];
    CpTxEntry entries[CP_TX_MAX_ENTRIES];
    size_t count;
} CpTxPlan;

/* Where one file of a transaction is now. */
typedef enum {
    /* The project has the old file. */
    CP_TX_AT_BEFORE = 0,
    /* The old file is in the transaction and the place is empty. */
    CP_TX_AT_MOVED = 1,
    /* The project has the new file. */
    CP_TX_AT_AFTER = 2,
    /* The project has another file, or a file is missing or damaged. The
     * transaction does not own it, so a recovery leaves it as it is. */
    CP_TX_AT_UNKNOWN = 3
} CpTxPlace;

typedef struct {
    CpTxPlan plan;
    CpTxPlace places[CP_TX_MAX_ENTRIES];
    /* The name of the directory: "pending", or a number such as "0001". */
    char name[CP_TX_NAME_CAP];
    /* "prepared", "applied", "restored" or "review". */
    char state[16];
    size_t unknown;
    /* The digest that confirms a recovery of exactly this state. */
    char digest[CP_SHA256_CAP];
    /* The directory, which keeps its identity when it gets another name. */
    CpDirIdentity directory;
    /* The digest of all that was read for the places. One view without the lock
     * can have files from different moments. Two views one after the other with
     * the same digest and the same facts are the state of one moment. */
    char facts[CP_SHA256_CAP];
} CpTxView;

/* One finished transaction. state is "damaged" when its journal is not good. */
typedef struct {
    char name[CP_TX_NAME_CAP];
    char state[16];
    char kind[16];
    size_t files;
    /* As in CpTxView. Zero when the directory cannot be opened. */
    CpDirIdentity directory;
} CpTxCheckpoint;

/* List each difference between the two file lists as an entry. The caller sets
 * kind and preview. */
bool cp_tx_plan(const CpProjectFiles *before, const CpProjectFiles *after,
                CpTxPlan *plan, CpError *error);

/* Apply the plan to the canonical project directory. content is the canonical
 * directory with the new files under the same names. All files of the project
 * must be those of the plan, no KiCad editor can have the project open, and no
 * other transaction can be open. This is checked again with the lock. If a step fails, the files that this
 * transaction moved go back. checkpoint gets the name of the finished
 * transaction. Two paths that differ only in the case of letters are refused,
 * because some file systems have one file for both. */
bool cp_tx_apply(const char *project, const char *content,
                 const CpTxPlan *plan, char checkpoint[CP_TX_NAME_CAP],
                 CpError *error);

/* Set the error transaction_busy. The result is false. */
bool cp_tx_refuse_busy(CpError *error);
/* True when a transaction is open. */
bool cp_tx_is_pending(const char *project);
/* False with an error when a transaction is open, or when the directory for the
 * transactions cannot be read. */
bool cp_tx_is_settled(const char *project, CpError *error);
/* List the finished transactions by number. This writes nothing and takes no
 * lock. When another process renames a transaction during the read, this reads
 * again, and it stops with an error after a fixed number of reads. */
bool cp_tx_checkpoints(const char *project,
                       CpTxCheckpoint list[CP_TX_MAX_CHECKPOINTS],
                       size_t *count, CpError *error);
/* Read a transaction and find the place of each file. name is NULL or
 * "pending" for the open transaction. This writes nothing and takes no lock. It
 * reads again as cp_tx_checkpoints does. An error leaves view empty. */
bool cp_tx_view(const char *project, const char *name, CpTxView *view,
                CpError *error);
/* A work before the first file moves. The recovery has the lock, its digest is
 * good, and view has the transaction. If the work returns false with an error,
 * the recovery stops, and nothing moved. */
typedef struct {
    bool (*before)(void *context, const CpTxView *view, CpError *error);
    void *context;
} CpTxNotice;

/* Move the old files of the transaction back. digest must be that of a view of
 * the current state. The new files stay in the transaction directory. Unknown
 * files stay in the project, and the state is then "review". A finished
 * transaction becomes the open one first, so an interruption stays visible.
 * The transaction gets the next number at the end, and view has the result.
 * notice is NULL or runs one time, and a refused recovery does not run it. */
bool cp_tx_recover(const char *project, const char *name, const char *digest,
                   const CpTxNotice *notice, CpTxView *view, CpError *error);

#ifdef COPPERLINE_TEST_FAULTS
/* Count the steps that change files. From the step with the number stop, no
 * step runs, as after a crash. The step with the number fail reports a failure
 * one time. 0 is no fault. The command line reads the numbers from
 * COPPERLINE_TEST_TX_STOP and COPPERLINE_TEST_TX_FAIL, and there the process
 * ends at the stop. */
void cp_tx_test_faults(unsigned stop, unsigned fail);
unsigned cp_tx_test_steps(void);
/* Call names at each moment of a read at which another process can rename the
 * transaction, and files between two reads for the place of one file. NULL is no
 * hook. Without the hook names, the command line waits at the
 * moment with the number COPPERLINE_TEST_TX_LOOK. It makes the file
 * COPPERLINE_TEST_TX_GO, and goes on when "pending" appears or goes away. */
void cp_tx_test_look(void (*names)(void), void (*files)(void));
#endif

#endif
