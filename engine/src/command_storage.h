#ifndef CP_COMMAND_STORAGE_H
#define CP_COMMAND_STORAGE_H

#include "board_batch_cli.h"
#include "board_proof_run.h"
#include "board_request.h"
#include "bom.h"
#include "check.h"
#include "circuit_inspect.h"
#include "drawings.h"
#include "eval.h"
#include "fab.h"
#include "handoff.h"
#include "inspect.h"
#include "native.h"
#include "obligation_check.h"
#include "part_resolve.h"
#include "pcb.h"
#include "rail.h"
#include "relayout.h"
#include "requirements_input.h"
#include "review.h"
#include "schem_run.h"
#include "session.h"
#include "simulate.h"
#include "stress.h"
#include "system_operation.h"
#include "vary_run.h"

/* The large objects of the commands. They are too large for the stack, and all
 * of them together are too large for the program: Windows permits 2 GiB.
 *
 * One process runs one command, so the commands share this storage. A command
 * uses only its own member. It must not read a member that it did not write,
 * except that all bytes are zero when the process starts. Objects that one
 * command needs at the same time are together in one struct.
 *
 * Add a new object of more than 16 MiB here. The test installed_image_size has
 * the limit for the complete program. */

typedef struct {
    CpPartWork work;
    CpPartCheck check;
} CpPartStorage;

typedef struct {
    CpCheck check;
    CpSchemRun design;
} CpCheckStorage;

typedef struct {
    CpCheck check;
    CpEval eval;
} CpPreviewStorage;

/* A simulation needs the netlist and the parts of a check. */
typedef struct {
    CpCheck check;
    CpSimulation run;
} CpSimulationStorage;

typedef struct {
    CpCheck check;
    CpVariation study;
} CpVariationStorage;

typedef struct {
    CpContext context;
    CpCheck check;
} CpMcpSchematicStorage;

/* An upgrade proves the board with two KiCad builds before it starts the check,
 * so the two steps share the space. */
typedef struct {
    CpContext context;
    union {
        CpCheck check;
        CpProofRun proofs[2];
    } work;
} CpUpgradeStorage;

typedef struct {
    CpOblWork work;
    CpBoardRequests requests;
} CpObligationStorage;

/* The MCP server runs one operation at a time. Each operation starts with the
 * bytes of the one before it. */
typedef union {
    CpContext inspect;
    CpCircuitInspect circuit;
    CpRequirementsWork requirements;
    CpPartStorage part;
    CpRailRun rail;
    CpMcpSchematicStorage schematic;
    /* Also for the commands check obligations and review of a board. */
    CpObligationStorage obligation;
    /* Also for the command eval of a board. */
    CpBoardBatchStorage board_batch;
    /* Also for the command check board. */
    CpProofRun proof;
} CpMcpStorage;

/* The session keeps the project between two calls, also when another operation
 * runs between them. So it is not a member of the union of the operations. */
typedef struct {
    CpSession session;
    CpNative native;
} CpNativeStorage;

typedef struct {
    CpMcpStorage operation;
    CpNativeStorage native;
} CpMcpServerStorage;

typedef union {
    /* check schematic, check upgrade, generate expectation and upgrade. */
    CpCheckStorage check;
    /* generate schematic. */
    CpSchemRun schematic;
    /* generate review. The command review has its own member. */
    CpDrawings drawings;
    /* eval. */
    CpPreviewStorage preview;
    /* check part. */
    CpPartStorage part;
    /* relayout. */
    CpRelayout relayout;
    /* check rails. */
    CpRailRun rail;
    /* check constraints and generate constraints. */
    CpPcbRun pcb;
    /* check stress. */
    CpStressRun stress;
    /* simulate circuit. */
    CpSimulationStorage simulation;
    /* simulate variation. */
    CpVariationStorage variation;
    /* simulate system. */
    CpSystemWork system;
    /* review. */
    CpReview review;
    /* upgrade with the board parts. */
    CpUpgradeStorage upgrade;
    /* generate bom. */
    CpBom bom;
    /* generate handoff and check handoff. */
    CpHandoff handoff;
    /* mcp. The commands lookup and preview use only mcp.native, check obligations
     * and review of a board only mcp.operation.obligation, eval of a board only
     * mcp.operation.board_batch, and check board only mcp.operation.proof. */
    CpMcpServerStorage mcp;
    /* check package, check same-package, check fab-profile, check rotations and
     * export placement. */
    CpFabWork fab;
} CpCommandStorage;

/* Defined in check_cli.c. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
extern CpCommandStorage cp_command_storage;

#endif
