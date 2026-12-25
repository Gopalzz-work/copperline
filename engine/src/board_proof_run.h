#ifndef COPPERLINE_BOARD_PROOF_RUN_H
#define COPPERLINE_BOARD_PROOF_RUN_H

#include <stdbool.h>
#include <stddef.h>
#include "board_drc.h"
#include "board_proof.h"
#include "board_proof_copy.h"
#include "board_proof_env.h"
#include "board_proof_files.h"
#include "board_report.h"
#include "board_rules.h"
#include "inspect.h"
#include "json_pull.h"
#include "kicad_run.h"
#include "status.h"

/* The checks of KiCad for one proof. KiCad works on private copies. */
enum {
    CP_PROOF_SIDES = 2,
    CP_PROOF_RUNS = 3
};

typedef struct {
    const char *board;
    /* An earlier state of the board, or NULL. */
    const char *baseline;
    /* NULL, or the canonical directory that must hold both boards. */
    const char *allowed_root;
} CpProofRequest;

/* One board with its project. The directories are in the private directory:
 * source has the project settings and the rules without a change, and each other
 * one has the complete project of one run. */
typedef struct {
    /* The file name without its directory, and without its type. */
    char board[CP_NAME_CAP];
    char stem[CP_NAME_CAP];
    CpProofFiles files;
    char source[CP_PATH_CAP];
    char runs[CP_PROOF_RUNS][CP_PATH_CAP];
    CpDrcReport reports[CP_PROOF_RUNS];
    char texts[CP_PROOF_RUNS][CP_JSON_PULL_BYTES + 1];
    CpProofReports out;
} CpProofSide;

typedef struct {
    CpContext context;
    CpKicadRun kicad;
    /* The board, and its earlier state. */
    CpProofSide sides[CP_PROOF_SIDES];
    size_t side_count;
    /* The one that the current step works on. */
    size_t side;
    CpDrcWork drc;
    CpJsonPull pull;
    CpProofOutput output;
    char rules_text[CP_RULES_MAX_BYTES + 1];
    size_t rules_len;
    char project_text[CP_MAX_PROJECT_BYTES + 1];
    size_t project_len;
    char table_text[CP_MAX_TABLE_BYTES + 1];
    CpRules rules;
    CpRulesWork rules_work;
    CpRulesFacts facts;
    CpProofCopyFacts copy;
    CpProofVariables variables;
    CpBoardInfo info;
    char rules_name[CP_NAME_CAP];
    CpProofInput input;
    CpProofResult result;
    CpError error;
    /* The start of the report: the board file and its format, and for an error
     * the board or the earlier state and the file that caused it. */
    CpBoardResult heading;
    char refused[CP_PATH_CAP + CP_SHEET_FILE_CAP];
    char measured[CP_NAME_CAP];
    /* The private directory cannot be removed. */
    bool stays;
} CpProofRun;

/* Prove one board. CP_STATUS_OK: the verdict is pass. CP_STATUS_GATE without an
 * error: run->result has another verdict. In all other cases run->error has the
 * cause, and the result is not valid. A stop request of cp_platform_interrupted
 * gives the reason "stopped". run->heading then has all for the report. */
CpStatus cp_proof_run(const CpProofRequest *request, CpProofRun *run);

#endif
