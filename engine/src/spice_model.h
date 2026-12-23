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
    /* The most elements of one subcircuit with the subcircuits that it calls. */
    CP_SPICE_MAX_ELEMENTS = 20000,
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
    /* The line of the definition in its file. */
    size_t line;
    size_t first_terminal;
    size_t terminal_count;
    /* The elements of a subcircuit, and then also those of its calls. sum is a
     * step to expanded. */
    size_t elements;
    size_t expanded;
    size_t sum;
    /* A model of the type vdmos. */
    bool power;
    /* An element of the subcircuit has an initial condition of 0. */
    bool initial;
} CpSpiceDefinition;

typedef enum {
    /* A parameter of .param, and one of .subckt. */
    CP_SPICE_NAME_PARAMETER = 0,
    CP_SPICE_NAME_HEADER = 1,
    CP_SPICE_NAME_FUNCTION = 2,
    /* A model in a subcircuit. The other models are definitions. */
    CP_SPICE_NAME_MODEL = 3,
    /* A name in the default value of a parameter of .subckt, and one in the
     * body of a global function. */
    CP_SPICE_NAME_HEADER_USE = 4,
    CP_SPICE_NAME_FUNCTION_USE = 5,
    /* The subcircuit of an element x, then each parameter of this call and the
     * names in its value. */
    CP_SPICE_NAME_CALL = 6,
    CP_SPICE_NAME_ARGUMENT = 7,
    CP_SPICE_NAME_ARGUMENT_USE = 8,
    /* The model of a transistor with a node for its bulk. */
    CP_SPICE_NAME_BULK = 9,
    /* The word after the nodes of an element r, c or l: a model. */
    CP_SPICE_NAME_VALUE = 10
} CpSpiceNameKind;

/* A name in a model file. count is the number of nodes of a call, and target is
 * its subcircuit, or CP_SPICE_NONE if no file has it yet. same is true
 * for an argument that has only its own name as its value, as in k={k}. power is
 * true for a model of the type vdmos. */
typedef struct {
    char name[CP_SPICE_NAME_CAP];
    CpSpiceNameKind kind;
    /* The index of the subcircuit, or CP_SPICE_NONE for a global name. */
    int scope;
    size_t file;
    size_t line;
    size_t count;
    int target;
    bool same;
    bool power;
} CpSpiceName;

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
