#ifndef COPPERLINE_PROJECT_TX_H
#define COPPERLINE_PROJECT_TX_H

#include <stdbool.h>
#include <stddef.h>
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
} CpTxView;

/* List each difference between the two file lists as an entry. */
bool cp_tx_plan(const CpProjectFiles *before, const CpProjectFiles *after,
                CpTxPlan *plan, CpError *error);

/* Apply the plan to the canonical project directory. content is the canonical
 * directory with the new files under the same names. Each current file must
 * have its hash of the plan, no KiCad editor can have the project open, and no
 * other transaction can be open. If a step fails, the files that this
 * transaction moved go back. checkpoint gets the name of the finished
 * transaction. */
bool cp_tx_apply(const char *project, const char *content,
                 const CpTxPlan *plan, char checkpoint[CP_TX_NAME_CAP],
                 CpError *error);

/* True when an interrupted transaction waits for a recovery. */
bool cp_tx_is_pending(const char *project);
/* Read a transaction and find the place of each file. name is NULL for the
 * open transaction. This writes nothing. */
bool cp_tx_view(const char *project, const char *name, CpTxView *view,
                CpError *error);
/* Move the old files of the transaction back. digest must be that of a view of
 * the current state. The new files stay in the transaction directory. Unknown
 * files stay in the project, and the state is then "review". */
bool cp_tx_recover(const char *project, const char *name, const char *digest,
                   CpTxView *view, CpError *error);

#endif
