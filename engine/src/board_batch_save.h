#ifndef COPPERLINE_BOARD_BATCH_SAVE_H
#define COPPERLINE_BOARD_BATCH_SAVE_H

#include <stdbool.h>
#include <stddef.h>
#include "board_batch.h"
#include "inspect.h"
#include "json_pull.h"
#include "preview_binding.h"
#include "project_files.h"
#include "project_tx.h"
#include "toolchain.h"

/* Save a batch of board edits to the project on the disk.
 *
 *     cp_board_save_preview(...)      the staged project, its report and a digest
 *     cp_eval_run with CP_EVAL_APPLY  exactly this preview, in one transaction
 *     cp_tx_recover                   the undo, and the end of an interruption
 *     cp_board_save_difference(...)   what changed since the preview
 *
 * The preview has the form of a preview of "eval", so the apply, the checks
 * before it and the undo are those of the project transactions. No function
 * here changes a file of the project. */

#define CP_BOARD_SAVE_SCHEMA "copperline.board-edit.v1"

enum {
    /* A transaction permits no larger file. */
    CP_BOARD_SAVE_MAX_BYTES = CP_MAX_TREE_BOARD_BYTES,
    /* The largest report, with CP_BATCH_MAX_EDITS objects. */
    CP_BOARD_REPORT_BYTES = 4194304
};

/* A record beside the board that must change together with it, in the same transaction. name is its
 * path in the project. base is the digest of the file that the new text was made from, or an empty
 * text when there was no file. */
typedef struct {
    const char *name;
    const char *data;
    size_t len;
    const char *base;
} CpBoardSaveRecord;

typedef struct {
    /* The project directory, or its .kicad_pro file. */
    const char *project;
    /* The directory of the preview, or NULL for "<project>.copperline-preview". */
    const char *preview;
    /* The result of cp_toolchain_resolve for this project. */
    const CpToolchain *toolchain;
    /* The board with the applied batch. */
    const CpBoardWorkspace *board;
    const CpBoardBatch *batch;
    /* NULL without a record. */
    const CpBoardSaveRecord *record;
} CpBoardSaveRequest;

/* The structure is large: give it static storage. */
typedef struct {
    char directory[CP_PATH_CAP];
    char preview[CP_PATH_CAP];
    char staged[CP_PATH_CAP];
    char board[CP_SHEET_FILE_CAP];
    char project[CP_SHEET_FILE_CAP];
    CpProjectFiles current;
    CpProjectFiles merged;
    CpPreviewBinding binding;
    CpTxCheckpoint checkpoints[CP_TX_MAX_CHECKPOINTS];
    size_t checkpoint_count;
    /* The hash of the journals of all checkpoints before the preview. A journal has
     * the digest of its preview, and the report has this hash. So the digest of a
     * new preview is not that of a checkpoint that is there. */
    char history[CP_SHA256_CAP];
    /* The digest that confirms the preview. */
    char digest[CP_SHA256_CAP];
    /* A failed cleanup does not replace the first error, which names the directory. */
    CpError ignored;
} CpBoardSave;

/* Write the complete project with the changed board to the place of the
 * preview. The files of the project must be those that the batch was made for.
 * After a failure there is no new preview. context is work storage. */
bool cp_board_save_preview(const CpBoardSaveRequest *request, CpContext *context,
                           CpBoardSave *save, CpError *error);

/* The two steps of cp_board_save_preview: check the files and make the directory
 * of the preview, then write its files. Only the tests use them one by one, to
 * change a file between them. */
bool cp_board_save_start(const CpBoardSaveRequest *request, CpContext *context,
                         CpBoardSave *save, CpError *error);
bool cp_board_save_finish(const CpBoardSaveRequest *request, CpBoardSave *save,
                          CpError *error);

/* applied is the result of cp_board_save_difference: the newest checkpoint of the
 * preview is an apply. The rest is work storage. The structure is large: give it
 * static storage. */
typedef struct {
    bool applied;
    CpBoardSave save;
    CpTxView view;
    CpBoardDigest before;
    CpBoardDigest now;
    CpDigestUndo changes[CP_BATCH_MAX_EDITS];
    size_t change_count;
    uint64_t base;
    CpJsonPull pull;
    char report[CP_BOARD_REPORT_BYTES + 1];
} CpBoardSaveCheck;

/* Compare the board of the project with the board that a preview started from, or
 * with the board of the preview if the newest checkpoint of the preview is an
 * apply. So the difference does not have the changes of the batch. It has them if
 * somebody deleted that checkpoint, or if they came back in another way after an
 * undo. Each checkpoint is read. project and preview are as for
 * cp_board_save_preview. Use it when an apply is refused with stale_preview. */
bool cp_board_save_difference(const char *project, const char *preview,
                              CpContext *context, CpBoardSaveCheck *check,
                              CpBoardDifference *difference, CpError *error);

/* Only the board_batch files use these functions. cp_board_save_stage copies the
 * project with the changed files to the preview and checks the copy.
 * cp_board_save_is_file compares a hash with that of a file in the list. */
bool cp_board_save_stage(const CpBoardSaveRequest *request, CpBoardSave *save,
                         CpError *error);
bool cp_board_save_is_file(const CpProjectFiles *files, const char *name, CpSha256 *hash);
/* The report of the preview, in board_batch_report.c. */
bool cp_board_save_report(const CpBoardSaveRequest *request, CpBoardSave *save,
                          CpError *error);
bool cp_board_save_parse(CpBoardSaveCheck *check, size_t len);

#endif
