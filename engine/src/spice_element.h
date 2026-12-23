#ifndef COPPERLINE_SPICE_ELEMENT_H
#define COPPERLINE_SPICE_ELEMENT_H

#include "spice_expression.h"

/* The form of an element and of a .model statement. ngspice 42 silently drops or
 * replaces some values that do not agree with it: r1 a b 1k 5 is 5 ohm. */

enum {
    /* The most values of the points of a source. */
    CP_SPICE_POINT_VALUES = 4096,
    /* The most parameters of one element or one model. */
    CP_SPICE_MAX_KEYS = 256
};

/* Check an element that is not the call of a subcircuit. initial becomes true if
 * the element has an initial condition of 0. */
bool cp_spice_check_element(CpSpiceCursor *cursor, bool *initial);
/* The name of the model of an element r, c or l. False if it has none. */
bool cp_spice_take_model(const char *text, CpSpiceWord *name);
/* True if a transistor m has a node for its bulk that is not its source. model is
 * then the name of its model. */
bool cp_spice_has_bulk(const char *text, CpSpiceWord *model);
/* Check the parameters of a model. The cursor is after its type. */
bool cp_spice_check_parameters(CpSpiceCursor *cursor, const CpSpiceWord *type);

/* The parts of an element that spice_source.c also reads. */

/* True at a number, or at an expression in braces or quotation marks. */
bool cp_spice_at_number(CpSpiceCursor *cursor);
/* The next item if it is a word of the list and not a key. */
bool cp_spice_take_word(CpSpiceCursor *cursor, const char *const *list,
                        size_t count);
/* The key before the = of an assignment. The position is then after the =. */
bool cp_spice_take_key(CpSpiceCursor *cursor, CpSpiceWord *key);

/* The rest of a voltage or current source, after its nodes. */
bool cp_spice_check_source(CpSpiceCursor *cursor, char kind);
/* The rest of a source with an expression, after its nodes. */
bool cp_spice_check_behaviour(CpSpiceCursor *cursor);
/* The rest of a source that another value controls, after its nodes. kind is e,
 * f, g or h. */
bool cp_spice_check_controlled(CpSpiceCursor *cursor, char kind);

#endif
