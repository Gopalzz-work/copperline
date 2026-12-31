#ifndef COPPERLINE_TX_JOURNAL_H
#define COPPERLINE_TX_JOURNAL_H

#include <stdbool.h>
#include <stddef.h>
#include "platform/platform.h"
#include "project_tx.h"

#define CP_TX_JOURNAL_SCHEMA "copperline.transaction.v1"
#define CP_TX_JOURNAL_FILE "journal.json"

enum {
    CP_TX_MAX_DIRS = CP_MAX_PROJECT_DIRS,
    CP_TX_JOURNAL_BYTES = 524288
};

/* The plan and the directories that the transaction makes in the project, each
 * parent before its child. The file never changes after the transaction
 * starts. */
typedef struct {
    CpTxPlan plan;
    char dirs[CP_TX_MAX_DIRS][CP_SHEET_FILE_CAP];
    size_t dir_count;
} CpTxJournal;

/* Each path is relative and stays in the project, no path occurs again with
 * other letter cases, each hash fits its action, and each directory is a parent
 * of a new file. */
bool cp_tx_journal_ok(const CpTxJournal *journal);
/* Write the new file and flush it. */
bool cp_tx_journal_write(const CpDirRef *dir, const CpTxJournal *journal);
/* Read and check the file. A person can change it, so it is not trusted. */
bool cp_tx_journal_read(const CpDirRef *dir, CpTxJournal *journal);
const char *cp_tx_action_name(CpTxAction action);

#endif
