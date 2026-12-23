#ifndef CP_COMMAND_STORAGE_H
#define CP_COMMAND_STORAGE_H

#include "check.h"
#include "circuit_inspect.h"
#include "eval.h"
#include "inspect.h"
#include "part_resolve.h"
#include "rail.h"
#include "requirements_input.h"
#include "review.h"
#include "schem_run.h"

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

typedef struct {
    CpContext context;
    CpCheck check;
} CpMcpSchematicStorage;

/* The MCP server runs one operation at a time. Each operation starts with the
 * bytes of the one before it. */
typedef union {
    CpContext inspect;
    CpCircuitInspect circuit;
    CpRequirementsWork requirements;
    CpPartStorage part;
    CpRailRun rail;
    CpMcpSchematicStorage schematic;
} CpMcpStorage;

typedef union {
    /* check schematic, check upgrade, generate expectation and upgrade. */
    CpCheckStorage check;
    /* generate schematic. */
    CpSchemRun schematic;
    /* eval. */
    CpPreviewStorage preview;
    /* check part. */
    CpPartStorage part;
    /* check rails. */
    CpRailRun rail;
    /* review. */
    CpReview review;
    /* mcp. */
    CpMcpStorage mcp;
} CpCommandStorage;

/* Defined in check_cli.c. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
extern CpCommandStorage cp_command_storage;

#endif
