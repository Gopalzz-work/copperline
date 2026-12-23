#ifndef COPPERLINE_SPICE_SYNTAX_H
#define COPPERLINE_SPICE_SYNTAX_H

#include <stdbool.h>
#include <stddef.h>

/* The words and the numbers of a statement of a model file. The statement is
 * one line in lower case, and a sequence of white space is one space. */

/* A part of the statement. It has no null byte at its end. */
typedef struct {
    const char *text;
    size_t count;
} CpSpiceWord;

/* A position in a statement. fault is the first defect, or NULL. */
typedef struct {
    const char *text;
    size_t at;
    const char *fault;
} CpSpiceCursor;

/* Record the first defect. The result is always false. */
bool cp_spice_fault(CpSpiceCursor *cursor, const char *message);

char cp_spice_lower(char c);
bool cp_spice_is_digit(char c);
bool cp_spice_is_letter(char c);
bool cp_spice_in_list(const char *list, char c);

bool cp_spice_word_is(const CpSpiceWord *word, const char *expected);
bool cp_spice_word_in(const CpSpiceWord *word, const char *const *list,
                      size_t count);
bool cp_spice_same_word(const CpSpiceWord *left, const CpSpiceWord *right);

/* The next word between two spaces. */
CpSpiceWord cp_spice_next_word(const char *text, size_t *position);
/* The next word of letters, digits and _. */
CpSpiceWord cp_spice_next_identifier(const char *text, size_t *position);

/* A letter or _, and then letters, digits and _. ngspice silently cuts each
 * other name of a parameter: it assigns +g, .g and g.x to g. */
bool cp_spice_is_identifier(const CpSpiceWord *word);
/* The length of the number without a sign at the start of a text, with its unit,
 * or 0. A digit after the unit is not permitted: ngspice reads 1k5 as 1000. */
size_t cp_spice_number_length(const char *text, size_t count);
/* True for a word that is only one number, with an optional sign. */
bool cp_spice_is_number(const CpSpiceWord *word);
/* The value of a text that is only one number, also in brackets or quotation
 * marks, as in {0}. */
bool cp_spice_read_number(const CpSpiceWord *text, double *value);

/* True for the = of an assignment, and not for ==, <=, >= or !=. */
bool cp_spice_is_assignment(const char *text, size_t at);

void cp_spice_skip_spaces(CpSpiceCursor *cursor);
/* True at this character after spaces. */
bool cp_spice_at(CpSpiceCursor *cursor, char c);
/* Go past this character if it is the next one after spaces. */
bool cp_spice_take(CpSpiceCursor *cursor, char c);
/* The text at the position up to a space, a comma, a bracket, a quotation mark
 * or =. The position does not change. */
CpSpiceWord cp_spice_item(const CpSpiceCursor *cursor);
/* True if the next item is before the = of an assignment. */
bool cp_spice_at_key(CpSpiceCursor *cursor);
/* The text in the brackets that open at the position, without them. The
 * position is then after them. */
bool cp_spice_enclosed(CpSpiceCursor *cursor, CpSpiceWord *inside);

#endif
