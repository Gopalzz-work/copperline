#ifndef COPPERLINE_SPICE_EXPRESSION_H
#define COPPERLINE_SPICE_EXPRESSION_H

#include "spice_syntax.h"

/* The expressions of a model. ngspice 42 has two evaluators, and some texts give
 * a wrong value without a message: 2*-a+3 is 2*a-3, max(1,5,3) is 3, and exp+3 is
 * 3. The reader refuses these texts. */
typedef enum {
    /* The evaluator of parameters, before the simulation. */
    CP_SPICE_PARAMETERS = 0,
    /* The evaluator of a source that depends on the simulation. It has no defect
     * with a sign after an operator. */
    CP_SPICE_SIGNALS = 1
} CpSpiceEvaluator;

/* Check an expression. arguments has the names of the arguments if it is the body
 * of a function, or it is NULL. The result is NULL, or the defect. */
const char *cp_spice_check_expression(const CpSpiceWord *expression,
                                      CpSpiceEvaluator evaluator,
                                      const CpSpiceWord *arguments);
/* True if ngspice evaluates the text in the simulation: it has v( or i(, or the
 * word time, temper or hertz. */
bool cp_spice_has_signal(const char *text);
/* The next name of a parameter in an expression, from a position. It is not a
 * function, a unit or a node. */
bool cp_spice_next_parameter(const CpSpiceWord *expression, size_t *position,
                             CpSpiceWord *name);
/* True if a list of names has this one. */
bool cp_spice_has_name(const CpSpiceWord *names, const CpSpiceWord *name);

/* The names that ngspice uses itself. */
bool cp_spice_reserved_parameter(const CpSpiceWord *name);
bool cp_spice_reserved_function(const CpSpiceWord *name);

/* Take one value: a number, a name of a parameter, or an expression in braces or
 * quotation marks. Nothing else can be directly after it. */
bool cp_spice_value(CpSpiceCursor *cursor, CpSpiceEvaluator evaluator);
/* Take an expression that can be without braces, up to the next space or comma
 * outside its parentheses. */
bool cp_spice_free_value(CpSpiceCursor *cursor, CpSpiceWord *value);

#endif
