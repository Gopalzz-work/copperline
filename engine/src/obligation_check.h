#ifndef COPPERLINE_OBLIGATION_CHECK_H
#define COPPERLINE_OBLIGATION_CHECK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board_report.h"
#include "json_tree.h"
#include "layout_obligation.h"
#include "layout_profile.h"
#include "sink.h"

/* The states of the layout obligations of one board, the failures first.
 * Keep docs/layout-obligations.md in step. */

#define CP_OBL_FILE_SUFFIX ".obligations.jsonl"
#define CP_OBL_PROFILE_SUFFIX ".layout-profile.json"

enum {
    CP_OBL_FINDING_CAP = 16384
};

/* Give the measurement of one obligation, or NULL if this version has no checker
 * for it. A checker that did not run for another reason must not give NULL.
 * The result must stay valid until the next call. */
typedef const CpOblMeasurement *(*CpOblMeasure)(void *context, const CpOblSet *set,
                                                const CpObligation *item);

/* The files of one board and the states: about 115 MB, so it is in
 * cp_command_storage. The set and the profile point into the texts. */
typedef struct {
    CpOblSet set;
    CpLayoutProfile profile;
    CpJsonTree tree;
    CpOblResult result;
    uint8_t states[CP_OBL_MAX_OBLIGATIONS];
    size_t counts[CP_OBL_WAIVED + 1];
    size_t removed;
    size_t unmeasured; /* Not checked, and no checker gave a measurement. */
    size_t blocking; /* Mandatory obligations without a pass or a waiver. */
    bool has_profile;
    char path[CP_PATH_CAP];
    char profile_path[CP_PATH_CAP];
    char problem[40]; /* The reason of the reader of a file. */
    char finding[CP_OBL_FINDING_CAP];
    char profile_text[CP_JSON_TREE_MAX_BYTES + 1];
    char text[CP_OBL_FILE_MAX_BYTES + 1];
} CpOblWork;

/* What the caller asks. number is 0 for all obligations. */
typedef struct {
    uint32_t number;
    uint32_t from;
    uint32_t limit;
    CpOblMeasure measure; /* NULL: nothing is measured. */
    void *context;
} CpOblQuestion;

/* Read the obligations beside the board, and the layout profile if there is
 * one. facts gets the file with the error. */
bool cp_obligation_load(CpOblWork *work, const char *board, CpRefusalFacts *facts,
                        CpError *error);
/* Read only the layout profile. work->has_profile says if there is one. */
bool cp_obligation_load_profile(CpOblWork *work, const char *board, CpRefusalFacts *facts,
                                CpError *error);
/* Give each obligation its state. board_hash is cp_obl_board_hash. Return false
 * if the caller of the engine stopped the operation. */
bool cp_obligation_judge(CpOblWork *work, const CpOblQuestion *question, uint64_t board_hash);
/* True if each active obligation has a result, there is at least one, and none
 * failed. It is not an approval. */
bool cp_obligation_passed(const CpOblWork *work);
/* Read "OB-014". Return 0 for another text. */
uint32_t cp_obligation_number(const char *id);
/* Write the report copperline.board-obligations.v1. work is not used after an
 * error. */
bool cp_obligation_report(CpOblWork *work, const CpOblQuestion *question,
                          const CpBoardResult *result, uint64_t board_hash, CpSink *out);

extern const CpRefusalTable cp_obligation_refusals;

#endif
