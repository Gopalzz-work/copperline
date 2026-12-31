#ifndef COPPERLINE_SPICE_NAMES_H
#define COPPERLINE_SPICE_NAMES_H

#include "spice_expression.h"
#include "spice_model.h"

/* The names of the parameters, functions and models of all model files. ngspice
 * puts them in one circuit, and one name can silently change another model. */

/* The position of a statement. reason and message are the first defect, or
 * NULL. */
typedef struct {
    CpSpiceLibrary *library;
    size_t file;
    size_t line;
    /* The open subcircuit, or CP_SPICE_NONE. */
    int scope;
    const char *reason;
    const char *message;
} CpSpiceNames;

/* A name of a model, a subcircuit or a terminal. */
bool cp_spice_take_name(const CpSpiceWord *word, char out[CP_SPICE_NAME_CAP]);

/* Keep the name of a model in a subcircuit. power is true for the type vdmos. */
bool cp_spice_names_model(CpSpiceNames *names, const CpSpiceWord *word,
                          bool power);
/* Keep the model of an element. kind is BULK for a transistor with a node for its
 * bulk, or VALUE for a resistor, capacitor or inductor. */
bool cp_spice_names_use(CpSpiceNames *names, const CpSpiceWord *model,
                        CpSpiceNameKind kind);
/* Read a=1 b={a*2} up to the end of a statement. kind is PARAMETER or HEADER.
 * One or more assignments are necessary for PARAMETER. */
bool cp_spice_names_parameters(CpSpiceNames *names, CpSpiceCursor *cursor,
                               CpSpiceNameKind kind);
/* Read name(arguments) {expression}. */
bool cp_spice_names_function(CpSpiceNames *names, CpSpiceCursor *cursor);
/* Read an element x, from its name. */
bool cp_spice_names_call(CpSpiceNames *names, CpSpiceCursor *cursor);

/* Check the names of all files together. This function is in spice_scope.c. */
bool cp_spice_names_check(CpSpiceNames *names);

#endif
