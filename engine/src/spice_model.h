#ifndef COPPERLINE_SPICE_MODEL_H
#define COPPERLINE_SPICE_MODEL_H

#include <stdbool.h>
#include <stddef.h>
#include "status.h"

/* The models of a test bench. ngspice runs commands that it finds in an input
 * file, also in a comment that starts with *#. So no text of a model file goes
 * to ngspice as it is: the reader permits only the statements that it knows,
 * and writes them again without comments. */
enum {
    CP_SPICE_MAX_FILE = 262144,
    CP_SPICE_MAX_TEXT = 1048576,
    CP_SPICE_MAX_DEFINITIONS = 256,
    CP_SPICE_MAX_TERMINALS = 4096,
    CP_SPICE_MAX_NAMES = 4096,
    CP_SPICE_NAME_CAP = 64,
    CP_SPICE_STATEMENT_CAP = 8192,
    CP_SPICE_NONE = -1
};

typedef enum {
    CP_SPICE_SUBCIRCUIT = 0,
    CP_SPICE_DIODE = 1,
    CP_SPICE_NPN = 2,
    CP_SPICE_PNP = 3,
    /* A model that only a subcircuit can use, for example NMOS. */
    CP_SPICE_INNER = 4
} CpSpiceType;

/* file is the index of the model file. Names are in lower case, because
 * ngspice does not distinguish the case. */
typedef struct {
    char name[CP_SPICE_NAME_CAP];
    CpSpiceType type;
    size_t file;
    size_t first_terminal;
    size_t terminal_count;
} CpSpiceDefinition;

/* A name of a parameter, a function, or a model in a subcircuit. */
typedef struct {
    char name[CP_SPICE_NAME_CAP];
    bool model;
} CpSpiceName;

/* names has the global parameters and functions of all files, and then the
 * names of the open subcircuit. */
typedef struct {
    CpSpiceDefinition definitions[CP_SPICE_MAX_DEFINITIONS];
    size_t definition_count;
    char terminals[CP_SPICE_MAX_TERMINALS][CP_SPICE_NAME_CAP];
    size_t terminal_count;
    CpSpiceName names[CP_SPICE_MAX_NAMES];
    size_t name_count;
    char text[CP_SPICE_MAX_TEXT];
    size_t length;
    char statement[CP_SPICE_STATEMENT_CAP];
} CpSpiceLibrary;

void cp_spice_library_reset(CpSpiceLibrary *library);
/* Add the definitions of one model file. The error reason is one of
 * unapproved_command, external_include, unsupported_model, malformed_model,
 * repeated_model and limit_exceeded. The message has the line number. */
bool cp_spice_library_add(CpSpiceLibrary *library, size_t file, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *text, size_t length, CpError *error);
/* The index of a definition of this file, or CP_SPICE_NONE. The case of the
 * name has no effect. */
int cp_spice_library_find(const CpSpiceLibrary *library, size_t file,
                          const char *name);

#endif
