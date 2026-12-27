#ifndef COPPERLINE_BOARD_PROOF_ENV_H
#define COPPERLINE_BOARD_PROOF_ENV_H

#include <stdbool.h>
#include <stddef.h>
#include "json_pull.h"
#include "cp_limits.h"
#include "status.h"

/* KiCad also accepts a variable of the environment for a text such as "${TEMP}".
 * It then gives no finding for a name that the project does not define, and the
 * text stays on the board as it is. The first word is sufficient for KiCad, so
 * the variable TEMP also hides the wrong text "${TEMP C}". */

enum { CP_PROOF_MAX_VARIABLES = 16 };

typedef struct {
    /* The name up to "}", or the name of the environment if the text has no such
     * name. */
    char name[CP_NAME_CAP];
    /* The project can define this name. This is not possible for a text without
     * "}" or after a backslash, and for a very long name. It is false too if its
     * value in the project can have the variable itself. */
    bool closed;
    /* The project defines the name. */
    bool defined;
} CpProofVariable;

/* The variables of texts that KiCad takes from the present environment. */
typedef struct {
    CpProofVariable items[CP_PROOF_MAX_VARIABLES];
    size_t count;
    bool too_many;
} CpProofVariables;

/* Start with the texts of the board, and then add those of the text variables of
 * the project. */
void cp_proof_variables_board(CpProofVariables *variables, const char *text,
                              size_t len);
bool cp_proof_variables_project(CpProofVariables *variables, const char *text,
                                size_t len, CpJsonPull *pull, CpError *error);

/* The number of variables that the project does not define. first is one of them. */
size_t cp_proof_variables_undefined(const CpProofVariables *variables,
                                    const char **first);

#endif
