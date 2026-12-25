#ifndef COPPERLINE_PROJECT_INPUTS_H
#define COPPERLINE_PROJECT_INPUTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "json_pull.h"
#include "part_record.h"

/* The inputs of the rules that are not in a sheet file: the text variables and the
 * net classes of the project file, and the libraries. */
enum { CP_PROJECT_MAX_VARIABLES = 4096 };

typedef struct {
    uint64_t name;
    uint64_t value;
    /* The value has a variable. */
    bool variable;
} CpProjectVariable;

typedef struct {
    CpProjectVariable variables[CP_PROJECT_MAX_VARIABLES];
    size_t variable_count;
    uint64_t classes;
    uint64_t libraries;
    /* A library table names a library that is not in the project and not in
     * KiCad. */
    bool outside;
    /* The project file cannot be read, or it is over a limit. */
    bool lost;
    char text[CP_FOOTPRINT_CAP];
} CpProjectInputs;

/* The project file. The reader is work storage. This clears the libraries. */
void cp_project_read(CpProjectInputs *work, const char *text, size_t length,
                     CpJsonPull *pull);
/* Each file of the project. A file that cannot be a library changes nothing. */
void cp_project_library(CpProjectInputs *work, const char *name, uint64_t hash);
/* A library table of the project. */
void cp_project_table(CpProjectInputs *work, const char *text, size_t length);

/* Texts. The sum does not depend on their order. variable says that a text has a
 * text variable, and unknown that only KiCad knows its value.
 *
 * KiCad resolves a variable from the fields of the object, from the sheets and
 * their title blocks, and from the project file. The sum has each name with its
 * value in the project file, or without one. A variable that needs another part, a
 * net or an expression is unknown. */
typedef struct {
    uint64_t sum;
    bool variable;
    bool unknown;
} CpTextInputs;

void cp_text_inputs_add(const CpProjectInputs *project, CpTextInputs *out,
                        const char *text, size_t length);
void cp_text_inputs_join(CpTextInputs *out, const CpTextInputs *other);
void cp_input_number(uint64_t *hash, uint64_t number);

#endif
