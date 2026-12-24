#ifndef COPPERLINE_BOARD_PROOF_ANSWER_H
#define COPPERLINE_BOARD_PROOF_ANSWER_H

#include <stdbool.h>
#include <stdint.h>
#include "board_proof.h"
#include "board_report.h"
#include "refusal.h"
#include "sink.h"

/* The short report of a proof, for a person and for an agent. The complete
 * record of cp_proof_write has each file, each check and each finding. */

/* The entries of the page. limit is 0 if the caller gave none. */
typedef struct {
    uint32_t from;
    uint32_t limit;
} CpProofPage;

/* The rules for the errors of the command. */
extern const CpRefusalTable cp_proof_refusals;

/* Write the report as copperline.board-proof-report.v1. If heading has an error,
 * the report has the error in place of the results, and it does not read input and
 * result. */
bool cp_proof_answer(const CpBoardResult *heading, const CpProofInput *input,
                     const CpProofResult *result, const CpProofPage *page,
                     CpSink *sink);

#endif
