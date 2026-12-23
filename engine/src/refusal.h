#ifndef COPPERLINE_REFUSAL_H
#define COPPERLINE_REFUSAL_H

#include <stddef.h>
#include "board_json.h"
#include "status.h"

/* An error of a board report also says which check refused the request, about
 * which object, what the check found and what it permits. The recovery is the
 * next step. CpError has the reason and the message. The rest comes from a
 * table of the part, so that each error with one reason says the same.
 * Keep docs/agents/board-parts.md in step. */

/* What the object of a refusal is. */
typedef enum {
    CP_REFUSAL_FILE = 0,    /* The board or another input file. */
    CP_REFUSAL_QUERY = 1,   /* The part, net or object that the caller names. */
    CP_REFUSAL_ARGUMENT = 2, /* An option of the command. */
    CP_REFUSAL_OUTPUT = 3   /* The file that the command makes. */
} CpRefusalObject;

/* message is NULL, or a part of the message. It selects between two errors that
 * have the same reason. The first rule that agrees applies, so put a rule with
 * message = NULL last. measured is NULL if only the command knows it, such as
 * the value of an option. */
typedef struct {
    const char *reason;
    const char *message;
    const char *check;
    CpRefusalObject object;
    const char *measured;
    const char *limit;
} CpRefusalRule;

/* A command can use the rules of its own part and then the rules of next. */
typedef struct CpRefusalTable {
    const CpRefusalRule *rules;
    size_t count;
    const struct CpRefusalTable *next;
} CpRefusalTable;

/* The names for one report. measured is the exact value for this error, and it
 * replaces the text of the rule. A member that the command does not know is
 * NULL. An object without a name gets the text "none". */
typedef struct {
    const char *file;
    const char *query;
    const char *argument;
    const char *output;
    const char *measured;
} CpRefusalFacts;

/* The rule for an error, or NULL. */
const CpRefusalRule *cp_refusal_find(const CpRefusalTable *table, const CpError *error);

/* Start the member "error" with all its texts and leave the object open, so that
 * the caller can add a line number. An error without a rule is a defect. It gets
 * the check "internal", so that no report has an error with a missing member. */
void cp_refusal_write(CpBoardJson *json, const CpRefusalTable *table,
                      const CpError *error, const CpRefusalFacts *facts);

/* The rules of the board reader, the board index, the copy and the edit. Each
 * command that opens a board can use them. */
extern const CpRefusalTable cp_board_refusals;

#endif
